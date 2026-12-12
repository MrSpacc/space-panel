// SPDX-License-Identifier: GPL-2.0-or-later

#include "panelcontroller.h"

#include "base/global.h"
#include "webui/panelsettings.h"
#include "webui/sitemanager.h"
#include "apierror.h"

PanelController::PanelController(PanelSettings *settings, IApplication *app, QObject *parent)
    : APIController(app, parent)
    , m_settings {settings}
{
}

void PanelController::settingsAction()
{
    setResult(m_settings->values());
}

void PanelController::configureAction()
{
    if (!m_settings->update(params()))
        throw APIError(APIErrorType::BadParams, tr("Invalid settings or unwritable profile"));
    settingsAction();
}

SitesController::SitesController(Sites::Manager *manager, IApplication *app, QObject *parent)
    : APIController(app, parent)
    , m_manager {manager}
{
}

void SitesController::infoAction()
{
    setResult(m_manager->info());
}

void SitesController::apply(const QString &action)
{
    requireParams({u"domain"_s});
    m_manager->apply(action, params());
    setResult(QJsonObject {{u"ok"_s, true}});
}

void SitesController::saveAction()
{
    apply(u"save"_s);
}

void SitesController::startAction()
{
    apply(u"start"_s);
}

void SitesController::stopAction()
{
    apply(u"stop"_s);
}

void SitesController::removeAction()
{
    apply(u"remove"_s);
}

void SitesController::certificateAction()
{
    apply(u"certificate"_s);
}
