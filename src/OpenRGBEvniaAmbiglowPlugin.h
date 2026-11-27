/*---------------------------------------------------------*\
| OpenRGBEvniaAmbiglowPlugin.h                              |
|                                                           |
|   OpenRGB plugin for the Ambiglow LEDs of Philips Evnia   |
|   monitors, controlled over the monitor's USB upstream    |
|                                                           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <QObject>
#include <QString>
#include <QtPlugin>
#include "OpenRGBPluginInterface.h"

class AmbiglowManager;

class OpenRGBEvniaAmbiglowPlugin : public QObject, public OpenRGBPluginInterface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID OpenRGBPluginInterface_IID FILE "OpenRGBEvniaAmbiglowPlugin.json")
    Q_INTERFACES(OpenRGBPluginInterface)

public:
    OpenRGBEvniaAmbiglowPlugin();
    ~OpenRGBEvniaAmbiglowPlugin() override;

    OpenRGBPluginInfo   GetPluginInfo() override;
    unsigned int        GetPluginAPIVersion() override;

    void                Load(OpenRGBPluginAPIInterface* plugin_api_ptr) override;
    QWidget*            GetWidget() override;
    QMenu*              GetTrayMenu() override;
    void                Unload() override;
    void                OnProfileAboutToLoad() override;
    void                OnProfileLoad(nlohmann::json profile_data) override;
    nlohmann::json      OnProfileSave() override;
    unsigned char*      OnSDKCommand(unsigned int pkt_id, unsigned char* pkt_data, unsigned int* pkt_size) override;

    void                ProfileManagerUpdated(unsigned int update_reason) override;
    void                ResourceManagerUpdated(unsigned int update_reason) override;
    void                SettingsManagerUpdated(unsigned int update_reason) override;

private:
    OpenRGBPluginAPIInterface*  api     = nullptr;
    AmbiglowManager*            manager = nullptr;
};
