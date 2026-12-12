// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "apicontroller.h"

class PanelSettings;

namespace Sites
{
    class Manager;
}

class PanelController final : public APIController
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(PanelController)

public:
    PanelController(PanelSettings *settings, IApplication *app, QObject *parent);

private slots:
    void settingsAction();
    void configureAction();

private:
    PanelSettings *m_settings;
};

class SitesController final : public APIController
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(SitesController)

public:
    SitesController(Sites::Manager *manager, IApplication *app, QObject *parent);

private slots:
    void infoAction();
    void saveAction();
    void startAction();
    void stopAction();
    void removeAction();
    void certificateAction();

private:
    void apply(const QString &action);

    Sites::Manager *m_manager;
};
