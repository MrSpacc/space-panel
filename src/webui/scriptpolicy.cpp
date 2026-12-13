// SPDX-License-Identifier: GPL-2.0-or-later

#include "scriptpolicy.h"

#include <QCryptographicHash>
#include <QRegularExpression>

#include "base/global.h"

namespace
{
    QString source(const QString &text)
    {
        const auto digest = QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256);
        return u" 'sha256-"_s + QString::fromLatin1(digest.toBase64()) + u'\'';
    }
}

QString ScriptPolicy::hashes(const QString &html, const bool fragment)
{
    static const QRegularExpression script {uR"(<script\b[^>]*>(.*?)</script>)"_s,
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption};
    QString result;
    QString combined;
    auto matches = script.globalMatch(html);
    while (matches.hasNext())
    {
        const auto match = matches.next();
        QString body = match.captured(1);
        if (fragment)
        {
            // MooTools stripScripts concatenates every body, including empty
            // external tags, appending one LF after each before Browser.exec.
            combined += body;
            combined += u'\n';
        }
        else if (!body.isEmpty())
        {
            // HTML parsing normalizes line endings in standalone documents.
            body.replace(u"\r\n"_s, u"\n"_s).replace(u'\r', u'\n');
            result += source(body);
        }
    }
    return combined.isEmpty() ? result : source(combined);
}
