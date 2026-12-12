// SPDX-License-Identifier: GPL-2.0-or-later

#include <QTest>

#include "base/global.h"
#include "webui/monitoring.h"

class TestWebUIMonitoring final : public QObject
{
    Q_OBJECT

private slots:
    void traffic() const
    {
        Monitor::History history;
        const QDateTime start {QDate(2026, 1, 30), QTime(23, 59, 50)};
        history.record(start, {}, {{"eth0", {100, 200}}, {":qbt", {70, 30}}});
        history.record(start.addSecs(5), {}, {{"eth0", {200, 300}}, {":qbt", {90, 40}}});
        QCOMPARE(history.traffic()[u"day"_s][u"host"_s][u"rx"_s].toInteger(), 100);
        QCOMPARE(history.traffic()[u"day"_s][u"client"_s][u"tx"_s].toInteger(), 10);

        history.record(start.addSecs(10), {}, {{"eth0", {230, 5}}, {"tun0", {600, 700}}});
        QCOMPARE(history.traffic()[u"day"_s][u"host"_s][u"rx"_s].toInteger(), 30);
        QCOMPARE(history.traffic()[u"month"_s][u"host"_s][u"tx"_s].toInteger(), 100);
        QCOMPARE(history.traffic()[u"month"_s][u"host"_s][u"rx"_s].toInteger(), 130);

        Monitor::History restored;
        restored.restore(history.snapshot());
        restored.record(start.addSecs(15), {}, {{"eth0", {400, 900}}});
        QCOMPARE(restored.traffic()[u"month"_s][u"host"_s][u"rx"_s].toInteger(), 130);
        restored.record(start.addDays(2), {}, {{"eth0", {500, 930}}});
        QCOMPARE(restored.traffic()[u"month"_s][u"host"_s][u"tx"_s].toInteger(), 30);
    }

    void history() const
    {
        Monitor::History history;
        const auto start = QDateTime::fromSecsSinceEpoch(0);
        for (int i = 0; i <= 720; ++i)
            history.record(start.addSecs(5 * i), {{u"download"_s, i}}, {});

        QVERIFY(history.series(u"invalid"_s).isEmpty());
        QCOMPARE(history.series(u"1h"_s)[u"points"_s].toArray().size(), 720);
        const auto minutes = history.series(u"24h"_s)[u"points"_s].toArray();
        QCOMPARE(minutes.size(), 61);
        QCOMPARE(minutes.first().toObject()[u"download"_s].toDouble(), 5.5);
        QCOMPARE(history.series(u"31d"_s)[u"points"_s].toArray().size(), 2);

        history.record(start.addDays(32), {}, {});
        QCOMPARE(history.series(u"31d"_s)[u"points"_s].toArray().size(), 1);
    }
};

QTEST_APPLESS_MAIN(TestWebUIMonitoring)
#include "testwebuimonitoring.moc"
