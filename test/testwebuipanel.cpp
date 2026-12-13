// SPDX-License-Identifier: GPL-2.0-or-later

#include <QTest>

#include "base/global.h"
#include "webui/monitoring.h"
#include "webui/panelsettings.h"
#include "webui/siteconfig.h"
#include "webui/systemsites.h"

class TestWebUIPanel final : public QObject
{
    Q_OBJECT

private slots:
    void caddySites()
    {
        const QStringList input = QStringLiteral(
            "# existing settings\n:80 {\n file_server\n}\n"
            "example.org, www.example.org {\n encode gzip\n handle {\n"
            "  reverse_proxy 127.0.0.1:8123 # keep\n }\n}\n"
            "panel.example.org {\n reverse_proxy 127.0.0.1:8080\n}\n"
            "static.example.org {\n root * /var/www/demo\n file_server\n}\n").split(u'\n');
        const auto sites = Sites::System::parse(input, u"caddy"_s, 8080, {});
        QCOMPARE(sites.size(), 3);
        QCOMPARE(sites[0].names.size(), 2);
        QCOMPARE(sites[0].target, u"http://127.0.0.1:8123"_s);
        QVERIFY(!sites[1].writable);
        QVERIFY(sites[1].changed(input, u"stop"_s, {}, 8080).isEmpty());
        QCOMPARE(sites[2].target, u"/var/www/demo"_s);
        const auto stopped = sites[0].changed(input, u"stop"_s, {}, 8080);
        const auto disabled = Sites::System::parse(stopped, u"caddy"_s, 8080, {});
        QCOMPARE(disabled.size(), 3);
        QVERIFY(!disabled[0].enabled);
        QCOMPARE(disabled[0].changed(stopped, u"start"_s, {}, 8080), input);
        auto expected = input;
        expected[7] = u"  reverse_proxy http://127.0.0.1:9000 # keep"_s;
        QCOMPARE(sites[0].changed(input, u"save"_s, u"http://127.0.0.1:9000"_s, 8080), expected);
        for (const auto &bad : {u"http://127.0.0.1:8080"_s, u"http://127.0.0.1:2019"_s, u"http://127.0.0.1:80\n}"_s})
            QVERIFY(sites[0].changed(input, u"save"_s, bad, 8080).isEmpty());
        QVERIFY(sites[2].changed(input, u"save"_s, u"/var/www/../private"_s, 8080).isEmpty());
        QVERIFY(!Sites::System::parse(input, u"caddy"_s, 8080, {u"www.example.org"_s}).first().writable);
    }

    void otherSites()
    {
        const auto nginx = Sites::System::parse(
            QStringLiteral("server {\n server_name example.org;\n location / {\n proxy_pass http://127.0.0.1:3000;\n }\n}").split(u'\n'),
            u"nginx"_s, 8080, {});
        QCOMPARE(nginx.size(), 1);
        QCOMPARE(nginx.first().target, u"http://127.0.0.1:3000"_s);
        const auto apache = Sites::System::parse(
            QStringLiteral("<VirtualHost *:80>\n ServerName example.org\n DocumentRoot /var/www/site\n</VirtualHost>").split(u'\n'),
            u"apache"_s, 8080, {});
        QCOMPARE(apache.size(), 1);
        QCOMPARE(apache.first().target, u"/var/www/site"_s);
        QVERIFY(Sites::System::parse({u"example.org {"_s}, u"caddy"_s, 8080, {}).isEmpty());
    }

    void settings()
    {
        QJsonObject data {{u"auto_locked"_s, true}, {u"auto_block"_s, false}};
        QVERIFY(!PanelSettings::merge(data, {{u"auto_block"_s, u"true"_s}}));
        QVERIFY(!PanelSettings::merge(data, {{u"auto_locked"_s, u"false"_s}}));
        QVERIFY(!PanelSettings::merge(data, {{u"ban_seconds"_s, u"901"_s}, {u"disk_seconds"_s, u"60"_s}}));
        QVERIFY(!data.contains(u"disk_seconds"_s));
        QVERIFY(!PanelSettings::merge(data, {{u"sample_seconds"_s, u"0"_s}}));
        QVERIFY(PanelSettings::merge(data, {{u"sample_seconds"_s, u"15"_s}, {u"login_limit"_s, u"5"_s}}));
        QCOMPARE(data.value(u"sample_seconds"_s).toInt(), 15);
        QCOMPARE(data.value(u"login_limit"_s).toInt(), 5);
    }

    void sampling()
    {
        Monitor::History history;
        for (int i = 0; i < 6; ++i)
            history.record(QDateTime::fromSecsSinceEpoch(i * 5), {{u"download"_s, i}}, {});
        history.setStep(15);
        Monitor::History restored;
        restored.restore(history.snapshot());
        const auto result = restored.series(u"1h"_s);
        QCOMPARE(result.value(u"step"_s).toInt(), 15);
        const auto points = result.value(u"points"_s).toArray();
        QCOMPARE(points.size(), 2);
        QCOMPARE(points.first().toObject().value(u"download"_s).toDouble(), 1.);
    }

    void targets()
    {
        Sites::Site site {u"demo.example.org"_s, u"nginx"_s, u"static"_s, u"public"_s};
        QVERIFY(site.valid(8080));
        QVERIFY(!site.valid(80));
        for (const auto &bad : {u".."_s, u"/srv"_s, u"name\n"_s, u"../dir"_s, u"file;name"_s})
        {
            site.target = bad;
            QVERIFY(!site.valid(8080));
        }
        site.type = u"proxy"_s;
        for (const auto &bad : {u"http://127.0.0.1:8080"_s, u"http://127.0.0.1:80"_s,
                 u"http://127.0.0.1:99999"_s, u"http://example.org:9000"_s, u"http://127.0.0.1:5000/path"_s})
        {
            site.target = bad;
            QVERIFY(!site.valid(8080));
        }
        site.target = u"http://127.0.0.1:9000"_s;
        QVERIFY(site.valid(8080));
        QCOMPARE(Sites::Site::fromJson(site.json()).json(), site.json());
        site.domain = u"example.org\n"_s;
        QVERIFY(!site.valid(8080));
    }

    void configuration()
    {
        for (const auto &engine : {u"nginx"_s, u"apache"_s, u"caddy"_s})
        {
            const Sites::Site first {u"a.example.org"_s, engine, u"static"_s, u"public"_s, 80, 443, true, true};
            const Sites::Site second {u"b.example.org"_s, engine, u"proxy"_s, u"http://127.0.0.1:9000"_s};
            const auto result = Sites::config({first, second}, u"/engine"_s, u"/www"_s, u"/modules"_s);
            QVERIFY(result.contains(u"/www/public"));
            QVERIFY(result.contains(second.target));
            QVERIFY(result.contains(first.domain));
            QVERIFY(result.contains(second.domain));
            if (engine != u"caddy")
            {
                QVERIFY(result.contains(u"/.well-known/acme-challenge/"));
                QVERIFY(result.contains(u"/certs/live/a.example.org/privkey.pem"));
            }
            else
            {
                QVERIFY(result.contains(u"admin off"));
            }
        }
    }
};

QTEST_APPLESS_MAIN(TestWebUIPanel)
#include "testwebuipanel.moc"
