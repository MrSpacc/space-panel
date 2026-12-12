// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QMap>
#include <QSet>
#include <QThread>

#include "siteconfig.h"

namespace Sites
{
    class Runtime;

    class Manager final : public QObject
    {
    public:
        Manager(const QString &dir, int panelPort, QObject *parent);
        ~Manager() override;

        QJsonObject info() const;
        void apply(const QString &action, const QHash<QString, QString> &params);

    private:
        using Registry = QMap<QString, Site>;

        void deploy(const QString &engine, const Registry &next, const QString &domain = {}, const QString &email = {});
        void resume();
        bool store(const Registry &registry) const;

        QString m_dir;
        QString m_root;
        int m_panelPort;
        Registry m_sites;
        QMap<QString, QString> m_programs;
        QMap<QString, QString> m_errors;
        QString m_error;
        QStringList m_pending;
        QSet<QString> m_running;
        bool m_busy = false;
        QThread m_thread;
        Runtime *m_runtime = nullptr;
    };
}
