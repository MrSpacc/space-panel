// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDateTime>
#include <QFutureWatcher>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

namespace Monitor
{
    struct Counters
    {
        qint64 received = 0;
        qint64 sent = 0;
    };

    using Interfaces = QHash<QByteArray, Counters>;

    class History
    {
    public:
        void setStep(int seconds);
        void record(const QDateTime &now, const QJsonObject &point, const Interfaces &interfaces);
        QJsonObject traffic() const;
        QJsonObject series(const QString &range) const;
        QJsonObject snapshot() const;
        void restore(const QJsonObject &data);

    private:
        int m_step = 5;
        Interfaces m_previous;
        QJsonObject m_traffic;
        QJsonArray m_seconds;
        QJsonArray m_minutes;
        QJsonArray m_hours;
    };
}

class Monitoring final : public QObject
{
public:
    explicit Monitoring(QObject *parent);
    ~Monitoring() override;

    void setIntervals(int sample, int disks);
    QJsonObject info() const;
    QJsonObject history(const QString &range) const;

private:
    void sample();
    void save();

    QTimer m_sampleTimer;
    QTimer m_diskTimer;
    Monitor::History m_history;
    QJsonObject m_current;
    QJsonArray m_disks;
    QFutureWatcher<QJsonArray> m_diskScan;
    QFuture<bool> m_save;
    qint64 m_total = 0;
    qint64 m_idle = 0;
    QString m_path;
};
