/*---------------------------------------------------------*\
| AmbiglowManager.cpp                                       |
|                                                           |
|   Discovers Evnia monitors, takes and releases control of |
|   their Ambiglow LEDs and streams colors to them from a   |
|   worker thread                                           |
|                                                           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <algorithm>
#include <chrono>
#include <numeric>
#include <set>
#include <libusb.h>
#include "AmbiglowManager.h"

#define SETTINGS_KEY                "EvniaAmbiglow"
#define LOG_TAG                     "[EvniaAmbiglow] "

#define SCAN_INTERVAL_MS            2000    /* look for new / removed monitors              */
#define CHECK_INTERVAL_MS           1000    /* verify the monitor has not taken control back */
#define IDENTIFY_DURATION_MS        3000
#define MAX_SOFT_FAILURES           3       /* timeouts / stalls in a row before reopening  */

#define DEFAULT_MAX_FPS             60
#define MIN_FPS                     1
#define MAX_FPS                     120
#define SETTING_MAX_FPS             "max_updates_per_second"

/*---------------------------------------------------------*\
| Log levels, matching OpenRGB's LogManager                 |
\*---------------------------------------------------------*/
enum
{
    PLUGIN_LL_WARNING   = 2,
    PLUGIN_LL_INFO      = 3,
};

#define PLUGIN_LOG(level, ...)      api->LogEntry(__FILE__, __LINE__, level, LOG_TAG __VA_ARGS__)

using json = nlohmann::json;

static uint64_t NowMs()
{
    return((uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

static std::string ZonesToString(const std::vector<unsigned int>& zones)
{
    std::string text;

    for(std::size_t idx = 0; idx < zones.size(); idx++)
    {
        text += (idx ? " + " : "") + std::to_string(zones[idx]);
    }

    return(text);
}

static std::string PidToString(uint16_t pid)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "0cf2:%04x", pid);
    return(std::string(buf));
}

AmbiglowManager::AmbiglowManager(OpenRGBPluginAPIInterface* api_ptr)
{
    api                 = api_ptr;
    ctx                 = nullptr;
    running             = false;
    wake_flag           = false;
    rescan_requested    = false;
    max_fps             = DEFAULT_MAX_FPS;
    message             = "Starting";

    LoadSettings();
}

AmbiglowManager::~AmbiglowManager()
{
    Stop();
}

void AmbiglowManager::Start()
{
    if(running)
    {
        return;
    }

    /*-----------------------------------------------------*\
    | Private libusb context; OpenRGB's own may be in use   |
    \*-----------------------------------------------------*/
    if(ctx == nullptr)
    {
        int ret = libusb_init(&ctx);

        if(ret != LIBUSB_SUCCESS)
        {
            ctx     = nullptr;
            message = std::string("libusb_init failed: ") + libusb_error_name(ret);
            PLUGIN_LOG(PLUGIN_LL_WARNING, "%s", message.c_str());
            return;
        }
    }

    message = "";
    running = true;
    worker  = std::thread(&AmbiglowManager::WorkerThread, this);
}

void AmbiglowManager::Stop()
{
    if(running)
    {
        running = false;
        Wake();
    }

    if(worker.joinable())
    {
        worker.join();
    }

    /*-----------------------------------------------------*\
    | Give every captured monitor back to its OSD, then     |
    | unregister the controllers and close the devices      |
    \*-----------------------------------------------------*/
    ReleaseAll();

    std::map<std::string, Entry> old;
    {
        std::lock_guard<std::mutex> lock(state_mutex);
        old.swap(entries);
    }
    old.clear();

    if(ctx != nullptr)
    {
        libusb_exit(ctx);
        ctx = nullptr;
    }
}

void AmbiglowManager::Wake()
{
    {
        std::lock_guard<std::mutex> lock(state_mutex);
        wake_flag = true;
    }
    wake_cv.notify_all();
}

/*---------------------------------------------------------*\
| Settings                                                  |
\*---------------------------------------------------------*/
void AmbiglowManager::LoadSettings()
{
    json settings = api->GetSettings(SETTINGS_KEY);

    if(settings.is_object() && settings.contains(SETTING_MAX_FPS) && settings[SETTING_MAX_FPS].is_number_unsigned())
    {
        max_fps = std::clamp<unsigned int>(settings[SETTING_MAX_FPS].get<unsigned int>(), MIN_FPS, MAX_FPS);
    }
}

AmbiglowConfig AmbiglowManager::GetSavedConfig(const std::string& key)
{
    AmbiglowConfig config;
    json           settings = api->GetSettings(SETTINGS_KEY);

    if(settings.is_object() && settings.contains("devices") && settings["devices"].is_object() && settings["devices"].contains(key))
    {
        const json& dev = settings["devices"][key];

        if(dev.is_object())
        {
            config.name        = dev.value("name",        std::string());
            config.enabled     = dev.value("enabled",     true);
            config.color_order = dev.value("color_order", std::string());

            if(!config.color_order.empty() && !IsValidColorOrder(config.color_order))
            {
                config.color_order.clear();
            }
        }
    }

    return(config);
}

void AmbiglowManager::SaveSettings()
{
    json settings = api->GetSettings(SETTINGS_KEY);

    if(!settings.is_object())
    {
        settings = json::object();
    }

    {
        std::lock_guard<std::mutex> lock(state_mutex);

        settings[SETTING_MAX_FPS] = max_fps;

        for(const auto& [key, entry] : entries)
        {
            json dev;
            dev["name"]        = entry.config.name;
            dev["enabled"]     = entry.config.enabled;
            dev["color_order"] = entry.config.color_order;
            settings["devices"][key] = dev;
        }
    }

    api->SetSettings(SETTINGS_KEY, settings);
    api->SaveSettings();
}

std::string AmbiglowManager::EffectiveColorOrder(const Entry& entry)
{
    if(!entry.config.color_order.empty())
    {
        return(entry.config.color_order);
    }

    return((entry.model != nullptr) ? entry.model->color_order : "RGB");
}

/*---------------------------------------------------------*\
| UI-facing API                                             |
\*---------------------------------------------------------*/
AmbiglowManagerStatus AmbiglowManager::GetStatus()
{
    std::lock_guard<std::mutex> lock(state_mutex);

    AmbiglowManagerStatus status;
    status.message       = message;
    status.max_fps       = max_fps;
    status.other_devices = other_devices;

    for(const auto& [key, entry] : entries)
    {
        AmbiglowDeviceStatus s;
        s.key                   = key;
        s.model                 = (entry.model != nullptr) ? entry.model->model : PidToString(entry.pid);
        s.display_name          = entry.config.name.empty() ? ("Philips " + s.model) : entry.config.name;
        s.pid                   = entry.pid;
        s.port                  = entry.port;
        s.zones                 = entry.zones;
        s.led_count             = std::accumulate(entry.zones.begin(), entry.zones.end(), 0u);
        s.zones_from_device     = entry.zones_from_device;
        s.verified              = (entry.model != nullptr) && entry.model->verified;
        s.config                = entry.config;
        s.color_order           = EffectiveColorOrder(entry);
        s.default_color_order   = (entry.model != nullptr) ? entry.model->color_order : "RGB";
        s.connected             = entry.connected;
        s.captured              = entry.captured;
        s.frames                = entry.frames;
        s.recaptures            = entry.recaptures;
        s.error                 = entry.error;
        status.devices.push_back(s);
    }

    return(status);
}

void AmbiglowManager::SetDeviceConfig(const std::string& key, const AmbiglowConfig& config)
{
    {
        std::lock_guard<std::mutex> lock(state_mutex);

        auto it = entries.find(key);
        if(it == entries.end())
        {
            return;
        }

        AmbiglowConfig valid = config;
        if(!valid.color_order.empty() && !IsValidColorOrder(valid.color_order))
        {
            valid.color_order.clear();
        }

        it->second.config         = valid;
        it->second.config_pending = true;
        it->second.force_frame    = true;
        wake_flag                 = true;
    }

    wake_cv.notify_all();
    SaveSettings();
}

void AmbiglowManager::Identify(const std::string& key)
{
    {
        std::lock_guard<std::mutex> lock(state_mutex);

        auto it = entries.find(key);
        if(it == entries.end() || !it->second.config.enabled)
        {
            return;
        }

        it->second.identify_until = NowMs() + IDENTIFY_DURATION_MS;
        it->second.identify_sent  = false;
        wake_flag                 = true;
    }

    wake_cv.notify_all();
}

void AmbiglowManager::Rescan()
{
    {
        std::lock_guard<std::mutex> lock(state_mutex);
        rescan_requested = true;
        wake_flag        = true;
    }

    wake_cv.notify_all();
}

void AmbiglowManager::SetMaxFps(unsigned int fps)
{
    {
        std::lock_guard<std::mutex> lock(state_mutex);
        max_fps = std::clamp<unsigned int>(fps, MIN_FPS, MAX_FPS);
    }

    SaveSettings();
}

/*---------------------------------------------------------*\
| Profiles                                                  |
\*---------------------------------------------------------*/
nlohmann::json AmbiglowManager::GetProfileData()
{
    nlohmann::json data;
    data["devices"] = nlohmann::json::object();

    std::lock_guard<std::mutex> lock(state_mutex);

    for(auto& [key, entry] : entries)
    {
        nlohmann::json state = entry.controller->GetProfileState();

        if(!state.is_null())
        {
            data["devices"][key] = state;
        }
    }

    return(data);
}

void AmbiglowManager::LoadProfileData(const nlohmann::json& data)
{
    if(!data.is_object() || !data.contains("devices") || !data["devices"].is_object())
    {
        return;
    }

    std::vector<std::pair<AmbiglowController*, nlohmann::json>> apply_now;

    {
        std::lock_guard<std::mutex> lock(state_mutex);

        pending_profile.clear();

        for(auto& [key, state] : data["devices"].items())
        {
            auto it = entries.find(key);

            if(it != entries.end() && it->second.registered)
            {
                apply_now.push_back({ it->second.controller.get(), state });
            }
            else
            {
                pending_profile[key] = state;
            }
        }
    }

    for(auto& [controller, state] : apply_now)
    {
        controller->ApplyProfileState(state);
    }

    PLUGIN_LOG(PLUGIN_LL_INFO, "Profile loaded: %u monitor(s) applied, %u pending discovery", (unsigned int)apply_now.size(), (unsigned int)pending_profile.size());
}

/*---------------------------------------------------------*\
| Worker: discovery                                         |
\*---------------------------------------------------------*/
void AmbiglowManager::Scan()
{
    libusb_device** list  = nullptr;
    ssize_t         count = libusb_get_device_list(ctx, &list);

    if(count < 0)
    {
        return;
    }

    std::set<std::string>       present;
    std::vector<std::string>    others;

    for(ssize_t dev_idx = 0; dev_idx < count; dev_idx++)
    {
        libusb_device_descriptor desc;

        if(libusb_get_device_descriptor(list[dev_idx], &desc) != LIBUSB_SUCCESS || desc.idVendor != EVNIA_VID)
        {
            continue;
        }

        std::string       port  = EvniaAmbiglowDevice::GetPortPath(list[dev_idx]);
        const EvniaModel* model = FindEvniaModel(desc.idProduct);

        present.insert(port);

        /*-------------------------------------------------*\
        | ENE's vendor ID is used by other products too;    |
        | only known Evnia product IDs are touched          |
        \*-------------------------------------------------*/
        if(model == nullptr)
        {
            others.push_back(PidToString(desc.idProduct) + " on USB " + port + " (not a known Evnia monitor)");
            continue;
        }

        bool already_open = false;
        {
            std::lock_guard<std::mutex> lock(state_mutex);

            for(auto& [key, entry] : entries)
            {
                if(entry.device != nullptr && entry.port == port)
                {
                    already_open = true;
                    break;
                }
            }
        }

        if(already_open)
        {
            continue;
        }

        std::unique_ptr<EvniaAmbiglowDevice> device = std::make_unique<EvniaAmbiglowDevice>();
        std::string                          error;

        if(!device->Open(list[dev_idx], error))
        {
            others.push_back(std::string(model->model) + " on USB " + port + ": " + error);

            if(open_errors[port] != error)
            {
                open_errors[port] = error;
                PLUGIN_LOG(PLUGIN_LL_WARNING, "%s (%s) on USB %s %s", model->model, PidToString(desc.idProduct).c_str(), port.c_str(), error.c_str());
            }
            continue;
        }

        open_errors.erase(port);

        std::string key = device->GetSerial().empty() ? ("usb:" + port) : device->GetSerial();

        std::vector<unsigned int> zones;
        bool                      zones_from_device = device->ReadZones(zones);

        if(zones_from_device)
        {
            /*---------------------------------------------*\
            | One control block per zone: a monitor with    |
            | three zones needs block C for its third zone  |
            \*---------------------------------------------*/
            device->SetZones(zones);
        }
        else
        {
            zones = { model->default_leds };
            PLUGIN_LOG(PLUGIN_LL_WARNING, "%s %s: zone table unreadable, assuming %u LEDs in one zone", model->model, key.c_str(), model->default_leds);
        }

        /*-------------------------------------------------*\
        | A monitor seen before (powered off, or replugged) |
        | gets its device back                              |
        \*-------------------------------------------------*/
        bool reconnected = false;
        {
            std::lock_guard<std::mutex> lock(state_mutex);

            auto it = entries.find(key);

            if(it != entries.end())
            {
                Entry& entry = it->second;

                if(entry.zones != zones)
                {
                    PLUGIN_LOG(PLUGIN_LL_WARNING, "%s %s now reports zones %s (was %s); restart OpenRGB to apply", model->model, key.c_str(), ZonesToString(zones).c_str(), ZonesToString(entry.zones).c_str());
                }

                entry.device        = std::move(device);
                entry.port          = port;
                entry.connected     = true;
                entry.captured      = false;
                entry.error.clear();
                entry.force_frame   = true;
                entry.soft_failures = 0;
                reconnected         = true;

                PLUGIN_LOG(PLUGIN_LL_INFO, "%s %s reconnected on USB %s", model->model, key.c_str(), port.c_str());
            }
        }

        if(reconnected)
        {
            continue;
        }

        PLUGIN_LOG(PLUGIN_LL_INFO, "Found %s (%s, product \"%s\", serial %s, USB %s): %u LEDs, zones %s%s",
                   model->model, PidToString(desc.idProduct).c_str(), device->GetProduct().c_str(), key.c_str(), port.c_str(),
                   std::accumulate(zones.begin(), zones.end(), 0u), ZonesToString(zones).c_str(),
                   model->verified ? "" : " (untested model, please report whether it works)");

        AmbiglowConfig config = GetSavedConfig(key);

        AmbiglowLayout layout;
        layout.model       = model->model;
        layout.description = std::string("Ambiglow (") + model->chip + ", " + PidToString(desc.idProduct) + ")";
        layout.serial      = device->GetSerial();
        layout.location    = "USB: " + port;
        layout.zones       = zones;
        layout.zone_names  = model->zone_names;

        std::unique_ptr<AmbiglowController> controller = std::make_unique<AmbiglowController>(api, layout, config, [this]() { Wake(); });

        /*-------------------------------------------------*\
        | Always registered: "enabled" only decides whether |
        | OpenRGB or the monitor drives the LEDs, so effects|
        | and profiles keep their device across toggles     |
        \*-------------------------------------------------*/
        controller->Register();

        AmbiglowController* registered = controller->IsRegistered() ? controller.get() : nullptr;
        nlohmann::json      profile_state;

        {
            std::lock_guard<std::mutex> lock(state_mutex);

            Entry& entry            = entries[key];
            entry.controller        = std::move(controller);
            entry.model             = model;
            entry.pid               = desc.idProduct;
            entry.zones             = zones;
            entry.zones_from_device = zones_from_device;
            entry.config            = config;
            entry.registered        = (registered != nullptr);
            entry.device            = std::move(device);
            entry.port              = port;
            entry.connected         = true;

            auto pending = pending_profile.find(key);
            if(registered != nullptr && pending != pending_profile.end())
            {
                profile_state = pending->second;
                pending_profile.erase(pending);
            }
        }

        /*-------------------------------------------------*\
        | A profile loaded before this monitor was found    |
        | (e.g. the service's startup profile) applies now  |
        \*-------------------------------------------------*/
        if(!profile_state.is_null() && registered->ApplyProfileState(profile_state))
        {
            PLUGIN_LOG(PLUGIN_LL_INFO, "Applied pending profile colors to %s", key.c_str());
        }
    }

    libusb_free_device_list(list, 1);

    /*-----------------------------------------------------*\
    | Monitors that disappeared (powered off, unplugged)    |
    \*-----------------------------------------------------*/
    std::lock_guard<std::mutex> lock(state_mutex);

    for(auto& [key, entry] : entries)
    {
        if(entry.device != nullptr && present.find(entry.port) == present.end())
        {
            entry.device.reset();
            entry.connected = false;
            entry.captured  = false;
            entry.error     = "Disconnected";

            PLUGIN_LOG(PLUGIN_LL_INFO, "%s disconnected", key.c_str());
        }
    }

    other_devices = others;
}

void AmbiglowManager::ApplyPendingConfigs()
{
    /*-----------------------------------------------------*\
    | Only the name affects the controller; enabling and    |
    | disabling is handled by Service()                     |
    \*-----------------------------------------------------*/
    std::vector<std::pair<AmbiglowController*, AmbiglowConfig>> pending;

    {
        std::lock_guard<std::mutex> lock(state_mutex);

        for(auto& [key, entry] : entries)
        {
            if(entry.config_pending)
            {
                entry.config_pending = false;
                pending.push_back({ entry.controller.get(), entry.config });
            }
        }
    }

    for(auto& [controller, config] : pending)
    {
        controller->ApplyConfig(config);
    }
}

/*---------------------------------------------------------*\
| Worker: LED control                                       |
\*---------------------------------------------------------*/
void AmbiglowManager::HandleFailure(Entry& entry, const std::string& key, const char* what)
{
    std::string reason = std::string(what) + " failed: " + entry.device->GetLastErrorString();

    if(entry.device->LastErrorIsDisconnect() || ++entry.soft_failures >= MAX_SOFT_FAILURES)
    {
        PLUGIN_LOG(PLUGIN_LL_WARNING, "%s: %s, reconnecting", key.c_str(), reason.c_str());

        entry.device.reset();
        entry.soft_failures = 0;

        std::lock_guard<std::mutex> lock(state_mutex);
        entry.connected = false;
        entry.captured  = false;
        entry.error     = reason;
        return;
    }

    std::lock_guard<std::mutex> lock(state_mutex);
    entry.error = reason;
}

bool AmbiglowManager::TakeControl(Entry& entry, const std::string& key)
{
    EvniaAmbiglowDevice::ControlSnapshot snapshot;

    if(!entry.device->ReadControl(snapshot))
    {
        HandleFailure(entry, key, "Reading the control state");
        return(false);
    }

    /*-----------------------------------------------------*\
    | Already under USB control (e.g. OpenRGB crashed while |
    | it had the LEDs): the monitor's own state is lost, so |
    | release to Static unless we still know it.            |
    \*-----------------------------------------------------*/
    if(entry.device->SnapshotIsCaptured(snapshot))
    {
        if(!entry.have_snapshot)
        {
            PLUGIN_LOG(PLUGIN_LL_INFO, "%s was already under USB control; it will be released to the Static mode", key.c_str());
            entry.snapshot      = entry.device->DefaultStaticSnapshot();
            entry.have_snapshot = true;
        }
    }
    else
    {
        entry.snapshot      = snapshot;
        entry.have_snapshot = true;
    }

    if(!entry.device->Capture())
    {
        HandleFailure(entry, key, "Taking control");
        return(false);
    }

    entry.last_check_ms = NowMs();
    entry.soft_failures = 0;

    std::lock_guard<std::mutex> lock(state_mutex);
    entry.captured    = true;
    entry.force_frame = true;
    entry.error.clear();
    return(true);
}

void AmbiglowManager::Service(uint64_t now)
{
    struct Job
    {
        std::string     key;
        Entry*          entry;
        bool            enabled;
        bool            captured;
        bool            identify;       /* show white now           */
        bool            force;
        std::string     color_order;
    };

    std::vector<Job> jobs;
    uint64_t         min_interval;

    /*-----------------------------------------------------*\
    | Entries are only added by this thread and never       |
    | removed while it runs, so the pointers stay valid     |
    \*-----------------------------------------------------*/
    {
        std::lock_guard<std::mutex> lock(state_mutex);

        min_interval = 1000 / max_fps;

        for(auto& [key, entry] : entries)
        {
            if(entry.device == nullptr)
            {
                continue;
            }

            Job job;
            job.key         = key;
            job.entry       = &entry;
            job.enabled     = entry.config.enabled && entry.registered;
            job.captured    = entry.captured;
            job.identify    = false;
            job.force       = entry.force_frame;
            job.color_order = EffectiveColorOrder(entry);

            if(entry.identify_until != 0)
            {
                if(now < entry.identify_until)
                {
                    job.identify        = !entry.identify_sent;
                    entry.identify_sent = true;
                    job.force           = false;

                    if(!job.identify)
                    {
                        continue;       /* keep showing white */
                    }
                }
                else
                {
                    entry.identify_until = 0;
                    entry.force_frame    = true;
                    job.force            = true;
                }
            }

            jobs.push_back(job);
        }
    }

    for(Job& job : jobs)
    {
        Entry& entry = *job.entry;

        /*-------------------------------------------------*\
        | Disabled: give the LEDs back to the monitor       |
        \*-------------------------------------------------*/
        if(!job.enabled)
        {
            /*---------------------------------------------*\
            | Keep consuming frames so that re-enabling     |
            | shows the running effect straight away        |
            \*---------------------------------------------*/
            std::vector<uint8_t> discard;
            if(entry.controller->TakeFrame(discard))
            {
                entry.has_frame = true;
            }

            if(job.captured)
            {
                if(!entry.device->Release(entry.snapshot))
                {
                    HandleFailure(entry, job.key, "Releasing control");
                    continue;
                }

                PLUGIN_LOG(PLUGIN_LL_INFO, "%s released to the monitor", job.key.c_str());

                std::lock_guard<std::mutex> lock(state_mutex);
                entry.captured = false;
            }
            continue;
        }

        /*-------------------------------------------------*\
        | New colors from OpenRGB?                          |
        \*-------------------------------------------------*/
        std::vector<uint8_t> rgb;
        bool                 changed = false;

        if(job.identify)
        {
            rgb.assign(entry.controller->GetLEDCount() * 3, 255);
        }
        else if(now - entry.last_frame_ms >= min_interval)
        {
            changed = entry.controller->TakeFrame(rgb);

            if(changed)
            {
                entry.has_frame = true;
            }
        }

        /*-------------------------------------------------*\
        | Take the LEDs only once there is something to     |
        | show, so the monitor keeps its own effect until   |
        | OpenRGB actually sets colors                      |
        \*-------------------------------------------------*/
        if(!entry.has_frame && !job.identify)
        {
            /*---------------------------------------------*\
            | e.g. Identify ended before OpenRGB set any    |
            | colors: hand the LEDs back                    |
            \*---------------------------------------------*/
            if(job.captured)
            {
                if(!entry.device->Release(entry.snapshot))
                {
                    HandleFailure(entry, job.key, "Releasing control");
                    continue;
                }

                std::lock_guard<std::mutex> lock(state_mutex);
                entry.captured = false;
            }
            continue;
        }

        if(!job.captured)
        {
            if(!TakeControl(entry, job.key))
            {
                continue;
            }
            job.force = true;
        }
        else if(now - entry.last_check_ms >= CHECK_INTERVAL_MS)
        {
            /*---------------------------------------------*\
            | The OSD or a power cycle can take the LEDs    |
            | back; take them again                         |
            \*---------------------------------------------*/
            bool still_captured;

            if(!entry.device->IsCaptured(still_captured))
            {
                HandleFailure(entry, job.key, "Checking the control state");
                continue;
            }

            entry.last_check_ms = now;

            if(!still_captured)
            {
                PLUGIN_LOG(PLUGIN_LL_INFO, "%s: the monitor took the LEDs back, taking control again", job.key.c_str());

                {
                    std::lock_guard<std::mutex> lock(state_mutex);
                    entry.recaptures++;
                    entry.captured = false;
                }

                if(!TakeControl(entry, job.key))
                {
                    continue;
                }
                job.force = true;
            }
        }

        if(!changed && !job.identify)
        {
            if(!job.force || now - entry.last_frame_ms < min_interval)
            {
                continue;
            }
            entry.controller->GetFrame(rgb);
        }

        ApplyColorOrder(rgb, job.color_order);

        if(!entry.device->WriteFrame(rgb))
        {
            HandleFailure(entry, job.key, "Writing colors");

            std::lock_guard<std::mutex> lock(state_mutex);
            entry.force_frame = true;
            continue;
        }

        entry.last_frame_ms = NowMs();
        entry.soft_failures = 0;

        std::lock_guard<std::mutex> lock(state_mutex);
        entry.frames++;
        entry.error.clear();

        if(!job.identify)
        {
            entry.force_frame = false;
        }
    }
}

void AmbiglowManager::ReleaseAll()
{
    for(auto& [key, entry] : entries)
    {
        if(entry.device != nullptr && entry.captured)
        {
            if(entry.device->Release(entry.snapshot))
            {
                PLUGIN_LOG(PLUGIN_LL_INFO, "%s released to the monitor", key.c_str());
            }
            else
            {
                PLUGIN_LOG(PLUGIN_LL_WARNING, "%s could not be released: %s", key.c_str(), entry.device->GetLastErrorString().c_str());
            }

            entry.captured = false;
        }
    }
}

void AmbiglowManager::WorkerThread()
{
    uint64_t next_scan = 0;

    while(running)
    {
        uint64_t now = NowMs();

        {
            std::lock_guard<std::mutex> lock(state_mutex);
            if(rescan_requested)
            {
                rescan_requested = false;
                next_scan        = 0;
                open_errors.clear();
            }
        }

        if(now >= next_scan)
        {
            Scan();
            next_scan = NowMs() + SCAN_INTERVAL_MS;
        }

        ApplyPendingConfigs();
        Service(NowMs());

        /*-------------------------------------------------*\
        | Sleep until the next frame slot or a wake         |
        \*-------------------------------------------------*/
        std::unique_lock<std::mutex> lock(state_mutex);
        uint64_t frame_ms = std::max<uint64_t>(1000 / max_fps, 1);
        wake_cv.wait_for(lock, std::chrono::milliseconds(frame_ms), [this]() { return(wake_flag || !running); });
        wake_flag = false;
    }
}
