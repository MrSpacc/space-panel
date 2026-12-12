// SPDX-License-Identifier: GPL-2.0-or-later

#include "securityguard.h"

#include <algorithm>
#include <limits>

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QProcess>
#include <QSaveFile>
#include <QTimer>
#include <QtConcurrentRun>

#include "base/global.h"
#include "base/logger.h"

using namespace std::chrono_literals;

namespace
{
    constexpr int MAX_BLOCKS = 1024;
    constexpr int BAN_SECONDS = 900;

    bool containsAny(const QString &path, const std::initializer_list<QStringView> markers)
    {
        return std::ranges::any_of(markers, [&path](const QStringView marker)
        {
            return path.contains(marker, Qt::CaseInsensitive);
        });
    }

    QJsonArray filtered(const QJsonArray &values, const QString &filter)
    {
        QJsonArray result;
        for (const QJsonValue value : values)
        {
            if (value[u"ip"_s].toString().contains(filter, Qt::CaseInsensitive))
                result.append(value);
            if (result.size() == 100)
                break;
        }
        return result;
    }
}

Security::Guard::Guard(const QString &dataPath, QObject *parent)
    : QObject(parent)
    , m_path {dataPath}
    , m_firewall {(qEnvironmentVariableIntValue("QBT_GUARD_NFT") == 1) ? u"pending"_s : u"off"_s}
    , m_auto {qEnvironmentVariable("QBT_GUARD_AUTO") != u"0"}
{
    const auto addresses = QNetworkInterface::allAddresses();
    for (const QHostAddress &address : addresses)
        m_local.insert(canonical(address));

    const auto networks = qEnvironmentVariable("QBT_GUARD_TRUSTED").split(u',', Qt::SkipEmptyParts);
    for (const QString &network : networks)
    {
        if (const auto subnet = Utils::Net::parseSubnet(network.trimmed()))
            m_trusted.append(*subnet);
        else
        {
            m_auto = false;
            LogMsg(tr("Invalid security allowlist. Automatic blocking disabled."), Log::WARNING);
        }
    }

    m_autoLocked = !m_auto;
    for (const QString &name : {u"nginx"_s, u"apache"_s, u"caddy"_s, u"ssh"_s})
    {
        const QByteArray key = "QBT_GUARD_" + name.toUpper().toLatin1() + "_LOG";
        const QString path = qEnvironmentVariable(key.constData());
        m_sources.append({name, path, path.isEmpty() ? u"off"_s : u"pending"_s});
    }
    restore();

    connect(&m_reader, &QFutureWatcher<Batch>::finished, this, [this]
    {
        const Batch batch = m_reader.result();
        for (qsizetype i = 0; i < batch.sources.size(); ++i)
        {
            if ((batch.sources[i].offset != m_sources[i].offset) || (batch.sources[i].inode != m_sources[i].inode))
                m_dirty = true;
        }
        m_sources = batch.sources;
        for (const auto &event : batch.events)
            record(event);
        m_reading = false;
    });
    connect(&m_sync, &QFutureWatcher<bool>::finished, this, [this]
    {
        m_firewall = m_sync.result() ? u"ready"_s : u"error"_s;
    });
    m_syncNeeded = (m_firewall != u"off");

    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &Guard::poll);
    timer->start(200ms);
    poll();

    auto *maintenance = new QTimer(this);
    connect(maintenance, &QTimer::timeout, this, &Guard::maintain);
    maintenance->start(1s);

    auto *checkpoint = new QTimer(this);
    connect(checkpoint, &QTimer::timeout, this, &Guard::save);
    checkpoint->start(30s);
}

Security::Guard::~Guard()
{
    m_write.waitForFinished();
    save();
    m_write.waitForFinished();
    if ((m_write.resultCount() > 0) && !m_write.result())
        LogMsg(tr("Cannot save security state"), Log::WARNING);
}

void Security::Guard::poll()
{
    if (m_reading || std::ranges::none_of(m_sources, [](const Source &s) { return !s.path.isEmpty(); }))
        return;

    m_reading = true;
    m_reader.setFuture(QtConcurrent::run(readLogs, m_sources));
}

bool Security::Guard::autoLocked() const
{
    return m_autoLocked;
}

void Security::Guard::configure(const QJsonObject &values)
{
    m_settings = values;
    m_auto = !m_autoLocked && values.value(u"auto_block"_s).toBool();
}

void Security::Guard::setProxies(const QList<Utils::Net::Subnet> &proxies)
{
    m_proxies = proxies;
    maintain();
}

bool Security::Guard::trusted(const QHostAddress &address) const
{
    const auto ip = canonical(address);
    return ip.isNull() || ip.isLoopback() || ip.isMulticast() || ip.isLinkLocal()
        || !ip.scopeId().isEmpty() || (ip == QHostAddress::AnyIPv4) || (ip == QHostAddress::AnyIPv6)
        || (ip == QHostAddress::Broadcast) || m_local.contains(ip)
        || Utils::Net::isIPInSubnets(ip, m_trusted) || Utils::Net::isIPInSubnets(ip, m_proxies);
}

bool Security::Guard::blocked(const QHostAddress &address) const
{
    const auto it = m_blocks.constFind(canonical(address).toString());
    return (it != m_blocks.cend()) && (it->value(u"until"_s).toInteger() > QDateTime::currentSecsSinceEpoch());
}

void Security::Guard::alert(const QString &ip, const QString &source, const QString &kind, const QString &action)
{
    ++m_alertCount;
    m_alerts.prepend(QJsonObject {
        {u"time"_s, QDateTime::currentSecsSinceEpoch()}, {u"ip"_s, ip},
        {u"source"_s, source}, {u"kind"_s, kind}, {u"action"_s, action}
    });
    if (m_alerts.size() > 200)
        m_alerts.removeLast();
    m_dirty = true;
}

bool Security::Guard::ban(const QString &ip, const QString &kind)
{
    if ((m_blocks.size() >= MAX_BLOCKS) || m_blocks.contains(ip))
        return false;

    m_blocks.insert(ip, {{u"ip"_s, ip}, {u"kind"_s, kind}, {u"until"_s, QDateTime::currentSecsSinceEpoch() + m_settings.value(u"ban_seconds"_s).toInt(BAN_SECONDS)}});
    m_syncNeeded = true;
    return true;
}

bool Security::Guard::changeBlock(const QHostAddress &address, const bool block)
{
    const QString ip = canonical(address).toString();
    if (block)
    {
        if (trusted(address) || !ban(ip, u"manual_block"_s))
            return false;
        alert(ip, u"webui"_s, u"manual_block"_s, u"blocked"_s);
    }
    else
    {
        if (!m_blocks.remove(ip))
            return false;
        if (auto *peer = m_peers.object(ip))
            peer->windows.clear();
        alert(ip, u"webui"_s, u"manual_unblock"_s, u"unblocked"_s);
        m_syncNeeded = true;
    }
    return true;
}

void Security::Guard::record(const Event &event)
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const QString ip = canonical(event.address).toString();
    auto *peer = m_peers.object(ip);
    if (!peer)
    {
        peer = new Peer;
        m_peers.insert(ip, peer);
    }

    const bool ssh = event.source == u"ssh";
    const bool failed = event.authFailure || (((event.status == 401) || (event.status == 403))
        && containsAny(event.path, {u"login", u"signin", u"auth", u"admin", u"xmlrpc"}));
    if (event.source == u"webui")
        ++m_native;
    if (!ssh)
    {
        ++m_requests;
        ++peer->requests;
        m_bytes += std::min(event.size, std::numeric_limits<qint64>::max() - m_bytes);
    }
    if (event.status == 403)
    {
        ++m_forbidden;
        ++peer->forbidden;
    }
    if (failed)
    {
        ++m_failures;
        ++peer->failures;
    }
    peer->lastSeen = now;
    m_dirty = true;
    m_recent.prepend(QJsonObject {
        {u"time"_s, event.time}, {u"ip"_s, ip}, {u"source"_s, event.source},
        {u"method"_s, event.method}, {u"path"_s, event.path.left(256)},
        {u"status"_s, event.status}, {u"size"_s, event.size}
    });
    if (m_recent.size() > 200)
        m_recent.removeLast();

    if (event.historical || trusted(event.address) || blocked(event.address) || (event.time < (now - 30)) || (event.time > (now + 5)))
        return;

    // Separate sources so a proxied request cannot count twice toward one threshold.
    const auto hit = [&](const QString &kind, const int limit, const int seconds)
    {
        const QString key = event.source + u'/' + kind;
        auto &times = peer->windows[key];
        while (!times.isEmpty() && (times.head() < (now - seconds)))
            times.dequeue();
        times.enqueue(now);
        if (times.size() < limit)
            return false;

        times.clear();
        if ((now - peer->notified.value(key)) < 300)
            return true;
        const bool applied = m_auto && ban(ip, kind);
        if (!applied)
            peer->notified.insert(key, now);
        alert(ip, event.source, kind, applied ? u"blocked"_s : u"detected"_s);
        return true;
    };

    if (ssh)
    {
        hit(u"ssh_bruteforce"_s, m_settings.value(u"ssh_limit"_s).toInt(6), 300);
        return;
    }
    if (failed && hit(u"web_bruteforce"_s, m_settings.value(u"login_limit"_s).toInt(12), 300))
        return;
    if ((event.status >= 400) && containsAny(event.path, {u".env", u".git", u"wp-admin", u"phpmyadmin", u"cgi-bin", u"vendor/phpunit"})
        && hit(u"vulnerability_scan"_s, m_settings.value(u"scan_limit"_s).toInt(25), 60))
        return;
    if ((event.status == 403) && hit(u"403_threshold"_s, m_settings.value(u"forbidden_limit"_s).toInt(50), 300))
        return;
    hit(u"http_flood"_s, m_settings.value(u"flood_limit"_s).toInt(120), 10);
}

QJsonObject Security::Guard::report(const QString &filter) const
{
    QJsonArray sources;
    sources.append(QJsonObject {
        {u"name"_s, u"webui"_s}, {u"state"_s, u"ok"_s}, {u"parsed"_s, m_native}, {u"invalid"_s, 0}
    });
    for (const Source &source : m_sources)
    {
        sources.append(QJsonObject {
            {u"name"_s, source.name}, {u"state"_s, source.state},
            {u"parsed"_s, source.parsed}, {u"invalid"_s, source.invalid}
        });
    }

    QJsonArray blocks;
    for (const auto &block : m_blocks)
        blocks.append(block);

    QJsonArray ips;
    const auto keys = m_peers.keys();
    for (const QString &key : keys)
    {
        if (!key.contains(filter, Qt::CaseInsensitive))
            continue;

        const auto *peer = m_peers.object(key);
        const QHostAddress address(key);
        ips.append(QJsonObject {
            {u"ip"_s, key}, {u"requests"_s, peer->requests}, {u"last_seen"_s, peer->lastSeen},
            {u"errors_403"_s, peer->forbidden}, {u"auth_failures"_s, peer->failures},
            {u"blocked"_s, blocked(address)}, {u"trusted"_s, trusted(address)}
        });
        if (ips.size() >= 200)
            break;
    }
    return {
        {u"requests"_s, m_requests}, {u"errors_403"_s, m_forbidden}, {u"auth_failures"_s, m_failures},
        {u"bytes_sent"_s, m_bytes}, {u"alerts_count"_s, m_alertCount}, {u"banned"_s, blocks.size()},
        {u"auto_block"_s, m_auto}, {u"firewall"_s, m_firewall}, {u"sources"_s, sources},
        {u"alerts"_s, filtered(m_alerts, filter)}, {u"recent"_s, filtered(m_recent, filter)},
        {u"ips"_s, ips}, {u"blocks"_s, blocks}
    };
}

void Security::Guard::maintain()
{
    const auto now = QDateTime::currentSecsSinceEpoch();
    const auto removed = m_blocks.removeIf([this, now](auto it)
    {
        return (it.value().value(u"until"_s).toInteger() <= now) || trusted(QHostAddress(it.key()));
    });
    if (removed > 0)
    {
        m_dirty = true;
        m_syncNeeded = true;
    }
    const bool retry = (m_firewall == u"error") && ((now % 30) == 0);
    if ((m_syncNeeded || retry) && (m_firewall != u"off") && !m_sync.isRunning())
        syncFirewall();
}

void Security::Guard::syncFirewall()
{
    m_syncNeeded = false;
    m_firewall = u"pending"_s;
    QByteArray rules;
    for (auto it = m_blocks.cbegin(); it != m_blocks.cend(); ++it)
    {
        rules += it.key().toLatin1() + ' ' + QByteArray::number(it->value(u"until"_s).toInteger()) + '\n';
    }

    m_sync.setFuture(QtConcurrent::run([rules]
    {
        QProcess process;
        process.start(u"/usr/bin/sudo"_s, {u"-n"_s, u"/usr/local/libexec/qbt-guard-nft"_s});
        if (!process.waitForStarted(2000))
            return false;
        process.write(rules);
        process.closeWriteChannel();
        return process.waitForFinished(5000) && (process.exitStatus() == QProcess::NormalExit) && (process.exitCode() == 0);
    }));
}

void Security::Guard::restore()
{
    QFile file(m_path);
    if (!file.exists())
        return;

    if (!file.open(QIODevice::ReadOnly) || (file.size() > (4 * 1024 * 1024)))
    {
        LogMsg(tr("Cannot read security state"), Log::WARNING);
        return;
    }
    const auto data = QJsonDocument::fromJson(file.readAll()).object();
    if (data.isEmpty())
    {
        LogMsg(tr("Invalid security state"), Log::WARNING);
        return;
    }
    const auto cursors = data.value(u"cursors"_s).toObject();
    for (Source &source : m_sources)
    {
        const auto cursor = cursors.value(source.name).toObject();
        if (source.path.isEmpty() || (cursor.value(u"path"_s).toString() != source.path))
            continue;

        source.inode = cursor.value(u"inode"_s).toString().toULongLong();
        source.offset = cursor.value(u"offset"_s).toInteger(-1);
        source.skipping = cursor.value(u"skipping"_s).toBool();
        source.resumeBoundary = -1;
    }
    const auto now = QDateTime::currentSecsSinceEpoch();
    const QJsonArray blocks = data.value(u"blocks"_s).toArray();
    for (const QJsonValue value : blocks)
    {
        const auto block = value.toObject();
        const QHostAddress address(block.value(u"ip"_s).toString());
        const auto until = block.value(u"until"_s).toInteger();
        if (!trusted(address) && (until > now) && (until <= (now + BAN_SECONDS)) && (m_blocks.size() < MAX_BLOCKS))
            m_blocks.insert(canonical(address).toString(), block);
    }
    m_alerts = data.value(u"alerts"_s).toArray();
    m_alertCount = data.value(u"alerts_count"_s).toInteger();
    m_requests = data.value(u"requests"_s).toInteger();
    m_forbidden = data.value(u"errors_403"_s).toInteger();
    m_failures = data.value(u"auth_failures"_s).toInteger();
    m_bytes = data.value(u"bytes_sent"_s).toInteger();
}

void Security::Guard::save()
{
    if (!m_dirty || m_write.isRunning() || m_path.isEmpty())
        return;
    if ((m_write.resultCount() > 0) && !m_write.result())
        LogMsg(tr("Cannot save security state"), Log::WARNING);

    QJsonArray blocks;
    for (const auto &block : std::as_const(m_blocks))
        blocks.append(block);
    QJsonObject cursors;
    for (const Source &source : std::as_const(m_sources))
    {
        if (source.offset < 0)
            continue;
        cursors.insert(source.name, QJsonObject {
            {u"path"_s, source.path}, {u"inode"_s, QString::number(source.inode)},
            {u"offset"_s, source.offset}, {u"skipping"_s, source.skipping}
        });
    }
    const QJsonObject data {
        {u"cursors"_s, cursors},
        {u"blocks"_s, blocks}, {u"alerts"_s, m_alerts}, {u"alerts_count"_s, m_alertCount},
        {u"requests"_s, m_requests}, {u"errors_403"_s, m_forbidden},
        {u"auth_failures"_s, m_failures}, {u"bytes_sent"_s, m_bytes}
    };
    m_dirty = false;
    m_write = QtConcurrent::run([path = m_path, data]
    {
        QSaveFile file(path);
        const auto bytes = QJsonDocument(data).toJson(QJsonDocument::Compact);
        return file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
            && (file.write(bytes) == bytes.size()) && file.commit();
    });
}
