// SPDX-License-Identifier: GPL-2.0-or-later

#include "panelsettings.h"

#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>

#include "base/global.h"
#include "monitoring.h"
#include "securityguard.h"

PanelSettings::PanelSettings(const QString &path, Monitoring *monitor, Security::Guard *guard)
    : m_path {path}
    , m_monitor {monitor}
    , m_guard {guard}
    , m_values {
        {u"sample_seconds"_s, 5}, {u"disk_seconds"_s, 30},
        {u"auto_block"_s, !guard->autoLocked()}, {u"auto_locked"_s, guard->autoLocked()},
        {u"flood_limit"_s, 120}, {u"login_limit"_s, 12}, {u"ssh_limit"_s, 6},
        {u"scan_limit"_s, 25}, {u"forbidden_limit"_s, 50}, {u"ban_seconds"_s, 900}
    }
{
    QFile file(path);
    if (file.open(QIODevice::ReadOnly))
    {
        const auto data = QJsonDocument::fromJson(file.read(8192)).object();
        for (auto it = data.begin(); it != data.end(); ++it)
            merge(m_values, {{it.key(), it.value().toVariant().toString()}});
    }
    apply();
}

bool PanelSettings::merge(QJsonObject &settings, const QHash<QString, QString> &changes)
{
    static const QHash<QString, std::pair<int, int>> limits {
        {u"disk_seconds"_s, {10, 600}}, {u"flood_limit"_s, {30, 1000}},
        {u"login_limit"_s, {2, 100}}, {u"ssh_limit"_s, {2, 100}},
        {u"scan_limit"_s, {5, 200}}, {u"forbidden_limit"_s, {5, 500}},
        {u"ban_seconds"_s, {60, 900}}
    };
    if (changes.isEmpty())
        return false;

    QJsonObject next = settings;
    for (auto it = changes.begin(); it != changes.end(); ++it)
    {
        if (it.key() == u"auto_block")
        {
            if ((it.value() != u"true") && (it.value() != u"false"))
                return false;
            if ((it.value() == u"true") && settings.value(u"auto_locked"_s).toBool())
                return false;
            next.insert(it.key(), it.value() == u"true");
            continue;
        }

        bool ok = false;
        const int number = it.value().toInt(&ok);
        if (!ok)
            return false;
        if (it.key() == u"sample_seconds")
        {
            if (!QList<int> {5, 10, 15, 30, 60}.contains(number))
                return false;
        }
        else
        {
            const auto limit = limits.constFind(it.key());
            if ((limit == limits.cend()) || (number < limit->first) || (number > limit->second))
                return false;
        }
        next.insert(it.key(), number);
    }
    settings = next;
    return true;
}

QJsonObject PanelSettings::values() const
{
    return m_values;
}

bool PanelSettings::update(const QHash<QString, QString> &changes)
{
    auto next = m_values;
    if (!merge(next, changes))
        return false;
    QSaveFile file(m_path);
    const QByteArray data = QJsonDocument(next).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || (file.write(data) != data.size()) || !file.commit())
        return false;

    m_values = next;
    apply();
    return true;
}

void PanelSettings::apply()
{
    m_monitor->setIntervals(m_values.value(u"sample_seconds"_s).toInt(), m_values.value(u"disk_seconds"_s).toInt());
    m_guard->configure(m_values);
}
