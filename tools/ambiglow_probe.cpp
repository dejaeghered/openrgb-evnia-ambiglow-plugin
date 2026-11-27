/*---------------------------------------------------------*\
| ambiglow_probe.cpp                                        |
|                                                           |
|   Standalone test tool for Evnia Ambiglow monitors.       |
|                                                           |
|   ambiglow_probe                   list monitors          |
|   ambiglow_probe color RRGGBB [s]  show a color for s     |
|                                    seconds (default 5),   |
|                                    then give the LEDs back|
|   ambiglow_probe release           give the LEDs back to  |
|                                    the monitor (recovery) |
|                                                           |
|   Quit OpenRGB first: only one program can open a monitor.|
|                                                           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <numeric>
#include <string>
#include <thread>
#include <vector>
#include <libusb.h>
#include "EvniaAmbiglowDevice.h"

struct Monitor
{
    std::unique_ptr<EvniaAmbiglowDevice>    device;
    const EvniaModel*                       model;
    std::vector<unsigned int>               zones;
};

static std::string Hex(const uint8_t* data, std::size_t length)
{
    std::string text;
    char        buf[4];

    for(std::size_t idx = 0; idx < length; idx++)
    {
        snprintf(buf, sizeof(buf), idx ? " %02x" : "%02x", data[idx]);
        text += buf;
    }

    return(text);
}

static std::vector<Monitor> OpenAll(libusb_context* ctx)
{
    std::vector<Monitor> monitors;
    libusb_device**      list  = nullptr;
    ssize_t              count = libusb_get_device_list(ctx, &list);

    for(ssize_t idx = 0; idx < count; idx++)
    {
        libusb_device_descriptor desc;

        if(libusb_get_device_descriptor(list[idx], &desc) != LIBUSB_SUCCESS || desc.idVendor != EVNIA_VID)
        {
            continue;
        }

        const EvniaModel* model = FindEvniaModel(desc.idProduct);
        std::string       port  = EvniaAmbiglowDevice::GetPortPath(list[idx]);

        if(model == nullptr)
        {
            printf("0cf2:%04x on USB %s: not a known Evnia monitor, skipped\n", desc.idProduct, port.c_str());
            continue;
        }

        Monitor     monitor;
        std::string error;

        monitor.device = std::make_unique<EvniaAmbiglowDevice>();
        monitor.model  = model;

        if(!monitor.device->Open(list[idx], error))
        {
            printf("%s (0cf2:%04x) on USB %s %s\n", model->model, desc.idProduct, port.c_str(), error.c_str());
            continue;
        }

        if(monitor.device->ReadZones(monitor.zones))
        {
            monitor.device->SetZones(monitor.zones);
        }
        else
        {
            monitor.zones = { model->default_leds };
        }

        monitors.push_back(std::move(monitor));
    }

    if(count >= 0)
    {
        libusb_free_device_list(list, 1);
    }

    return(monitors);
}

int main(int argc, char** argv)
{
    libusb_context* ctx = nullptr;

    if(libusb_init(&ctx) != LIBUSB_SUCCESS)
    {
        fprintf(stderr, "libusb_init failed\n");
        return(1);
    }

    std::string command = (argc > 1) ? argv[1] : "list";
    int         result  = 0;

    {
        std::vector<Monitor> monitors = OpenAll(ctx);

        if(monitors.empty())
        {
            printf("No Evnia monitor could be opened. Is the monitor's USB upstream cable connected, and is OpenRGB closed?\n");
            result = 1;
        }

        for(Monitor& m : monitors)
        {
            EvniaAmbiglowDevice::ControlSnapshot snapshot;
            m.device->ReadControl(snapshot);

            unsigned int leds = std::accumulate(m.zones.begin(), m.zones.end(), 0u);
            std::string  zones;
            for(unsigned int z : m.zones)
            {
                zones += (zones.empty() ? "" : " + ") + std::to_string(z);
            }

            printf("%s  0cf2:%04x  serial %s  product \"%s\"  USB %s\n", m.model->model, m.device->GetPID(),
                   m.device->GetSerial().c_str(), m.device->GetProduct().c_str(), m.device->GetPortPathString().c_str());
            printf("    %u LEDs (%s), color order %s, %s\n", leds, zones.c_str(), m.model->color_order,
                   m.device->SnapshotIsCaptured(snapshot) ? "under USB control" : "controlled by the monitor");
            for(std::size_t offset = 0; offset + 16 <= m.device->GetControlBlocks() * 16u && offset + 16 <= snapshot.size(); offset += 16)
            {
                printf("    control %c (0x%04X): %s\n", (char)('A' + offset / 16), (unsigned int)(0xE020 + offset), Hex(snapshot.data() + offset, 16).c_str());
            }
        }

        if(command == "color" && argc > 2 && !monitors.empty())
        {
            unsigned long value   = strtoul(argv[2], nullptr, 16);
            int           seconds = (argc > 3) ? atoi(argv[3]) : 5;

            std::vector<EvniaAmbiglowDevice::ControlSnapshot> snapshots(monitors.size());

            for(std::size_t idx = 0; idx < monitors.size(); idx++)
            {
                Monitor& m = monitors[idx];
                m.device->ReadControl(snapshots[idx]);

                if(m.device->SnapshotIsCaptured(snapshots[idx]))
                {
                    snapshots[idx] = m.device->DefaultStaticSnapshot();
                }

                unsigned int         leds = std::accumulate(m.zones.begin(), m.zones.end(), 0u);
                std::vector<uint8_t> rgb;

                for(unsigned int led = 0; led < leds; led++)
                {
                    rgb.push_back((uint8_t)(value >> 16));
                    rgb.push_back((uint8_t)(value >> 8));
                    rgb.push_back((uint8_t)value);
                }
                ApplyColorOrder(rgb, m.model->color_order);

                if(!m.device->Capture() || !m.device->WriteFrame(rgb))
                {
                    printf("%s: write failed: %s\n", m.model->model, m.device->GetLastErrorString().c_str());
                    result = 1;
                }
            }

            printf("Showing #%06lx for %d s...\n", value & 0xFFFFFF, seconds);
            std::this_thread::sleep_for(std::chrono::seconds(seconds));

            for(std::size_t idx = 0; idx < monitors.size(); idx++)
            {
                if(!monitors[idx].device->Release(snapshots[idx]))
                {
                    printf("%s: release failed: %s\n", monitors[idx].model->model, monitors[idx].device->GetLastErrorString().c_str());
                    result = 1;
                }
            }
            printf("Released.\n");
        }
        else if(command == "release")
        {
            for(Monitor& m : monitors)
            {
                EvniaAmbiglowDevice::ControlSnapshot snapshot;
                m.device->ReadControl(snapshot);

                if(m.device->SnapshotIsCaptured(snapshot))
                {
                    snapshot = m.device->DefaultStaticSnapshot();
                }

                bool ok = m.device->Release(snapshot);
                printf("%s: %s\n", m.model->model, ok ? "released to the monitor" : m.device->GetLastErrorString().c_str());
                result |= ok ? 0 : 1;
            }
        }
        else if(command != "list")
        {
            printf("usage: ambiglow_probe [list | color RRGGBB [seconds] | release]\n");
            result = 2;
        }
    }

    libusb_exit(ctx);
    return(result);
}
