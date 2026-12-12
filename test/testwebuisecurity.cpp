// SPDX-License-Identifier: GPL-2.0-or-later

#include <QTemporaryDir>
#include <QTest>

#include "base/global.h"
#include "webui/securityguard.h"

class TestWebUISecurity final : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        qunsetenv("QBT_GUARD_NFT");
        qunsetenv("QBT_GUARD_TRUSTED");
        qunsetenv("QBT_GUARD_AUTO");
        for (const QByteArray key : {"NGINX", "APACHE", "CADDY", "SSH"})
        {
            const QByteArray name = "QBT_GUARD_" + key + "_LOG";
            qunsetenv(name.constData());
        }
    }

    void formats() const
    {
        const QByteArray line = R"(2001:db8::1 - - [01/Jan/2026:03:00:00 +0300] "GET /page?token=hidden HTTP/1.1" 403 25 "-" "agent")";
        for (const QString &server : {u"apache"_s, u"nginx"_s})
        {
            const auto event = Security::parse(server, line);
            QVERIFY(event);
            QCOMPARE(event->time, 1767225600);
            QCOMPARE(event->path, u"/page"_s);
            QCOMPARE(event->status, 403);
            QCOMPARE(event->address.toString(), u"2001:db8::1"_s);
            QVERIFY(!Security::parse(server, "invalid"));
        }

        const auto caddy = Security::parse(u"caddy"_s,
            R"({"ts":1767225600.9,"request":{"remote_ip":"::ffff:192.0.2.1","method":"POST","uri":"/login?secret"},"status":401,"size":72})");
        QVERIFY(caddy);
        QCOMPARE(caddy->address.toString(), u"192.0.2.1"_s);
        QCOMPARE(caddy->path, u"/login"_s);
        QCOMPARE(caddy->size, 72);
        QVERIFY(!Security::parse(u"caddy"_s, "{}"));
        QVERIFY(Security::parse(u"ssh"_s, "host sshd[51]: Failed password for invalid user x from 192.0.2.1 port 500 ssh2"));
        QVERIFY(!Security::parse(u"ssh"_s, "host sshd[51]: Accepted password for x from 192.0.2.1 port 500 ssh2"));
    }

    void tail()
    {
        QTemporaryDir dir;
        QFile file(dir.filePath(u"access.log"_s));
        const QByteArray line = R"(192.0.2.1 - - [01/Jan/2026:00:00:00 +0000] "GET / HTTP/1.1" 200 -)";
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(line + '\n');
        file.flush();
        auto batch = Security::readLogs({{u"nginx"_s, file.fileName(), {}}});
        QVERIFY(batch.events.isEmpty());
        file.write(line);
        file.flush();
        batch = Security::readLogs(batch.sources);
        QVERIFY(batch.events.isEmpty());
        file.write("\n");
        file.flush();
        batch = Security::readLogs(batch.sources);
        QCOMPARE(batch.events.size(), 1);
        file.close();
        const QString path = file.fileName();
        QVERIFY(file.rename(path + u".old"));
        file.setFileName(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(line + '\n' + line + '\n');
        file.close();
        batch = Security::readLogs(batch.sources);
        QCOMPARE(batch.events.size(), 2);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(line + '\n');
        file.close();
        batch = Security::readLogs(batch.sources);
        QCOMPARE(batch.events.size(), 1);
        QVERIFY(Security::readLogs(batch.sources).events.isEmpty());
    }

    void rules_data()
    {
        QTest::addColumn<QString>("source");
        QTest::addColumn<QString>("path");
        QTest::addColumn<int>("status");
        QTest::addColumn<int>("threshold");
        QTest::addColumn<QString>("kind");
        QTest::newRow("web") << u"webui"_s << u"/api/v2/auth/login"_s << 401 << 12 << u"web_bruteforce"_s;
        QTest::newRow("ssh") << u"ssh"_s << QString() << 0 << 6 << u"ssh_bruteforce"_s;
        QTest::newRow("flood") << u"caddy"_s << u"/"_s << 200 << 120 << u"http_flood"_s;
        QTest::newRow("scan") << u"nginx"_s << u"/.env"_s << 404 << 25 << u"vulnerability_scan"_s;
        QTest::newRow("forbidden") << u"apache"_s << u"/"_s << 403 << 50 << u"403_threshold"_s;
    }

    void rules()
    {
        QFETCH(QString, source);
        QFETCH(QString, path);
        QFETCH(int, status);
        QFETCH(int, threshold);
        QFETCH(QString, kind);
        Security::Guard guard({});
        Security::Event event {source, QHostAddress(u"192.0.2.1"_s), u"GET"_s, path, status, 0,
            QDateTime::currentSecsSinceEpoch(), source == u"ssh"};
        for (int i = 0; i < threshold - 1; ++i)
            guard.record(event);
        QVERIFY(!guard.blocked(event.address));
        guard.record(event);
        QVERIFY(guard.blocked(event.address));
        QCOMPARE(guard.report({})[u"alerts"_s].toArray().first().toObject()[u"kind"_s].toString(), kind);
        QVERIFY(guard.changeBlock(event.address, false));
        QVERIFY(!guard.blocked(event.address));
        event.time -= 600;
        for (int i = 0; i < threshold; ++i)
            guard.record(event);
        QVERIFY(!guard.blocked(event.address));
    }

    void observeOnly()
    {
        qputenv("QBT_GUARD_AUTO", "0");
        Security::Guard guard({});
        qunsetenv("QBT_GUARD_AUTO");
        Security::Event event {u"ssh"_s, QHostAddress(u"192.0.2.10"_s), u"SSH"_s, {}, 0, 0,
            QDateTime::currentSecsSinceEpoch(), true, true};
        for (int i = 0; i < 6; ++i)
            guard.record(event);
        QCOMPARE(guard.report({})[u"alerts_count"_s].toInteger(), 0);
        event.historical = false;
        for (int i = 0; i < 12; ++i)
            guard.record(event);
        QCOMPARE(guard.report({})[u"alerts_count"_s].toInteger(), 1);
        QVERIFY(!guard.blocked(event.address));
        QVERIFY(guard.changeBlock(event.address, true));
    }

    void persistence()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"state.json"_s);
        const QHostAddress address(u"2001:db8::1"_s);
        {
            Security::Guard guard(path);
            QVERIFY(!guard.changeBlock(QHostAddress::LocalHost, true));
            QVERIFY(!guard.changeBlock(QHostAddress(u"::ffff:127.0.0.1"_s), true));
            QVERIFY(guard.changeBlock(address, true));
        }
        Security::Guard restored(path);
        QVERIFY(restored.blocked(address));
        restored.setProxies({{address, 128}});
        QVERIFY(!restored.blocked(address));
        QVERIFY(!restored.changeBlock(address, true));
    }
};

QTEST_GUILESS_MAIN(TestWebUISecurity)
#include "testwebuisecurity.moc"
