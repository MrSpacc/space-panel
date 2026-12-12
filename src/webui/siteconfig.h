// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QJsonObject>
#include <QList>

namespace Sites
{
    struct Site
    {
        QString domain;
        QString engine;
        QString type;
        QString target;
        int http = 80;
        int https = 443;
        bool enabled = false;
        bool tls = false;

        bool valid(int panelPort) const;
        QJsonObject json() const;
        static Site fromJson(const QJsonObject &data);
    };

    QString config(const QList<Site> &sites, const QString &dir, const QString &root, const QString &modules);
}
