// SPDX-License-Identifier: GPL-2.0-or-later

#include "securitycontroller.h"

#include "base/global.h"
#include "webui/securityguard.h"
#include "apierror.h"

SecurityController::SecurityController(Security::Guard *guard, const QHostAddress &client, IApplication *app, QObject *parent)
    : APIController(app, parent)
    , m_guard {guard}
    , m_client {client}
{
}

void SecurityController::infoAction()
{
    setResult(m_guard->report(params().value(u"q"_s).left(64)));
}

void SecurityController::blockAction()
{
    changeBlock(true);
}

void SecurityController::unblockAction()
{
    changeBlock(false);
}

void SecurityController::changeBlock(const bool block)
{
    requireParams({u"ip"_s});
    const QString text = params().value(u"ip"_s);
    const QHostAddress address(text);
    if (address.isNull() || !address.scopeId().isEmpty() || (text != text.trimmed())
        || ((address.protocol() == QAbstractSocket::IPv4Protocol) && (text != address.toString())))
        throw APIError(APIErrorType::BadParams, tr("Invalid IP address"));

    if (block && (m_guard->trusted(address) || (Security::canonical(address) == Security::canonical(m_client))))
        throw APIError(APIErrorType::AccessDenied, tr("Protected IP address"));

    if (!m_guard->changeBlock(address, block))
        throw APIError(APIErrorType::Conflict, tr("Block list unchanged"));

    setResult(QJsonObject {{u"ok"_s, true}});
}
