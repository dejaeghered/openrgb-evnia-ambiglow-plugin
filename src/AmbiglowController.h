/*---------------------------------------------------------*\
| AmbiglowController.h                                      |
|                                                           |
|   One Evnia monitor's Ambiglow exposed to OpenRGB as a    |
|   virtual RGBController                                   |
|                                                           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include "OpenRGBPluginInterface.h"

struct AmbiglowConfig
{
    std::string     name;           /* empty = model name               */
    bool            enabled = true; /* false = the monitor's OSD drives */
    std::string     color_order;    /* empty = model default            */
};

/*---------------------------------------------------------*\
| What the controller needs to know about the hardware      |
\*---------------------------------------------------------*/
struct AmbiglowLayout
{
    std::string                 model;          /* "Evnia 34M2C8600"        */
    std::string                 description;
    std::string                 serial;
    std::string                 location;
    std::vector<unsigned int>   zones;          /* LEDs per zone            */
    std::vector<std::string>    zone_names;
};

class AmbiglowController
{
public:
    AmbiglowController(OpenRGBPluginAPIInterface* api, const AmbiglowLayout& layout, const AmbiglowConfig& config, std::function<void()> wake);
    ~AmbiglowController();

    /*-----------------------------------------------------*\
    | Must be called from a non-UI thread                   |
    \*-----------------------------------------------------*/
    void                    Register();
    void                    Unregister();
    void                    ApplyConfig(const AmbiglowConfig& config);

    bool                    IsRegistered();
    std::string             GetDisplayName();
    unsigned int            GetLEDCount();

    /*-----------------------------------------------------*\
    | Frames are R,G,B with brightness applied. TakeFrame   |
    | returns true and copies the frame if it changed since |
    | the last call.                                        |
    \*-----------------------------------------------------*/
    bool                    TakeFrame(std::vector<uint8_t>& rgb);
    void                    GetFrame(std::vector<uint8_t>& rgb);

    /*-----------------------------------------------------*\
    | Profile support: brightness and per-LED colors as     |
    | stored in the plugin section of an OpenRGB profile    |
    \*-----------------------------------------------------*/
    nlohmann::json          GetProfileState();
    bool                    ApplyProfileState(const nlohmann::json& state);

private:
    OpenRGBPluginAPIInterface*  api;
    RGBControllerInterface*     controller;
    AmbiglowLayout              layout;
    AmbiglowConfig              config;
    std::function<void()>       wake;

    std::mutex                  controller_mutex;   /* guards controller against callbacks */
    std::mutex                  frame_mutex;
    std::vector<uint8_t>        frame;
    bool                        dirty;

    void                        BuildSetup(RGBController_Setup& setup, unsigned int brightness);
    void                        CaptureColors();

    static void                 OnUpdateLEDs(void* self);
    static void                 OnUpdateZoneLEDs(void* self, int zone);
    static void                 OnUpdateSingleLED(void* self, int led);
    static void                 OnUpdateMode(void* self);
};
