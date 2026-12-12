// SPDX-License-Identifier: GPL-2.0-or-later

#include "monitoringcontroller.h"

#include "base/global.h"
#include "webui/monitoring.h"
#include "apierror.h"

MonitoringController::MonitoringController(Monitoring *monitoring, IApplication *app, QObject *parent)
    : APIController(app, parent)
    , m_monitoring {monitoring}
{
}

void MonitoringController::infoAction()
{
    setResult(m_monitoring->info());
}

void MonitoringController::historyAction()
{
    const QString range = params().value(u"range"_s, u"1h"_s);
    const QJsonObject result = m_monitoring->history(range);
    if (result.isEmpty())
        throw APIError(APIErrorType::BadParams, tr("Invalid monitoring range"));

    setResult(result);
}
