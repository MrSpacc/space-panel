// SPDX-License-Identifier: GPL-2.0-or-later

#include "sitemanager.h"

#include <functional>
#include <utility>

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include "base/global.h"
#include "api/apierror.h"
#include "systemsites.h"

namespace
{
    const QStringList ENGINES {u"apache"_s, u"nginx"_s, u"caddy"_s};

    bool writeFile(const QString &path, const QByteArray &bytes)
    {
        QSaveFile file(path);
        return file.open(QIODevice::WriteOnly) && (file.write(bytes) == bytes.size()) && file.commit();
    }

    bool safePath(const QString &path)
    {
        static const QRegularExpression unsafe {uR"re([\x00-\x1f"\\`$%{};#])re"_s};
        return QDir::isAbsolutePath(path) && !unsafe.match(path).hasMatch();
    }

    QString program(const QString &name)
    {
        const auto binary = QStandardPaths::findExecutable(name);
        if (binary.isEmpty() && (name == u"apache"))
        {
            const auto httpd = QStandardPaths::findExecutable(u"httpd"_s);
            return httpd.isEmpty() ? QStandardPaths::findExecutable(u"apache2"_s) : httpd;
        }
        return binary;
    }

    QStringList arguments(const QString &engine, const QString &dir, const bool check)
    {
        const QString path = dir + u"/server.conf";
        if (engine == u"caddy")
            return {check ? u"validate"_s : u"run"_s, u"--config"_s, path, u"--adapter"_s, u"caddyfile"_s};
        if (engine == u"apache")
            return {u"-d"_s, dir, u"-f"_s, path, check ? u"-t"_s : u"-DFOREGROUND"_s};

        QStringList args {u"-e"_s, u"stderr"_s, u"-p"_s, dir + u'/', u"-c"_s, path};
        if (check)
            args.append(u"-t"_s);
        return args;
    }

    QByteArray types(const bool nginx)
    {
        const QByteArray mime = "text/html html htm;\ntext/css css;\napplication/javascript js mjs;\n"
            "application/json json;\nimage/png png;\nimage/jpeg jpg jpeg;\nimage/svg+xml svg;\n"
            "image/webp webp;\nimage/avif avif;\nfont/woff2 woff2;\nimage/x-icon ico;\n"
            "application/wasm wasm;\ntext/plain txt;\nvideo/mp4 mp4;\napplication/pdf pdf;\n";
        return nginx ? QByteArray("types {\n" + mime + "}\n") : QByteArray(mime).replace(";", "");
    }

    void setup(QProcess &process, const QString &dir)
    {
        process.setWorkingDirectory(dir);
        QProcessEnvironment env;
        env.insert(u"PATH"_s, u"/usr/local/bin:/usr/bin:/usr/sbin:/bin:/sbin"_s);
        env.insert(u"HOME"_s, dir);
        env.insert(u"XDG_DATA_HOME"_s, dir + u"/data");
        env.insert(u"XDG_CONFIG_HOME"_s, dir + u"/config");
        process.setProcessEnvironment(env);
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.setStandardInputFile(QProcess::nullDevice());
    }

    QString run(const QString &exe, const QStringList &args, const QString &dir, const int timeout)
    {
        QProcess process;
        setup(process, dir);
        process.start(exe, args);
        if (!process.waitForStarted(3000))
            return process.errorString();
        if (!process.waitForFinished(timeout))
        {
            process.kill();
            process.waitForFinished(3000);
            return u"Operation timed out"_s;
        }
        if ((process.exitStatus() == QProcess::NormalExit) && (process.exitCode() == 0))
            return {};
        const QString output = QString::fromUtf8(process.readAll().right(1024)).trimmed();
        return output.isEmpty() ? u"Command failed"_s : output;
    }
}

class Sites::Runtime final : public QObject
{
public:
    QMap<QString, QProcess *> servers;
    std::function<void(const QString &, const QString &)> exited;

    void stop(const QString &engine)
    {
        QProcess *process = servers.take(engine);
        if (!process)
            return;
        process->disconnect(this);
        process->terminate();
        if (!process->waitForFinished(3000))
        {
            process->kill();
            process->waitForFinished(3000);
        }
        delete process;
    }

    QString launch(const QString &engine, const QString &exe, const QString &dir)
    {
        auto *process = new QProcess(this);
        setup(*process, dir);
        process->start(exe, arguments(engine, dir, false));
        // nginx retries failed binds for about 2.5 seconds before exiting.
        const int startup = (engine == u"nginx") ? 3000 : 800;
        if (!process->waitForStarted(3000) || process->waitForFinished(startup))
        {
            const auto message = QString::fromUtf8(process->readAll().right(1024)).trimmed();
            const auto error = message.isEmpty() ? process->errorString() : message;
            delete process;
            return error;
        }
        servers.insert(engine, process);
        connect(process, &QProcess::readyRead, this, [process] { process->readAll(); });
        connect(process, &QProcess::finished, this, [this, process, engine]
        {
            servers.remove(engine);
            process->deleteLater();
            exited(engine, u"Server stopped unexpectedly"_s);
        });
        return {};
    }

    QString deploy(const QString &engine, const QList<Site> &sites, const QString &dir, const QString &root,
            const QString &exe, const QString &certbot, const QString &domain, const QString &email)
    {
        if (sites.isEmpty())
        {
            stop(engine);
            return {};
        }
        if (exe.isEmpty())
            return u"Server executable not found"_s;
        if (!safePath(dir) || !safePath(root) || !QDir().mkpath(dir + u"/acme/.well-known/acme-challenge"))
            return u"Invalid or inaccessible site directory"_s;

        for (const Site &site : sites)
        {
            if (site.type != u"static")
                continue;
            const QString folder = root + u'/' + site.target;
            if (QFileInfo(folder).isSymLink())
                return u"Symbolic link as document root is forbidden"_s;
            if (!QFileInfo::exists(folder))
            {
                if (!QDir().mkpath(folder) || !writeFile(folder + u"/index.html",
                        "<!doctype html><meta charset=utf-8><title>" + site.domain.toUtf8() + "</title><h1>" + site.domain.toUtf8() + "</h1>"))
                    return u"Cannot create static site"_s;
            }
            if (!QFileInfo(folder).isDir())
                return u"Document root is not a directory"_s;
        }

        if (!email.isEmpty())
        {
            const auto result = run(certbot, {
                u"certonly"_s, u"--non-interactive"_s, u"--agree-tos"_s, u"--email"_s, email,
                u"--webroot"_s, u"-w"_s, dir + u"/acme", u"--cert-name"_s, domain, u"-d"_s, domain,
                u"--keep-until-expiring"_s, u"--config-dir"_s, dir + u"/certs",
                u"--work-dir"_s, dir + u"/work", u"--logs-dir"_s, dir + u"/logs"
            }, dir, 120000);
            if (!result.isEmpty())
                return result;
        }

        const QString modules = QFileInfo::exists(u"/usr/lib/httpd/modules/mod_mpm_event.so"_s)
            ? u"/usr/lib/httpd/modules"_s : u"/usr/lib/apache2/modules"_s;
        const QString path = dir + u"/server.conf";
        QFile old(path);
        const QByteArray previous = old.open(QIODevice::ReadOnly) ? old.readAll() : QByteArray();
        old.close();
        if (!writeFile(dir + u"/types.conf", types(engine == u"nginx"))
            || !writeFile(path, config(sites, dir, root, modules).toUtf8()))
            return u"Cannot write server configuration"_s;

        const auto error = run(exe, arguments(engine, dir, true), dir, 15000);
        if (!error.isEmpty())
        {
            writeFile(path, previous);
            return error;
        }
        const bool active = servers.contains(engine);
        stop(engine);
        const auto failed = launch(engine, exe, dir);
        if (!failed.isEmpty() && active)
        {
            if (!writeFile(path, previous) || !launch(engine, exe, dir).isEmpty())
                return failed + u" (rollback failed)";
        }
        return failed;
    }
};

Sites::Manager::Manager(const QString &dir, const int panelPort, QObject *parent)
    : QObject(parent)
    , m_dir {dir}
    , m_root {qEnvironmentVariable("QBT_SITES_ROOT", dir + u"/www")}
    , m_panelPort {panelPort}
    , m_runtime {new Runtime}
{
    for (const auto &name : ENGINES)
        m_programs.insert(name, program(name));
    m_programs.insert(u"certbot"_s, program(u"certbot"_s));

    QFile file(dir + u"/sites.json");
    if (file.open(QIODevice::ReadOnly))
    {
        const auto entries = QJsonDocument::fromJson(file.read(262144)).array();
        for (const auto &entry : entries)
        {
            const Site site = Site::fromJson(entry.toObject());
            if (!site.valid(m_panelPort) || (m_sites.size() >= 128))
                continue;
            m_sites.insert(site.domain, site);
            if (site.enabled && !m_pending.contains(site.engine))
                m_pending.append(site.engine);
        }
    }

    m_runtime->exited = [this](const QString &engine, const QString &error)
    {
        QMetaObject::invokeMethod(this, [this, engine, error]
        {
            m_running.remove(engine);
            m_errors.insert(engine, error);
            m_error = error;
        });
    };
    m_runtime->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_runtime, &QObject::deleteLater);
    m_thread.start();
    resume();
}

Sites::Manager::~Manager()
{
    QMetaObject::invokeMethod(m_runtime, [this]
    {
        for (const QString &engine : ENGINES)
            m_runtime->stop(engine);
    }, Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
}

void Sites::Manager::resume()
{
    if (!m_pending.isEmpty())
        deploy(m_pending.takeFirst(), m_sites);
}

bool Sites::Manager::store(const Registry &registry) const
{
    QJsonArray rows;
    for (const Site &site : registry)
        rows.append(site.json());
    return QDir().mkpath(m_dir) && writeFile(m_dir + u"/sites.json", QJsonDocument(rows).toJson(QJsonDocument::Compact));
}

QJsonObject Sites::Manager::info() const
{
    QJsonArray rows;
    for (const Site &site : m_sites)
    {
        auto row = site.json();
        row.insert(u"running"_s, site.enabled && m_running.contains(site.engine));
        row.insert(u"error"_s, m_errors.value(site.engine));
        rows.append(row);
    }
    QString systemError;
    const auto existing = System::discover(m_panelPort, systemError);
    for (const auto &row : existing)
        rows.append(row);
    QJsonObject engines;
    for (const auto &name : ENGINES)
        engines.insert(name, !m_programs.value(name).isEmpty());
    return {
        {u"systemError"_s, systemError}, {u"root"_s, m_root}, {u"engines"_s, engines}, {u"certbot"_s, !m_programs.value(u"certbot"_s).isEmpty()},
        {u"busy"_s, m_busy}, {u"error"_s, m_error}, {u"sites"_s, rows}
    };
}

void Sites::Manager::deploy(const QString &engine, const Registry &next, const QString &domain, const QString &email)
{
    m_busy = true;
    m_error.clear();
    QList<Site> active;
    for (const Site &site : next)
    {
        if (site.enabled && (site.engine == engine))
            active.append(site);
    }
    const QString exe = m_programs.value(engine);
    const QString certbot = m_programs.value(u"certbot"_s);
    const QString dir = m_dir + u'/' + engine;
    QMetaObject::invokeMethod(m_runtime, [this, engine, next, active, domain, email, dir, exe, certbot]
    {
        const QString error = m_runtime->deploy(engine, active, dir, m_root, exe, certbot, domain, email);
        const bool running = m_runtime->servers.contains(engine);
        QMetaObject::invokeMethod(this, [this, engine, next, error, running]
        {
            m_busy = false;
            if (running)
                m_running.insert(engine);
            else
                m_running.remove(engine);
            m_error = error;
            if (error.isEmpty())
            {
                m_sites = next;
                if (!store(m_sites))
                    m_error = tr("Site state could not be saved");
            }
            m_errors.insert(engine, m_error);
            resume();
        });
    });
}

void Sites::Manager::apply(const QString &action, const QHash<QString, QString> &params)
{
    if (m_busy)
        throw APIError(APIErrorType::Conflict, tr("Another site operation is in progress"));

    const QString domain = params.value(u"domain"_s).trimmed().toLower();
    if (params.value(u"source"_s) == u"system")
    {
        m_busy = true;
        m_error.clear();
        QMetaObject::invokeMethod(m_runtime, [this, action, params]
        {
            const QString error = System::apply(m_panelPort, action, params);
            QMetaObject::invokeMethod(this, [this, error]
            {
                m_busy = false;
                m_error = error;
            });
        });
        return;
    }
    if (action == u"save")
    {
        QString error;
        const auto existing = System::discover(m_panelPort, error);
        for (const auto &item : existing)
        {
            const auto row = item.toObject();
            if ((row.value(u"domain"_s) == domain) || row.value(u"aliases"_s).toArray().contains(domain))
                throw APIError(APIErrorType::Conflict, tr("Domain already belongs to a system site"));
        }
    }
    Registry next = m_sites;
    Site site = next.value(domain);
    if ((action != u"save") && site.domain.isEmpty())
        throw APIError(APIErrorType::NotFound, tr("Unknown site"));

    if ((action == u"save") || (action == u"remove"))
    {
        if (site.enabled)
            throw APIError(APIErrorType::Conflict, tr("Stop the site first"));

        if (action == u"remove")
        {
            next.remove(domain);
        }
        else
        {
            const auto engine = params.value(u"engine"_s);
            if (engine != site.engine)
                site.tls = false;
            site.domain = domain;
            site.engine = engine;
            site.type = params.value(u"type"_s);
            site.target = params.value(u"target"_s).trimmed();
            site.http = params.value(u"http"_s, u"80"_s).toInt();
            site.https = params.value(u"https"_s, u"443"_s).toInt();
            if (!site.valid(m_panelPort))
                throw APIError(APIErrorType::BadParams, tr("Invalid domain, engine, target or ports"));
            next.insert(domain, site);
        }
        if (next.size() > 128)
            throw APIError(APIErrorType::Conflict, tr("Site limit reached"));
        if (!store(next))
            throw APIError(APIErrorType::Conflict, tr("Cannot save sites"));
        m_sites = next;
        m_error.clear();
        return;
    }

    QString email;
    if (action == u"certificate")
    {
        if (!site.enabled || !m_running.contains(site.engine) || (site.engine == u"caddy")
            || (site.http != 80) || m_programs.value(u"certbot"_s).isEmpty())
            throw APIError(APIErrorType::Conflict, tr("Certbot requires a running Apache or nginx site on port 80"));

        email = params.value(u"email"_s);
        static const QRegularExpression address {uR"(\A[a-zA-Z0-9][a-zA-Z0-9_.+-]*@[a-zA-Z0-9.-]+\.[a-zA-Z]{2,}\z)"_s};
        if ((params.value(u"agree"_s) != u"true") || (email.size() > 254) || !address.match(email).hasMatch())
            throw APIError(APIErrorType::BadParams, tr("Email and agreement are required"));
        site.tls = true;
    }
    else if (action == u"start")
    {
        if (m_programs.value(site.engine).isEmpty())
            throw APIError(APIErrorType::Conflict, tr("Server executable not found"));
        for (const Site &other : std::as_const(m_sites))
        {
            if (!other.enabled || (other.domain == domain))
                continue;
            const bool same = site.engine == other.engine;
            if (same && ((site.http != other.http) || (site.https != other.https)))
                throw APIError(APIErrorType::Conflict, tr("Sites on one server must share the same ports"));
            const QList<int> ports {other.http, other.https};
            if ((!same && (ports.contains(site.http) || ports.contains(site.https)))
                || ports.contains(QUrl(site.target).port()) || (QUrl(other.target).port() == site.http)
                || (QUrl(other.target).port() == site.https))
                throw APIError(APIErrorType::Conflict, tr("Site port conflict"));
        }
        site.enabled = true;
    }
    else if (action == u"stop")
    {
        site.enabled = false;
        if (!m_running.contains(site.engine))
        {
            next.insert(domain, site);
            if (!store(next))
                throw APIError(APIErrorType::Conflict, tr("Cannot save sites"));
            m_sites = next;
            m_error.clear();
            m_errors.remove(site.engine);
            return;
        }
    }
    else
    {
        throw APIError(APIErrorType::BadParams);
    }

    next.insert(domain, site);
    deploy(site.engine, next, domain, email);
}
