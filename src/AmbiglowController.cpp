/*---------------------------------------------------------*\
| AmbiglowController.cpp                                    |
|                                                           |
|   One Evnia monitor's Ambiglow exposed to OpenRGB as a    |
|   virtual RGBController                                   |
|                                                           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <algorithm>
#include <numeric>
#include "AmbiglowController.h"

AmbiglowController::AmbiglowController(OpenRGBPluginAPIInterface* api_ptr, const AmbiglowLayout& layout_in, const AmbiglowConfig& cfg, std::function<void()> wake_fn)
{
    api         = api_ptr;
    controller  = nullptr;
    layout      = layout_in;
    config      = cfg;
    wake        = wake_fn;
    dirty       = false;

    frame.assign(GetLEDCount() * 3, 0);
}

AmbiglowController::~AmbiglowController()
{
    Unregister();
}

unsigned int AmbiglowController::GetLEDCount()
{
    return(std::accumulate(layout.zones.begin(), layout.zones.end(), 0u));
}

std::string AmbiglowController::GetDisplayName()
{
    return(config.name.empty() ? ("Philips " + layout.model) : config.name);
}

bool AmbiglowController::IsRegistered()
{
    return(controller != nullptr);
}

void AmbiglowController::BuildSetup(RGBController_Setup& setup, unsigned int brightness)
{
    setup.name          = GetDisplayName();
    setup.vendor        = "Philips";
    setup.description   = layout.description;
    setup.version       = "";
    setup.serial        = layout.serial;
    setup.location      = layout.location;
    setup.configuration = "";
    setup.active_mode   = 0;
    setup.flags         = CONTROLLER_FLAG_VIRTUAL;
    setup.type          = DEVICE_TYPE_MONITOR;

    /*-----------------------------------------------------*\
    | Single Direct mode. The monitor ignores its own       |
    | brightness byte while under USB control, so           |
    | brightness is applied host-side.                      |
    \*-----------------------------------------------------*/
    mode direct;
    direct.name           = "Direct";
    direct.value          = 0;
    direct.flags          = MODE_FLAG_HAS_PER_LED_COLOR | MODE_FLAG_HAS_BRIGHTNESS;
    direct.color_mode     = MODE_COLORS_PER_LED;
    direct.brightness_min = 0;
    direct.brightness_max = 100;
    direct.brightness     = brightness;
    setup.modes.push_back(direct);

    /*-----------------------------------------------------*\
    | One linear zone per hardware zone, in frame order     |
    \*-----------------------------------------------------*/
    bool named = (layout.zone_names.size() == layout.zones.size());

    for(std::size_t zone_idx = 0; zone_idx < layout.zones.size(); zone_idx++)
    {
        std::string zone_name = named ? layout.zone_names[zone_idx] : ("Zone " + std::to_string(zone_idx + 1));
        unsigned int count    = layout.zones[zone_idx];

        for(unsigned int pos = 0; pos < count; pos++)
        {
            led new_led;
            new_led.name  = zone_name + ", LED " + std::to_string(pos + 1);
            new_led.value = (unsigned int)setup.leds.size();
            setup.leds.push_back(new_led);
        }

        zone new_zone;
        new_zone.name       = zone_name;
        new_zone.type       = ZONE_TYPE_LINEAR;
        new_zone.leds_count = count;
        new_zone.leds_min   = count;
        new_zone.leds_max   = count;
        setup.zones.push_back(new_zone);
    }

    setup.object_ptr                                    = this;
    setup.DeviceConfigureZone                           = nullptr;
    setup.DeviceUpdateLEDs                              = &AmbiglowController::OnUpdateLEDs;
    setup.DeviceUpdateZoneLEDs                          = &AmbiglowController::OnUpdateZoneLEDs;
    setup.DeviceUpdateSingleLED                         = &AmbiglowController::OnUpdateSingleLED;
    setup.DeviceUpdateMode                              = &AmbiglowController::OnUpdateMode;
    setup.DeviceSaveMode                                = nullptr;
    setup.DeviceUpdateZoneMode                          = nullptr;
    setup.DeviceUpdateDeviceSpecificConfiguration       = nullptr;
    setup.DeviceUpdateDeviceSpecificZoneConfiguration   = nullptr;
}

void AmbiglowController::Register()
{
    std::lock_guard<std::mutex> lock(controller_mutex);

    if(controller != nullptr)
    {
        return;
    }

    RGBController_Setup setup;
    BuildSetup(setup, 100);

    controller = api->CreateVirtualRGBController(&setup);
    api->RegisterVirtualRGBController(controller);
}

void AmbiglowController::Unregister()
{
    RGBControllerInterface* old;

    /*-----------------------------------------------------*\
    | Release the lock before deleting: the controller's    |
    | destructor joins its call thread, which may be        |
    | waiting on this lock inside one of our callbacks.     |
    \*-----------------------------------------------------*/
    {
        std::lock_guard<std::mutex> lock(controller_mutex);

        old        = controller;
        controller = nullptr;
    }

    if(old == nullptr)
    {
        return;
    }

    api->UnregisterVirtualRGBController(old);
    api->DeleteVirtualRGBController(old);
}

void AmbiglowController::ApplyConfig(const AmbiglowConfig& new_config)
{
    std::lock_guard<std::mutex> lock(controller_mutex);

    bool renamed = (new_config.name != config.name);

    config = new_config;

    if(controller == nullptr || !renamed)
    {
        return;
    }

    unsigned int brightness = controller->GetModeBrightness(0);

    RGBController_Setup setup;
    BuildSetup(setup, brightness);
    api->UpdateVirtualRGBController(controller, &setup);
}

void AmbiglowController::CaptureColors()
{
    std::unique_lock<std::mutex> controller_lock(controller_mutex);

    if(controller == nullptr)
    {
        return;
    }

    unsigned int count = controller->GetLEDCount();

    if(count != GetLEDCount())
    {
        return;
    }

    unsigned int brightness = std::min(controller->GetModeBrightness(0), 100u);
    RGBColor*    colors     = controller->GetColorsPointer();

    std::vector<uint8_t> rgb(count * 3);

    for(unsigned int idx = 0; idx < count; idx++)
    {
        RGBColor color = colors[idx];
        rgb[idx * 3 + 0] = (uint8_t)(RGBGetRValue(color) * brightness / 100);
        rgb[idx * 3 + 1] = (uint8_t)(RGBGetGValue(color) * brightness / 100);
        rgb[idx * 3 + 2] = (uint8_t)(RGBGetBValue(color) * brightness / 100);
    }

    {
        std::lock_guard<std::mutex> lock(frame_mutex);

        if(rgb != frame)
        {
            frame = rgb;
            dirty = true;
        }
    }

    controller_lock.unlock();

    if(wake)
    {
        wake();
    }
}

bool AmbiglowController::TakeFrame(std::vector<uint8_t>& rgb)
{
    std::lock_guard<std::mutex> lock(frame_mutex);

    if(!dirty)
    {
        return(false);
    }

    rgb   = frame;
    dirty = false;
    return(true);
}

void AmbiglowController::GetFrame(std::vector<uint8_t>& rgb)
{
    std::lock_guard<std::mutex> lock(frame_mutex);
    rgb = frame;
}

nlohmann::json AmbiglowController::GetProfileState()
{
    std::lock_guard<std::mutex> lock(controller_mutex);

    if(controller == nullptr)
    {
        return(nlohmann::json());
    }

    unsigned int count  = controller->GetLEDCount();
    RGBColor*    colors = controller->GetColorsPointer();

    nlohmann::json state;
    state["brightness"] = controller->GetModeBrightness(0);
    state["colors"]     = std::vector<RGBColor>(colors, colors + count);

    return(state);
}

bool AmbiglowController::ApplyProfileState(const nlohmann::json& state)
{
    std::lock_guard<std::mutex> lock(controller_mutex);

    if(controller == nullptr || !state.is_object() || !state.contains("colors") || !state["colors"].is_array())
    {
        return(false);
    }

    const nlohmann::json& colors = state["colors"];

    if(colors.size() != controller->GetLEDCount())
    {
        return(false);
    }

    if(state.contains("brightness") && state["brightness"].is_number_unsigned())
    {
        controller->SetModeBrightness(0, std::min(state["brightness"].get<unsigned int>(), 100u));
    }

    for(unsigned int idx = 0; idx < colors.size(); idx++)
    {
        if(colors[idx].is_number_unsigned())
        {
            controller->SetColor(idx, colors[idx].get<RGBColor>());
        }
    }

    /*-----------------------------------------------------*\
    | Queues DeviceUpdateLEDs on the controller's call      |
    | thread, which captures the colors via OnUpdateLEDs    |
    \*-----------------------------------------------------*/
    controller->UpdateLEDs();

    return(true);
}

void AmbiglowController::OnUpdateLEDs(void* self)
{
    ((AmbiglowController*)self)->CaptureColors();
}

void AmbiglowController::OnUpdateZoneLEDs(void* self, int /*zone*/)
{
    ((AmbiglowController*)self)->CaptureColors();
}

void AmbiglowController::OnUpdateSingleLED(void* self, int /*led*/)
{
    ((AmbiglowController*)self)->CaptureColors();
}

void AmbiglowController::OnUpdateMode(void* self)
{
    ((AmbiglowController*)self)->CaptureColors();
}
