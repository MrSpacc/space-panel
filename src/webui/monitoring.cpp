// SPDX-License-Identifier: GPL-2.0-or-later

#include "monitoring.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStorageInfo>
#include <QTimer>
#include <QtConcurrentRun>

#include "base/bittorrent/session.h"
#include "base/bittorrent/sessionstatus.h"
#include "base/bittorrent/torrent.h"
#include "base/global.h"
#include "base/logger.h"
#include "base/path.h"
#include "base/profile.h"

using namespace std::chrono_literals;

namespace
{
    const QByteArray CLIENT = ":qbt";
    constexpr int SAMPLE_SECONDS = 5;

    QByteArray readProc(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    Monitor::Interfaces networkCounters()
    {
        Monitor::Interfaces result;
#ifdef Q_OS_LINUX
        const auto lines = readProc(u"/proc/net/dev"_s).split('\n');
        for (const QByteArray &line : lines)
        {
            const qsizetype colon = line.lastIndexOf(':');
            if (colon < 0)
                continue;

            const QByteArray name = line.left(colon).trimmed();
            const auto fields = line.mid(colon + 1).simplified().split(' ');
            if ((name != "lo") && (fields.size() >= 9))
                result.insert(name, {fields[0].toLongLong(), fields[8].toLongLong()});
        }
#endif
        return result;
    }

    QJsonArray scanDisks()
    {
        QJsonArray disks;
        const auto volumes = QStorageInfo::mountedVolumes();
        for (const QStorageInfo &volume : volumes)
        {
            if (!volume.isValid() || !volume.isReady() || (volume.bytesTotal() <= 0)
                || (volume.bytesFree() < 0) || (volume.fileSystemType() == "tmpfs"))
                continue;

            disks.append(QJsonObject {
                {u"path"_s, volume.rootPath()},
                {u"total"_s, volume.bytesTotal()},
                {u"used"_s, volume.bytesTotal() - volume.bytesFree()},
                {u"available"_s, volume.bytesAvailable()}
            });
        }
        return disks;
    }

    void addTraffic(QJsonObject &traffic, const QString &key, const Monitor::Counters &delta)
    {
        QJsonObject totals = traffic.value(key).toObject();
        totals.insert(u"rx"_s, totals.value(u"rx"_s).toInteger() + delta.received);
        totals.insert(u"tx"_s, totals.value(u"tx"_s).toInteger() + delta.sent);
        traffic.insert(key, totals);
    }

    // Keep a running mean for each bucket. CPU may be unavailable on the first sample.
    void appendPoint(QJsonArray &series, const QJsonObject &point, const int step, const int duration)
    {
        const qint64 now = point.value(u"time"_s).toInteger();
        const qint64 bucket = now - (now % step);
        while (!series.isEmpty() && (series.first().toObject().value(u"time"_s).toInteger() <= (now - duration)))
            series.removeFirst();
        while (!series.isEmpty() && (series.last().toObject().value(u"time"_s).toInteger() > bucket))
            series.removeLast();

        QJsonObject average;
        if (!series.isEmpty() && (series.last().toObject().value(u"time"_s).toInteger() == bucket))
            average = series.takeAt(series.size() - 1).toObject();

        const int count = average.value(u"samples"_s).toInt();
        for (auto it = point.begin(); it != point.end(); ++it)
        {
            if (it.key() == u"time")
                continue;

            const QJsonValue previous = average.value(it.key());
            if (!previous.isDouble() || (step == SAMPLE_SECONDS))
                average.insert(it.key(), it.value());
            else if (it.value().isDouble())
                average.insert(it.key(), previous.toDouble() + ((it.value().toDouble() - previous.toDouble()) / (count + 1)));
        }
        average.insert(u"time"_s, bucket);
        average.insert(u"samples"_s, count + 1);
        series.append(average);
    }
}

void Monitor::History::setStep(const int seconds)
{
    if (m_step == seconds)
        return;

    QJsonArray rebinned;
    for (const QJsonValue value : std::as_const(m_seconds))
    {
        auto point = value.toObject();
        point.remove(u"samples"_s);
        appendPoint(rebinned, point, seconds, 3600);
    }
    m_seconds = rebinned;
    m_step = seconds;
}

void Monitor::History::record(const QDateTime &now, const QJsonObject &point, const Interfaces &interfaces)
{
    const QString date = now.date().toString(Qt::ISODate);
    const QString previousDate = m_traffic.value(u"date"_s).toString();
    if (date != previousDate)
    {
        if (date.left(7) != previousDate.left(7))
            m_traffic.remove(u"month"_s);
        m_traffic.remove(u"day"_s);
        m_traffic.insert(u"date"_s, date);
    }

    Counters host;
    Counters client;
    bool hasHost = false;
    for (auto it = interfaces.begin(); it != interfaces.end(); ++it)
    {
        const bool isClient = it.key() == CLIENT;
        hasHost |= !isClient;
        const auto last = m_previous.constFind(it.key());
        if (last == m_previous.cend())
            continue;

        Counters &delta = isClient ? client : host;
        delta.received += std::max<qint64>(0, it->received - last->received);
        delta.sent += std::max<qint64>(0, it->sent - last->sent);
    }
    m_previous = interfaces;
    for (const QString &period : {u"day"_s, u"month"_s})
    {
        QJsonObject totals = m_traffic.value(period).toObject();
        addTraffic(totals, u"client"_s, client);
        if (hasHost)
            addTraffic(totals, u"host"_s, host);
        m_traffic.insert(period, totals);
    }

    QJsonObject sample = point;
    sample.insert(u"time"_s, now.toSecsSinceEpoch());
    appendPoint(m_seconds, sample, m_step, 3600);
    appendPoint(m_minutes, sample, 60, 86400);
    appendPoint(m_hours, sample, 3600, 31 * 86400);
}

QJsonObject Monitor::History::traffic() const
{
    return m_traffic;
}

QJsonObject Monitor::History::series(const QString &range) const
{
    if (range == u"1h")
        return {{u"step"_s, m_step}, {u"points"_s, m_seconds}};
    if (range == u"24h")
        return {{u"step"_s, 60}, {u"points"_s, m_minutes}};
    if (range == u"31d")
        return {{u"step"_s, 3600}, {u"points"_s, m_hours}};
    return {};
}

QJsonObject Monitor::History::snapshot() const
{
    return {{u"step"_s, m_step}, {u"traffic"_s, m_traffic}, {u"seconds"_s, m_seconds}, {u"minutes"_s, m_minutes}, {u"hours"_s, m_hours}};
}

void Monitor::History::restore(const QJsonObject &data)
{
    m_step = data.value(u"step"_s).toInt(5);
    if ((m_step < 5) || (m_step > 60))
        m_step = 5;
    m_traffic = data.value(u"traffic"_s).toObject();
    m_seconds = data.value(u"seconds"_s).toArray();
    m_minutes = data.value(u"minutes"_s).toArray();
    m_hours = data.value(u"hours"_s).toArray();
    m_previous.clear();
}

Monitoring::Monitoring(QObject *parent)
    : QObject(parent)
    , m_path {(specialFolderLocation(SpecialFolder::Data) / Path(u"monitoring-v1.json"_s)).data()}
{
    QFile file(m_path);
    if (file.exists())
    {
        if (file.open(QIODevice::ReadOnly) && (file.size() <= (4 * 1024 * 1024)))
            m_history.restore(QJsonDocument::fromJson(file.readAll()).object());
        else
            LogMsg(tr("Cannot load monitoring history"), Log::WARNING);
    }

    connect(&m_diskScan, &QFutureWatcher<QJsonArray>::finished, this, [this]
    {
        m_disks = m_diskScan.result();
    });
    const auto refreshDisks = [this]
    {
        if (!m_diskScan.isRunning())
            m_diskScan.setFuture(QtConcurrent::run(scanDisks));
    };
    refreshDisks();
    sample();

    m_sampleTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_sampleTimer, &QTimer::timeout, this, &Monitoring::sample);
    connect(&m_diskTimer, &QTimer::timeout, this, refreshDisks);

    auto *saveTimer = new QTimer(this);
    connect(saveTimer, &QTimer::timeout, this, &Monitoring::save);
    saveTimer->start(5min);
}

void Monitoring::setIntervals(const int sampleSeconds, const int diskSeconds)
{
    m_history.setStep(sampleSeconds);
    if (m_sampleTimer.interval() != (sampleSeconds * 1000))
        m_sampleTimer.start(std::chrono::seconds(sampleSeconds));
    if (m_diskTimer.interval() != (diskSeconds * 1000))
        m_diskTimer.start(std::chrono::seconds(diskSeconds));
}

Monitoring::~Monitoring()
{
    m_save.waitForFinished();
    save();
    m_save.waitForFinished();
    if ((m_save.resultCount() == 0) || !m_save.result())
        LogMsg(tr("Cannot save monitoring history"), Log::WARNING);
}

void Monitoring::save()
{
    if (m_save.isRunning())
        return;

    if ((m_save.resultCount() > 0) && !m_save.result())
        LogMsg(tr("Cannot save monitoring history"), Log::WARNING);

    m_save = QtConcurrent::run([path = m_path, data = m_history.snapshot()]
    {
        QSaveFile file(path);
        const QByteArray bytes = QJsonDocument(data).toJson(QJsonDocument::Compact);
        return file.open(QIODevice::WriteOnly) && (file.write(bytes) == bytes.size()) && file.commit();
    });
}

void Monitoring::sample()
{
    const auto *session = BitTorrent::Session::instance();
    const auto &status = session->status();
    const auto torrents = session->torrents();
    const auto active = std::count_if(torrents.cbegin(), torrents.cend(), [](const BitTorrent::Torrent *torrent)
    {
        return torrent->isActive();
    });

    QJsonValue cpu;
    QJsonValue ramTotal;
    QJsonValue ramUsed;
#ifdef Q_OS_LINUX
    const auto fields = readProc(u"/proc/stat"_s).split('\n').first().simplified().split(' ');
    if ((fields.size() >= 9) && (fields.first() == "cpu"))
    {
        qint64 total = 0;
        for (int i = 1; i <= 8; ++i)
            total += fields[i].toLongLong();

        const qint64 idle = fields[4].toLongLong() + fields[5].toLongLong();
        if ((m_total > 0) && (total > m_total))
            cpu = std::clamp(100.0 - (100.0 * (idle - m_idle) / (total - m_total)), 0.0, 100.0);
        m_total = total;
        m_idle = idle;
    }

    qint64 total = 0;
    qint64 available = -1;
    const auto lines = readProc(u"/proc/meminfo"_s).split('\n');
    for (const QByteArray &line : lines)
    {
        if (line.startsWith("MemTotal:"))
            total = line.simplified().split(' ').value(1).toLongLong() * 1024;
        else if (line.startsWith("MemAvailable:"))
            available = line.simplified().split(' ').value(1).toLongLong() * 1024;
    }
    if ((total > 0) && (available >= 0) && (available <= total))
    {
        ramTotal = total;
        ramUsed = total - available;
    }
#endif

    QJsonValue diskPercent;
    for (const QJsonValue disk : std::as_const(m_disks))
    {
        const double percent = 100.0 * disk[u"used"_s].toDouble() / disk[u"total"_s].toDouble();
        diskPercent = std::max(percent, diskPercent.toDouble());
    }

    const auto now = QDateTime::currentDateTime();
    m_current = {
        {u"time"_s, now.toSecsSinceEpoch()},
        {u"cpu"_s, cpu},
        {u"ram_total"_s, ramTotal},
        {u"ram_used"_s, ramUsed},
        {u"disk_percent"_s, diskPercent},
        {u"download"_s, status.payloadDownloadRate},
        {u"upload"_s, status.payloadUploadRate},
        {u"active"_s, static_cast<qint64>(active)},
        {u"torrents"_s, torrents.size()}
    };
    auto counters = networkCounters();
    counters.insert(CLIENT, {status.totalDownload, status.totalUpload});
    m_history.record(now, m_current, counters);
}

QJsonObject Monitoring::info() const
{
    QJsonObject result = m_current;
    result.insert(u"disks"_s, m_disks);
    result.insert(u"traffic"_s, m_history.traffic());
    return result;
}

QJsonObject Monitoring::history(const QString &range) const
{
    return m_history.series(range);
}
