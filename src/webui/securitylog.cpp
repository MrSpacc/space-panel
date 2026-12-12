// SPDX-License-Identifier: GPL-2.0-or-later

#include "securitylog.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

#include "base/global.h"

namespace
{
    qint64 parseTime(const QString &text)
    {
        if ((text.size() != 26) || ((text[21] != u'+') && (text[21] != u'-')))
            return 0;

        const auto date = QLocale::c().toDateTime(text.left(20) + u" GMT", u"dd/MMM/yyyy:HH:mm:ss t"_s);
        bool ok = false;
        const int offset = text.right(4).toInt(&ok);
        if (!ok || !date.isValid() || ((offset % 100) >= 60) || (offset > 1400))
            return 0;

        const int seconds = (((offset / 100) * 60) + (offset % 100)) * 60;
        return date.toSecsSinceEpoch() + ((text[21] == u'+') ? -seconds : seconds);
    }
}

QHostAddress Security::canonical(const QHostAddress &address)
{
    bool ipv4 = false;
    const quint32 number = address.toIPv4Address(&ipv4);
    return ipv4 ? QHostAddress(number) : address;
}

std::optional<Security::Event> Security::parse(const QString &source, const QByteArray &line)
{
    Event event;
    event.source = source;
    if (source == u"ssh")
    {
        static const QRegularExpression pattern {
            uR"((?:^|\s)sshd(?:-session)?\[\d+\]: Failed password for (?:invalid user )?\S+ from ([0-9a-fA-F:.]+) port \d+)"_s};
        const auto match = pattern.match(QString::fromUtf8(line));
        if (!match.hasMatch())
            return std::nullopt;

        event.address.setAddress(match.captured(1));
        event.method = u"SSH"_s;
        event.authFailure = true;
        event.time = QDateTime::currentSecsSinceEpoch();
    }
    else if (source == u"caddy")
    {
        const auto object = QJsonDocument::fromJson(line).object();
        const auto request = object.value(u"request"_s).toObject();
        event.address.setAddress(request.value(u"remote_ip"_s).toString());
        event.method = request.value(u"method"_s).toString();
        event.path = request.value(u"uri"_s).toString();
        event.status = object.value(u"status"_s).toInt();
        event.size = object.value(u"size"_s).toInteger();
        const double ts = object.value(u"ts"_s).toDouble();
        if ((ts > 0) && (ts < 1e11))
            event.time = static_cast<qint64>(ts);
    }
    else if ((source == u"nginx") || (source == u"apache"))
    {
        static const QRegularExpression pattern {
            uR"re(^(?:\S+:[0-9]+\s+)?([0-9a-fA-F:.]+)\s+\S+\s+\S+\s+\[([^\]]+)\]\s+"([^"]*)"\s+(\d{3})\s+(\d+|-)(?:\s|$))re"_s};
        const auto match = pattern.match(QString::fromUtf8(line));
        if (!match.hasMatch())
            return std::nullopt;

        event.address.setAddress(match.captured(1));
        event.time = parseTime(match.captured(2));
        const auto request = match.captured(3).split(u' ', Qt::SkipEmptyParts);
        event.method = request.value(0);
        event.path = request.value(1);
        event.status = match.captured(4).toInt();
        event.size = match.captured(5).toLongLong();
    }
    else
    {
        return std::nullopt;
    }

    if (event.address.isNull() || (event.time <= 0) || event.method.isEmpty()
        || ((source != u"ssh") && ((event.status < 100) || (event.status > 599)))
        || (event.size < 0) || (event.size > (1LL << 50)))
        return std::nullopt;

    event.address = canonical(event.address);
    event.method.truncate(16);
    event.path = event.path.section(u'?', 0, 0).left(256);
    return event;
}

Security::Batch Security::readLogs(QList<Source> sources)
{
    Batch result;
    for (Source &source : sources)
    {
        if (source.path.isEmpty())
        {
            source.state = u"off"_s;
            continue;
        }

        QFile file(source.path);
        if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly))
        {
            source.state = file.exists() ? u"unreadable"_s : u"missing"_s;
            continue;
        }

        quint64 inode = 0;
#ifdef Q_OS_UNIX
        struct stat info {};
        if ((fstat(file.handle(), &info) != 0) || !S_ISREG(info.st_mode))
        {
            source.state = u"unreadable"_s;
            continue;
        }
        inode = info.st_ino;
#endif
        const qint64 size = file.size();
        // First connection starts at EOF. Resume a saved cursor for statistics only.
        if (source.offset < 0)
        {
            source.offset = size;
            if ((size > 0) && file.seek(size - 1))
                source.skipping = (file.read(1) != "\n");
        }
        else if ((source.inode != inode) || (size < source.offset))
        {
            source.offset = 0;
            source.skipping = false;
        }
        if (source.resumeBoundary < 0)
            source.resumeBoundary = size;
        else if ((source.inode != inode) || (source.resumeBoundary > size))
            source.resumeBoundary = 0;
        source.inode = inode;
        if (!file.seek(source.offset))
        {
            source.state = u"unreadable"_s;
            continue;
        }

        source.state = u"ok"_s;
        const qint64 end = source.offset + (512 * 1024);
        for (int i = 0; (i < 1000) && (file.pos() < end) && !file.atEnd(); ++i)
        {
            const QByteArray line = file.readLine(32768);
            if (!line.endsWith('\n'))
            {
                if (line.size() < 32767)
                    break;

                source.skipping = true;
                source.offset = file.pos();
                continue;
            }

            source.offset = file.pos();
            if (source.skipping)
            {
                source.skipping = false;
                ++source.invalid;
                continue;
            }

            if (auto event = parse(source.name, line))
            {
                event->historical = (source.offset <= source.resumeBoundary);
                result.events.append(std::move(*event));
                ++source.parsed;
            }
            else if (source.name != u"ssh")
            {
                ++source.invalid;
            }
        }
        if (file.error() != QFileDevice::NoError)
            source.state = u"unreadable"_s;
    }
    result.sources = std::move(sources);
    return result;
}
