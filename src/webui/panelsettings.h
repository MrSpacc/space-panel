// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QHash>
#include <QJsonObject>

class Monitoring;

namespace Security
{
    class Guard;
}

class PanelSettings
{
public:
    PanelSettings(const QString &path, Monitoring *monitor, Security::Guard *guard);

    QJsonObject values() const;
    bool update(const QHash<QString, QString> &changes);
    static bool merge(QJsonObject &settings, const QHash<QString, QString> &changes);

private:
    void apply();

    QString m_path;
    Monitoring *m_monitor;
    Security::Guard *m_guard;
    QJsonObject m_values;
};
