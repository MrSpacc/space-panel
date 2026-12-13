// SPDX-License-Identifier: GPL-2.0-or-later

#include "systemsites.h"

#include <utility>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>

#include "base/global.h"
#include "siteconfig.h"

namespace
{
    const QString MARKER = u"# qbt-disabled: "_s;

    bool validTarget(const QString &type, const QString &target, const int panelPort)
    {
        static const QRegularExpression path {uR"(\A/var/www/(?:[A-Za-z0-9_-][A-Za-z0-9._-]*/)*[A-Za-z0-9_-][A-Za-z0-9._-]*\z)"_s};
        if (type == u"static")
            return path.match(target).hasMatch();

        const Sites::Site site {u"site.example"_s, u"caddy"_s, type, target};
        return site.valid(panelPort) && (QUrl(target).port() != 2019);
    }

    QString code(const QString &line)
    {
        return line.section(u'#', 0, 0).trimmed();
    }
}

QList<Sites::System::Block> Sites::System::parse(const QStringList &lines, const QString &engine,
    const int panelPort, const QStringList &protectedNames)
{
    const bool caddy = engine == u"caddy";
    const bool nginx = engine == u"nginx";
    const bool apache = engine == u"apache";
    static const QRegularExpression names {uR"(\A(?:server_name|ServerName|ServerAlias)\s+([^;]+);?\z)"_s};
    static const QRegularExpression destination {
        uR"(\A(reverse_proxy|proxy_pass|ProxyPass\s+/|root(?:\s+\*)?|DocumentRoot)\s+([^\s;]+);?\z)"_s};
    static const QRegularExpression braces {uR"(\{[^{}\s]+\})"_s};
    QList<Block> result;
    qsizetype first = 0;
    int depth = 0;
    bool disabled = false;
    QStringList body;
    for (qsizetype i = 0; i < lines.size(); ++i)
    {
        const bool marked = lines[i].startsWith(MARKER);
        const QString line = marked ? lines[i].mid(MARKER.size()) : lines[i];
        const QString part = code(line);
        if (!depth)
        {
            if (part.isEmpty())
                continue;
            if (apache ? !part.startsWith(u"<VirtualHost ") : !part.endsWith(u'{'))
                return {};
            first = i;
            disabled = marked;
            body.clear();
        }
        if (marked != disabled)
            return {};
        body.append(line);
        if (apache)
        {
            if (part.startsWith(u"<VirtualHost "))
                ++depth;
            else if (part == u"</VirtualHost>")
                --depth;
        }
        else
        {
            const QString structural = QString(part).remove(braces);
            if (structural.endsWith(u'{'))
                ++depth;
            else if (structural == u"}")
                --depth;
            else if (structural.contains(u'{') || structural.contains(u'}'))
                return {};
        }
        if (depth)
            continue;

        Block site;
        site.first = first;
        site.last = i;
        site.enabled = !disabled;
        site.type = u"custom"_s;
        const QString header = code(body.first());
        if (caddy)
            site.names = header.chopped(1).toLower().split(u',');
        else if (nginx && (header.simplified() != u"server {"))
            continue;

        bool protectedSite = false;
        int targets = 0;
        for (qsizetype j = 1; j < body.size() - 1; ++j)
        {
            const QString directive = code(body[j]);
            if (directive.contains(u':' + QString::number(panelPort)) || directive.startsWith(u"import ")
                || directive.startsWith(u"include ") || directive.startsWith(u"Include"))
                protectedSite = true;
            const auto host = names.match(directive);
            if (!caddy && host.hasMatch())
                site.names.append(host.captured(1).simplified().toLower().split(u' '));
            const auto match = destination.match(directive);
            if (!match.hasMatch())
                continue;
            ++targets;
            const QString key = match.captured(1);
            const bool proxy = key.contains(u"proxy") || key.startsWith(u"Proxy");
            QString target = match.captured(2);
            if (proxy && caddy && target.startsWith(u"127.0.0.1:"))
                target.prepend(u"http://"_s);
            const QString type = proxy ? u"proxy"_s : u"static"_s;
            if (validTarget(type, target, panelPort))
            {
                site.target = target;
                site.type = type;
                site.targetLine = first + j;
                site.targetOffset = lines[site.targetLine].indexOf(directive) + match.capturedStart(2);
                site.targetSize = match.capturedLength(2);
            }
        }
        bool valid = !site.names.isEmpty();
        for (QString &name : site.names)
        {
            name = name.trimmed();
            const Site check {name, engine, u"static"_s, u"www"_s};
            valid = valid && check.valid(0);
            protectedSite = protectedSite || protectedNames.contains(name);
        }
        if (!valid)
            continue;
        if (targets != 1)
        {
            site.target.clear();
            site.targetLine = -1;
            site.type = u"custom"_s;
        }
        site.writable = !protectedSite;
        result.append(site);
    }
    return depth ? QList<Block> {} : result;
}

QStringList Sites::System::Block::changed(QStringList lines, const QString &action, const QString &value, const int panelPort) const
{
    if (!writable)
        return {};
    if (action == u"save")
    {
        if ((targetLine < 0) || !validTarget(type, value, panelPort))
            return {};
        lines[targetLine].replace(targetOffset, targetSize, value);
    }
    else if ((action == u"stop") && enabled)
    {
        for (qsizetype i = first; i <= last; ++i)
            lines[i].prepend(MARKER);
    }
    else if ((action == u"start") && !enabled)
    {
        for (qsizetype i = first; i <= last; ++i)
            lines[i].remove(0, MARKER.size());
    }
    else
        return {};
    return lines;
}

namespace
{
    struct File
    {
        QString engine;
        QString path;
        QString revision;
        QStringList lines;
        QList<Sites::System::Block> blocks;
    };

    QByteArray readConfig(const QString &path)
    {
        const QFileInfo info(path);
        QFile file(path);
        if (!info.isFile() || (info.canonicalFilePath() != path) || (info.ownerId() != 0)
            || (info.permissions() & (QFile::WriteGroup | QFile::WriteOther))
            || (info.size() > 524288) || !file.open(QIODevice::ReadOnly))
            return {};
        const QByteArray data = file.read(524289);
        if ((data.size() != info.size()) || data.contains('\0') || (QString::fromUtf8(data).toUtf8() != data))
            return {};
        return data;
    }

    QList<File> scan(const int panelPort, QString &error)
    {
        QList<File> files;
#ifndef Q_OS_LINUX
        Q_UNUSED(panelPort)
        Q_UNUSED(error)
        return files;
#else
        const QStringList engines = qEnvironmentVariable("QBT_SYSTEM_SITES").split(u',', Qt::SkipEmptyParts);
        const QStringList reserved = qEnvironmentVariable("QBT_PROTECTED_DOMAINS").toLower().split(u',', Qt::SkipEmptyParts);
        qsizetype total = 0;
        for (const QString &engine : engines)
        {
            QStringList paths;
            if (engine == u"caddy")
                paths.append(u"/etc/caddy/Caddyfile"_s);
            else if ((engine == u"nginx") || (engine == u"apache"))
            {
                const QString base = (engine == u"nginx") ? u"/etc/nginx/"_s : u"/etc/apache2/"_s;
                const QDir enabled(base + u"sites-enabled");
                const auto entries = enabled.entryInfoList(QDir::Files, QDir::Name);
                for (const QFileInfo &entry : entries)
                {
                    const QString path = entry.canonicalFilePath();
                    if (((engine == u"nginx") || entry.fileName().endsWith(u".conf"))
                        && ((path == entry.absoluteFilePath()) || (QFileInfo(path).path() == base + u"sites-available")))
                        paths.append(path);
                }
            }
            paths.removeDuplicates();
            for (const QString &path : std::as_const(paths))
            {
                const QByteArray data = readConfig(path);
                total += data.size();
                if ((total > 2097152) || (files.size() >= 128))
                {
                    error = u"System site configuration limit exceeded"_s;
                    return {};
                }
                const QStringList lines = QString::fromUtf8(data).split(u'\n');
                const auto blocks = Sites::System::parse(lines, engine, panelPort, reserved);
                if (blocks.isEmpty())
                {
                    error = u"Some system site files are unreadable or use unsupported syntax"_s;
                    continue;
                }
                const auto revision = QCryptographicHash::hash(QByteArray(path.toUtf8() + '\0' + data), QCryptographicHash::Sha256);
                files.append({engine, path, QString::fromLatin1(revision.toHex()), lines, blocks});
            }
        }
        // A domain may have separate HTTP, TLS and redirect blocks. The API
        // addresses a site by domain, so never guess which block to change.
        QHash<QString, int> counts;
        for (const File &file : std::as_const(files))
        {
            for (const auto &block : file.blocks)
            {
                for (const QString &name : block.names)
                    ++counts[name];
            }
        }
        for (File &file : files)
        {
            for (auto &block : file.blocks)
            {
                for (const QString &name : std::as_const(block.names))
                {
                    if (counts.value(name) > 1)
                        block.writable = false;
                }
            }
        }
        return files;
#endif
    }

    bool run(const QString &exe, const QStringList &args, QByteArray *output = nullptr)
    {
        QProcess process;
        process.setStandardErrorFile(QProcess::nullDevice());
        if (!output)
            process.setStandardOutputFile(QProcess::nullDevice());
        process.start(exe, args, QIODevice::ReadOnly);
        if (!process.waitForFinished(15000))
        {
            process.kill();
            process.waitForFinished();
            return false;
        }
        if (output)
            *output = process.readAllStandardOutput();
        return (process.exitStatus() == QProcess::NormalExit) && !process.exitCode();
    }

    bool matchesCaddy(const QString &path)
    {
        QByteArray adapted;
        QByteArray live;
        if (!run(u"/usr/bin/caddy"_s, {u"adapt"_s, u"--config"_s, path}, &adapted)
            || !run(u"/usr/bin/curl"_s, {u"-q"_s, u"-fsS"_s, u"--noproxy"_s, u"*"_s, u"--max-time"_s,
                u"4"_s, u"http://127.0.0.1:2019/config/"_s}, &live))
            return false;
        const auto expected = QJsonDocument::fromJson(adapted);
        return expected.isObject() && (expected == QJsonDocument::fromJson(live));
    }

    bool validate(const File &file)
    {
        if (file.engine == u"caddy")
            return run(u"/usr/bin/caddy"_s, {u"adapt"_s, u"--config"_s, file.path});
        if (file.engine == u"nginx")
            return run(u"/usr/sbin/nginx"_s, {u"-t"_s});
        return run(u"/usr/sbin/apache2ctl"_s, {u"configtest"_s});
    }

    bool writeConfig(const QString &path, const QByteArray &expected, const QByteArray &data)
    {
        QSaveFile file(path);
        return file.open(QIODevice::WriteOnly) && (file.write(data) == data.size())
            && (readConfig(path) == expected) && file.commit();
    }
}

QJsonArray Sites::System::discover(const int panelPort, QString &error)
{
    QJsonArray rows;
    const auto files = scan(panelPort, error);
    for (const File &file : files)
    {
        for (const auto &block : file.blocks)
        {
            rows.append(QJsonObject {
                {u"source"_s, u"system"_s}, {u"engine"_s, file.engine}, {u"revision"_s, file.revision},
                {u"domain"_s, block.names.first()}, {u"aliases"_s, QJsonArray::fromStringList(block.names.mid(1))},
                {u"type"_s, block.type}, {u"target"_s, block.target}, {u"enabled"_s, block.enabled},
                {u"canToggle"_s, block.writable}, {u"canEdit"_s, block.writable && (block.targetLine >= 0)}
            });
        }
    }
    return rows;
}

QString Sites::System::apply(const int panelPort, const QString &action, const QHash<QString, QString> &params)
{
    if (qEnvironmentVariableIsEmpty("QBT_SYSTEM_SITES"))
        return u"System site management is disabled"_s;
    QLockFile lock(u"/run/qbt-system-sites.lock"_s);
    if (!lock.tryLock())
        return u"System site configuration is locked"_s;
    QString error;
    const auto files = scan(panelPort, error);
    const QString domain = params.value(u"domain"_s);
    const QString engine = params.value(u"engine"_s);
    const QString target = params.value(u"target"_s);
    const QString service = (engine == u"apache") ? u"apache2"_s : engine;
    for (const File &file : files)
    {
        if ((file.engine != engine) || (file.revision != params.value(u"revision"_s)))
            continue;
        for (const Block &block : file.blocks)
        {
            if (block.names.first() != domain)
                continue;
            const auto next = block.changed(file.lines, action, target, panelPort);
            if (next.isEmpty())
                return u"Invalid target, protected site or unsupported action"_s;
            if ((action == u"save") && (block.type == u"static")
                && (!QFileInfo(target).isDir() || (QFileInfo(target).canonicalFilePath() != target)))
                return u"Choose an existing directory under /var/www without symlinks"_s;
            const QByteArray original = file.lines.join(u'\n').toUtf8();
            const QByteArray updated = next.join(u'\n').toUtf8();
            const auto consistent = [&]() { return (engine != u"caddy") || matchesCaddy(file.path); };
            const auto reload = [&]() { return run(u"/usr/bin/systemctl"_s, {u"reload"_s, service}) && consistent(); };
            if (!run(u"/usr/bin/systemctl"_s, {u"is-active"_s, service}) || !consistent())
                return u"Service inactive or running configuration differs from disk"_s;
            if ((updated.size() > 524288) || !writeConfig(file.path, original, updated))
                return u"Configuration changed or could not be written"_s;
            const bool valid = validate(file);
            if (valid && (readConfig(file.path) == updated) && reload())
                return {};
            if (!writeConfig(file.path, updated, original) || (valid && !reload()))
                return u"System site rollback failed. Check the service configuration immediately"_s;
            return u"Configuration rejected. Original configuration restored"_s;
        }
    }
    return u"System configuration changed. Refresh the site list"_s;
}
