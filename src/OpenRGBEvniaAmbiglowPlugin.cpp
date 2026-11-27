/*---------------------------------------------------------*\
| OpenRGBEvniaAmbiglowPlugin.cpp                            |
|                                                           |
|   OpenRGB plugin for the Ambiglow LEDs of Philips Evnia   |
|   monitors                                                |
|                                                           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "OpenRGBEvniaAmbiglowPlugin.h"
#include "AmbiglowManager.h"
#include "AmbiglowWidget.h"

OpenRGBEvniaAmbiglowPlugin::OpenRGBEvniaAmbiglowPlugin()
{
}

OpenRGBEvniaAmbiglowPlugin::~OpenRGBEvniaAmbiglowPlugin()
{
    Unload();
}

OpenRGBPluginInfo OpenRGBEvniaAmbiglowPlugin::GetPluginInfo()
{
    OpenRGBPluginInfo info;

    info.Name           = "Philips Evnia Ambiglow";
    info.Description    = "Direct per-LED control of the Ambiglow LEDs of Philips Evnia monitors over the monitor's USB upstream";
    info.Version        = PLUGIN_VERSION_STRING;
    info.Commit         = "";
    info.URL            = "https://github.com/dejaeghered/openrgb-evnia-ambiglow-plugin";
    info.Location       = OPENRGB_PLUGIN_LOCATION_TOP;
    info.Label          = "Evnia Ambiglow";
    info.ProtocolVersion= OPENRGB_PLUGIN_API_VERSION;

    return(info);
}

unsigned int OpenRGBEvniaAmbiglowPlugin::GetPluginAPIVersion()
{
    return(OPENRGB_PLUGIN_API_VERSION);
}

void OpenRGBEvniaAmbiglowPlugin::Load(OpenRGBPluginAPIInterface* plugin_api_ptr)
{
    api     = plugin_api_ptr;
    manager = new AmbiglowManager(api);
    manager->Start();
}

QWidget* OpenRGBEvniaAmbiglowPlugin::GetWidget()
{
    if(manager == nullptr)
    {
        return(nullptr);
    }

    return(new AmbiglowWidget(manager));
}

QMenu* OpenRGBEvniaAmbiglowPlugin::GetTrayMenu()
{
    return(nullptr);
}

void OpenRGBEvniaAmbiglowPlugin::Unload()
{
    if(manager != nullptr)
    {
        manager->Stop();
        delete manager;
        manager = nullptr;
    }
}

void OpenRGBEvniaAmbiglowPlugin::OnProfileAboutToLoad()
{
}

void OpenRGBEvniaAmbiglowPlugin::OnProfileLoad(nlohmann::json profile_data)
{
    if(manager != nullptr)
    {
        manager->LoadProfileData(profile_data);
    }
}

nlohmann::json OpenRGBEvniaAmbiglowPlugin::OnProfileSave()
{
    if(manager == nullptr)
    {
        return(nlohmann::json());
    }

    return(manager->GetProfileData());
}

unsigned char* OpenRGBEvniaAmbiglowPlugin::OnSDKCommand(unsigned int /*pkt_id*/, unsigned char* /*pkt_data*/, unsigned int* pkt_size)
{
    *pkt_size = 0;
    return(nullptr);
}

void OpenRGBEvniaAmbiglowPlugin::ProfileManagerUpdated(unsigned int /*update_reason*/)
{
}

void OpenRGBEvniaAmbiglowPlugin::ResourceManagerUpdated(unsigned int /*update_reason*/)
{
}

void OpenRGBEvniaAmbiglowPlugin::SettingsManagerUpdated(unsigned int /*update_reason*/)
{
}
