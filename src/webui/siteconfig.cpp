// SPDX-License-Identifier: GPL-2.0-or-later

#include "siteconfig.h"

#include <algorithm>

#include <QRegularExpression>
#include <QUrl>

#include "base/global.h"

bool Sites::Site::valid(const int panelPort) const
{
    static const QRegularExpression host {
        uR"(\A(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.)+[a-z](?:[a-z0-9-]{0,61}[a-z0-9])?\z)"_s};
    static const QRegularExpression folder {uR"(\A[a-zA-Z0-9][a-zA-Z0-9._-]{0,100}\z)"_s};
    static const QRegularExpression proxy {uR"(\Ahttp://127\.0\.0\.1:[1-9][0-9]{0,4}\z)"_s};

    if ((domain.size() > 253) || !host.match(domain).hasMatch()
        || ((engine != u"nginx") && (engine != u"apache") && (engine != u"caddy"))
        || (http < 1) || (http > 65535) || (https < 1) || (https > 65535)
        || (http == https) || (http == panelPort) || (https == panelPort))
        return false;

    if (type == u"static")
        return folder.match(target).hasMatch();

    const int port = QUrl(target).port();
    return (type == u"proxy") && proxy.match(target).hasMatch() && (port > 0)
        && (port != panelPort) && (port != http) && (port != https);
}

QJsonObject Sites::Site::json() const
{
    return {
        {u"domain"_s, domain}, {u"engine"_s, engine}, {u"type"_s, type}, {u"target"_s, target},
        {u"http"_s, http}, {u"https"_s, https}, {u"enabled"_s, enabled}, {u"tls"_s, tls}
    };
}

Sites::Site Sites::Site::fromJson(const QJsonObject &data)
{
    return {
        data.value(u"domain"_s).toString(), data.value(u"engine"_s).toString(),
        data.value(u"type"_s).toString(), data.value(u"target"_s).toString(),
        data.value(u"http"_s).toInt(), data.value(u"https"_s).toInt(),
        data.value(u"enabled"_s).toBool(), data.value(u"tls"_s).toBool()
    };
}

namespace
{
    using Sites::Site;

    QString caddy(const QList<Site> &sites, const QString &root)
    {
        QString output = u"{\n admin off\n skip_install_trust\n persist_config off\n http_port %1\n https_port %2\n}\n"_s
            .arg(sites.first().http).arg(sites.first().https);
        for (const Site &site : sites)
        {
            output += u"https://%1:%2 {\n"_s.arg(site.domain).arg(site.https);
            if (site.type == u"static")
                output += u" root * \"%1/%2\"\n file_server\n"_s.arg(root, site.target);
            else
                output += u" reverse_proxy %1\n"_s.arg(site.target);
            output += u"}\n";
        }
        return output;
    }

    QString nginx(const QList<Site> &sites, const QString &dir, const QString &root)
    {
        QString output = uR"conf(daemon off;
worker_processes 1;
pid nginx.pid;
error_log stderr warn;
events { worker_connections 1024; }
http {
 access_log off;
 client_body_temp_path body;
 proxy_temp_path proxy;
 fastcgi_temp_path fastcgi;
 scgi_temp_path scgi;
 uwsgi_temp_path uwsgi;
 include types.conf;
 default_type application/octet-stream;
 server { listen %1 default_server; server_name _; return 404; }
)conf"_s.arg(sites.first().http);
        for (const Site &site : sites)
        {
            output += u" server {\n  listen %1;\n  server_name %2;\n"_s.arg(site.http).arg(site.domain);
            output += u"  location ^~ /.well-known/acme-challenge/ { root \"%1/acme\"; }\n"_s.arg(dir);
            if (site.tls)
            {
                output += u"  listen %1 ssl;\n"_s.arg(site.https);
                output += u"  ssl_certificate \"%1/certs/live/%2/fullchain.pem\";\n  ssl_certificate_key \"%1/certs/live/%2/privkey.pem\";\n"_s
                    .arg(dir, site.domain);
            }
            if (site.type == u"static")
                output += u"  root \"%1/%2\";\n  disable_symlinks on;\n  index index.html;\n"_s.arg(root, site.target);
            else
            {
                output += uR"conf(  location / {
   proxy_pass %1;
   proxy_set_header Host $host;
   proxy_set_header X-Forwarded-For $remote_addr;
   proxy_set_header X-Forwarded-Proto $scheme;
   proxy_set_header X-Real-IP $remote_addr;
  }
)conf"_s.arg(site.target);
            }
            output += u" }\n";
        }
        return output + u"}\n";
    }

    QString apache(const QList<Site> &sites, const QString &dir, const QString &root, const QString &modules)
    {
        const bool tls = std::ranges::any_of(sites, &Site::tls);
        QStringList names {u"mpm_event"_s, u"unixd"_s, u"authz_core"_s, u"dir"_s, u"mime"_s,
            u"alias"_s, u"headers"_s, u"proxy"_s, u"proxy_http"_s};
        if (tls)
            names.append(u"ssl"_s);

        QString output = u"ServerRoot \"%1\"\nServerName localhost\nPidFile httpd.pid\nErrorLog /dev/stderr\n"_s.arg(dir);
        for (const auto &name : names)
            output += u"LoadModule %1_module \"%2/mod_%1.so\"\n"_s.arg(name, modules);
        output += uR"conf(TypesConfig types.conf
DirectoryIndex index.html
ProxyRequests Off
<Directory />
 Options None
 AllowOverride None
 Require all denied
</Directory>
<Directory "%1/acme">
 Require all granted
</Directory>
Listen %2
<VirtualHost *:%2>
 ServerName default.invalid
 <Location />
  Require all denied
 </Location>
</VirtualHost>
)conf"_s.arg(dir).arg(sites.first().http);
        if (tls)
            output += u"Listen %1 https\n"_s.arg(sites.first().https);

        for (const Site &site : sites)
        {
            for (const bool secure : {false, true})
            {
                if (secure && !site.tls)
                    continue;
                output += u"<VirtualHost *:%1>\n ServerName %2\n"_s.arg(secure ? site.https : site.http).arg(site.domain);
                if (secure)
                {
                    output += u" SSLEngine on\n SSLCertificateFile \"%1/certs/live/%2/fullchain.pem\"\n SSLCertificateKeyFile \"%1/certs/live/%2/privkey.pem\"\n"_s.arg(dir, site.domain);
                }
                output += u" Alias /.well-known/acme-challenge/ \"%1/acme/.well-known/acme-challenge/\"\n"_s.arg(dir);
                if (site.type == u"static")
                {
                    output += u" DocumentRoot \"%1/%2\"\n <Directory \"%1/%2\">\n  Require all granted\n </Directory>\n"_s
                        .arg(root, site.target);
                }
                else
                {
                    output += uR"conf( ProxyPreserveHost On
 RequestHeader unset X-Forwarded-For
 RequestHeader set X-Forwarded-Proto "%1"
 ProxyPass /.well-known/acme-challenge/ !
 ProxyPass / %2/
 ProxyPassReverse / %2/
)conf"_s.arg(secure ? u"https"_s : u"http"_s, site.target);
                }
                output += u"</VirtualHost>\n";
            }
        }
        return output;
    }
}

QString Sites::config(const QList<Site> &sites, const QString &dir, const QString &root, const QString &modules)
{
    if (sites.isEmpty())
        return {};
    if (sites.first().engine == u"caddy")
        return caddy(sites, root);
    if (sites.first().engine == u"apache")
        return apache(sites, dir, root, modules);
    return nginx(sites, dir, root);
}
