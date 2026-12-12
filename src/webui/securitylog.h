// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>

#include <QHostAddress>
#include <QJsonObject>
#include <QList>

namespace Security
{
    struct Event
    {
        QString source;
        QHostAddress address;
        QString method;
        QString path;
        int status = 0;
        qint64 size = 0;
        qint64 time = 0;
        bool authFailure = false;
        bool historical = false;
    };

    struct Source
    {
        QString name;
        QString path;
        QString state;
        qint64 parsed = 0;
        qint64 invalid = 0;
        qint64 offset = -1;
        quint64 inode = 0;
        bool skipping = false;
        qint64 resumeBoundary = 0;
    };

    struct Batch
    {
        QList<Source> sources;
        QList<Event> events;
    };

    QHostAddress canonical(const QHostAddress &address);
    std::optional<Event> parse(const QString &source, const QByteArray &line);
    Batch readLogs(QList<Source> sources);
}
