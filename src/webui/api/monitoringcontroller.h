// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "apicontroller.h"

class Monitoring;

class MonitoringController final : public APIController
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(MonitoringController)

public:
    MonitoringController(Monitoring *monitoring, IApplication *app, QObject *parent);

private slots:
    void infoAction();
    void historyAction();

private:
    Monitoring *m_monitoring;
};
