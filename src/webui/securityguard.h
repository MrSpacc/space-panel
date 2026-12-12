// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QCache>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QQueue>
#include <QSet>

#include "base/utils/net.h"
#include "securitylog.h"

namespace Security
{
    class Guard final : public QObject
    {
    public:
        explicit Guard(const QString &dataPath, QObject *parent = nullptr);
        ~Guard() override;

        bool autoLocked() const;
        void configure(const QJsonObject &values);
        void setProxies(const QList<Utils::Net::Subnet> &proxies);
        void record(const Event &event);
        bool trusted(const QHostAddress &address) const;
        bool blocked(const QHostAddress &address) const;
        bool changeBlock(const QHostAddress &address, bool block);
        QJsonObject report(const QString &filter) const;

    private:
        struct Peer
        {
            qint64 requests = 0;
            qint64 forbidden = 0;
            qint64 failures = 0;
            qint64 lastSeen = 0;
            QHash<QString, QQueue<qint64>> windows;
            QHash<QString, qint64> notified;
        };

        void alert(const QString &ip, const QString &source, const QString &kind, const QString &action);
        bool ban(const QString &ip, const QString &kind);
        void poll();
        void maintain();
        void restore();
        void save();
        void syncFirewall();

        QList<Utils::Net::Subnet> m_trusted;
        QList<Utils::Net::Subnet> m_proxies;
        QSet<QHostAddress> m_local;
        QCache<QString, Peer> m_peers {8192};
        QHash<QString, QJsonObject> m_blocks;
        QJsonArray m_alerts;
        QJsonArray m_recent;
        QList<Source> m_sources;
        QFutureWatcher<Batch> m_reader;
        QFuture<bool> m_write;
        QFutureWatcher<bool> m_sync;
        QString m_path;
        QString m_firewall;
        QJsonObject m_settings;
        bool m_autoLocked = false;
        bool m_auto = true;
        bool m_syncNeeded = false;
        bool m_reading = false;
        bool m_dirty = false;
        qint64 m_requests = 0;
        qint64 m_forbidden = 0;
        qint64 m_failures = 0;
        qint64 m_bytes = 0;
        qint64 m_alertCount = 0;
        qint64 m_native = 0;
    };
}
