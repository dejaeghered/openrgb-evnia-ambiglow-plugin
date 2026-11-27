/*---------------------------------------------------------*\
| AmbiglowManager.h                                         |
|                                                           |
|   Discovers Evnia monitors, takes and releases control of |
|   their Ambiglow LEDs and streams colors to them from a   |
|   worker thread                                           |
|                                                           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "OpenRGBPluginInterface.h"
#include "AmbiglowController.h"
#include "EvniaAmbiglowDevice.h"

struct AmbiglowDeviceStatus
{
    std::string                 key;            /* USB serial, or "usb:<port>"      */
    std::string                 model;
    std::string                 display_name;
    uint16_t                    pid;
    std::string                 port;
    std::vector<unsigned int>   zones;
    unsigned int                led_count;
    bool                        zones_from_device;
    bool                        verified;
    AmbiglowConfig              config;
    std::string                 color_order;    /* effective order                  */
    std::string                 default_color_order;
    bool                        connected;
    bool                        captured;       /* LEDs under OpenRGB control       */
    unsigned int                frames;
    unsigned int                recaptures;
    std::string                 error;
};

struct AmbiglowManagerStatus
{
    std::string                         message;
    unsigned int                        max_fps;
    std::vector<AmbiglowDeviceStatus>   devices;
    std::vector<std::string>            other_devices;
};

class AmbiglowManager
{
public:
    AmbiglowManager(OpenRGBPluginAPIInterface* api);
    ~AmbiglowManager();

    void                    Start();
    void                    Stop();

    AmbiglowManagerStatus   GetStatus();

    void                    SetDeviceConfig(const std::string& key, const AmbiglowConfig& config);
    void                    Identify(const std::string& key);
    void                    Rescan();
    void                    SetMaxFps(unsigned int fps);

    /*-----------------------------------------------------*\
    | Profile support, called from the plugin's             |
    | OnProfileSave / OnProfileLoad                         |
    \*-----------------------------------------------------*/
    nlohmann::json          GetProfileData();
    void                    LoadProfileData(const nlohmann::json& data);

private:
    struct Entry
    {
        /*-------------------------------------------------*\
        | Fixed when the entry is created                   |
        \*-------------------------------------------------*/
        std::unique_ptr<AmbiglowController>     controller;
        const EvniaModel*                       model               = nullptr;
        uint16_t                                pid                 = 0;
        std::vector<unsigned int>               zones;
        bool                                    zones_from_device   = false;

        /*-------------------------------------------------*\
        | Shared with the UI, guarded by state_mutex        |
        \*-------------------------------------------------*/
        AmbiglowConfig                          config;
        bool                                    config_pending      = false;
        bool                                    registered          = false;
        uint64_t                                identify_until      = 0;
        bool                                    identify_sent       = false;
        bool                                    force_frame         = false;
        std::string                             port;
        bool                                    connected           = false;
        bool                                    captured            = false;
        unsigned int                            frames              = 0;
        unsigned int                            recaptures          = 0;
        std::string                             error;

        /*-------------------------------------------------*\
        | Worker thread only                                |
        \*-------------------------------------------------*/
        std::unique_ptr<EvniaAmbiglowDevice>    device;
        EvniaAmbiglowDevice::ControlSnapshot    snapshot            = {};
        bool                                    have_snapshot       = false;
        bool                                    has_frame           = false;    /* OpenRGB sent colors since enable */
        uint64_t                                last_frame_ms       = 0;
        uint64_t                                last_check_ms       = 0;
        unsigned int                            soft_failures       = 0;
    };

    OpenRGBPluginAPIInterface*              api;
    libusb_context*                         ctx;

    std::thread                             worker;
    std::atomic<bool>                       running;
    std::mutex                              state_mutex;
    std::condition_variable                 wake_cv;
    bool                                    wake_flag;

    std::map<std::string, Entry>            entries;
    std::map<std::string, nlohmann::json>   pending_profile;    /* profile state for monitors not yet found */
    std::map<std::string, std::string>      open_errors;        /* port -> last open error, for logging     */
    std::vector<std::string>                other_devices;
    std::string                             message;
    bool                                    rescan_requested;
    unsigned int                            max_fps;

    void                    Wake();
    void                    WorkerThread();
    void                    Scan();
    void                    ApplyPendingConfigs();
    void                    Service(uint64_t now);
    bool                    TakeControl(Entry& entry, const std::string& key);
    void                    HandleFailure(Entry& entry, const std::string& key, const char* what);
    void                    ReleaseAll();

    void                    LoadSettings();
    void                    SaveSettings();
    AmbiglowConfig          GetSavedConfig(const std::string& key);
    std::string             EffectiveColorOrder(const Entry& entry);
};
