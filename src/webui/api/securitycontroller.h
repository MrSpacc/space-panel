// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QHostAddress>

#include "apicontroller.h"

namespace Security
{
    class Guard;
}

class SecurityController final : public APIController
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(SecurityController)

public:
    SecurityController(Security::Guard *guard, const QHostAddress &client, IApplication *app, QObject *parent);

private slots:
    void infoAction();
    void blockAction();
    void unblockAction();

private:
    void changeBlock(bool block);

    Security::Guard *m_guard;
    const QHostAddress &m_client;
};
