/*---------------------------------------------------------*\
| EvniaAmbiglowDevice.cpp                                   |
|                                                           |
|   USB protocol for the Ambiglow LED controller (ENE MCU)  |
|   inside Philips Evnia monitors.                          |
|                                                           |
|   All access is vendor control transfers on EP0:          |
|     read:  bmRequestType 0xC0, bRequest 0x81              |
|     write: bmRequestType 0x40, bRequest 0x80              |
|   with wValue = address >> 16 (always 0 here) and         |
|   wIndex = address & 0xFFFF.                              |
|                                                           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <algorithm>
#include <cstring>
#include <libusb.h>
#include "EvniaAmbiglowDevice.h"

#define REQ_TYPE_READ               0xC0
#define REQ_TYPE_WRITE              0x40
#define REQ_READ                    0x81
#define REQ_WRITE                   0x80
#define USB_TIMEOUT_MS              1000

#define ADDR_CONTROL_A              0xE020
#define ADDR_CONTROL_B              0xE030
#define ADDR_ZONE_TABLE             0xE0A0
#define ADDR_FRAME                  0xE100

#define CONTROL_BLOCK_SIZE          16
#define CONTROL_ENABLE_BYTE         0       /* 1 = LEDs under USB (app) control         */
#define CONTROL_APPLY_BYTE          15      /* set to 1 to apply; firmware clears it    */

#define MAX_ZONES                   8
#define MAX_LEDS                    300

/*---------------------------------------------------------*\
| Capture block (from tomasf/evnia, verified on 0CF2:A201   |
| and 0CF2:B219): app control on, mode Normal, speed 2,     |
| brightness 4 (ignored in practice), all zones, apply.     |
\*---------------------------------------------------------*/
static const uint8_t capture_block[CONTROL_BLOCK_SIZE] =
{
    0x01, 0x00, 0x02, 0x04, 0x00, 0x05, 0x00, 0x00,
    0x00, 0x02, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x01
};

/*---------------------------------------------------------*\
| Known models                                              |
\*---------------------------------------------------------*/
static const std::vector<EvniaModel> models =
{
    { 0xA201, "Evnia 34M2C8600",  "ENE 6K7732", "RGB", 46, { "Rear", "Middle strip", "Underside" }, true,  { 0, 0, 1 } },
    { 0xB219, "Evnia 32M2N6901A", "ENE",        "RBG", 34, { "Rear", "Middle strip" },              true,  { 0, 0, 0 } },
    { 0xB201, "Evnia 49M2C8900",  "ENE KB7730", "RGB", 44, { },                                     false, { 0, 0, 0 } },
};

const EvniaModel* FindEvniaModel(uint16_t pid)
{
    for(const EvniaModel& model : models)
    {
        if(model.pid == pid)
        {
            return(&model);
        }
    }

    return(nullptr);
}

bool IsValidColorOrder(const std::string& order)
{
    if(order.size() != 3)
    {
        return(false);
    }

    std::string sorted = order;
    std::sort(sorted.begin(), sorted.end());
    return(sorted == "BGR");
}

void ApplyColorOrder(std::vector<uint8_t>& rgb, const std::string& order)
{
    if(!IsValidColorOrder(order) || order == "RGB")
    {
        return;
    }

    unsigned int src[3];

    for(unsigned int idx = 0; idx < 3; idx++)
    {
        src[idx] = (order[idx] == 'R') ? 0 : ((order[idx] == 'G') ? 1 : 2);
    }

    for(std::size_t pos = 0; pos + 2 < rgb.size(); pos += 3)
    {
        uint8_t in[3] = { rgb[pos], rgb[pos + 1], rgb[pos + 2] };

        rgb[pos + 0] = in[src[0]];
        rgb[pos + 1] = in[src[1]];
        rgb[pos + 2] = in[src[2]];
    }
}

void ApplySlotShift(std::vector<uint8_t>& data, const unsigned int shift[3])
{
    unsigned int max_shift = (std::max)({ shift[0], shift[1], shift[2] });

    if(max_shift == 0)
    {
        return;
    }

    std::size_t          leds = data.size() / 3;
    std::vector<uint8_t> out((leds + max_shift) * 3, 0);

    for(std::size_t led = 0; led < leds; led++)
    {
        for(unsigned int pos = 0; pos < 3; pos++)
        {
            out[(led + shift[pos]) * 3 + pos] = data[led * 3 + pos];
        }
    }

    data.swap(out);
}

/*---------------------------------------------------------*\
| Device                                                    |
\*---------------------------------------------------------*/
EvniaAmbiglowDevice::EvniaAmbiglowDevice()
{
    handle      = nullptr;
    pid         = 0;
    last_error  = 0;
}

EvniaAmbiglowDevice::~EvniaAmbiglowDevice()
{
    Close();
}

std::string EvniaAmbiglowDevice::GetPortPath(libusb_device* dev)
{
    uint8_t ports[8];
    int     count = libusb_get_port_numbers(dev, ports, sizeof(ports));

    std::string path = std::to_string(libusb_get_bus_number(dev)) + "-";

    for(int idx = 0; idx < count; idx++)
    {
        if(idx > 0)
        {
            path += ".";
        }
        path += std::to_string(ports[idx]);
    }

    return(path);
}

static std::string ReadStringDescriptor(libusb_device_handle* handle, uint8_t index)
{
    if(index == 0)
    {
        return(std::string());
    }

    unsigned char buf[128];
    int           len = libusb_get_string_descriptor_ascii(handle, index, buf, sizeof(buf));

    if(len <= 0)
    {
        return(std::string());
    }

    std::string text((const char*)buf, (std::size_t)len);

    while(!text.empty() && (text.back() == ' ' || text.back() == '\0'))
    {
        text.pop_back();
    }

    return(text);
}

bool EvniaAmbiglowDevice::Open(libusb_device* dev, std::string& error)
{
    Close();

    libusb_device_descriptor desc;

    if(libusb_get_device_descriptor(dev, &desc) != LIBUSB_SUCCESS)
    {
        error = "cannot read the device descriptor";
        return(false);
    }

    pid       = desc.idProduct;
    port_path = GetPortPath(dev);

    int ret = libusb_open(dev, &handle);

    if(ret != LIBUSB_SUCCESS)
    {
        handle = nullptr;
        error  = std::string("cannot be opened: ") + libusb_error_name(ret);

        if(ret == LIBUSB_ERROR_ACCESS || ret == LIBUSB_ERROR_BUSY)
        {
            error += " (another program, such as a second OpenRGB, may be using it)";
        }
        else if(ret == LIBUSB_ERROR_NOT_SUPPORTED)
        {
            error += " (no WinUSB driver bound to interface 0)";
        }
        return(false);
    }

    libusb_set_auto_detach_kernel_driver(handle, 1);

    ret = libusb_claim_interface(handle, 0);

    if(ret != LIBUSB_SUCCESS)
    {
        error = std::string("cannot claim interface 0: ") + libusb_error_name(ret) + " (is another program using the monitor's LEDs?)";
        libusb_close(handle);
        handle = nullptr;
        return(false);
    }

    serial  = ReadStringDescriptor(handle, desc.iSerialNumber);
    product = ReadStringDescriptor(handle, desc.iProduct);

    /*-----------------------------------------------------*\
    | Sanity check: the control block must be readable      |
    \*-----------------------------------------------------*/
    ControlSnapshot snapshot;

    if(!ReadControl(snapshot))
    {
        error = "does not answer Ambiglow register reads: " + GetLastErrorString();
        Close();
        return(false);
    }

    return(true);
}

void EvniaAmbiglowDevice::Close()
{
    if(handle != nullptr)
    {
        libusb_release_interface(handle, 0);
        libusb_close(handle);
        handle = nullptr;
    }
}

bool EvniaAmbiglowDevice::IsOpen() const
{
    return(handle != nullptr);
}

bool EvniaAmbiglowDevice::Read(uint16_t address, uint8_t* data, uint16_t length)
{
    if(handle == nullptr)
    {
        last_error = LIBUSB_ERROR_NO_DEVICE;
        return(false);
    }

    int ret = libusb_control_transfer(handle, REQ_TYPE_READ, REQ_READ, 0, address, data, length, USB_TIMEOUT_MS);

    if(ret != (int)length)
    {
        last_error = (ret < 0) ? ret : LIBUSB_ERROR_IO;
        return(false);
    }

    return(true);
}

bool EvniaAmbiglowDevice::Write(uint16_t address, const uint8_t* data, uint16_t length)
{
    if(handle == nullptr)
    {
        last_error = LIBUSB_ERROR_NO_DEVICE;
        return(false);
    }

    int ret = libusb_control_transfer(handle, REQ_TYPE_WRITE, REQ_WRITE, 0, address, (unsigned char*)data, length, USB_TIMEOUT_MS);

    if(ret != (int)length)
    {
        last_error = (ret < 0) ? ret : LIBUSB_ERROR_IO;
        return(false);
    }

    return(true);
}

std::string EvniaAmbiglowDevice::GetLastErrorString() const
{
    return(libusb_error_name(last_error));
}

bool EvniaAmbiglowDevice::LastErrorIsDisconnect() const
{
    /*-----------------------------------------------------*\
    | A stall (PIPE) or timeout leaves the device usable;   |
    | anything else means it is gone or broken.             |
    \*-----------------------------------------------------*/
    return(last_error != LIBUSB_ERROR_PIPE && last_error != LIBUSB_ERROR_TIMEOUT);
}

bool EvniaAmbiglowDevice::ReadZones(std::vector<unsigned int>& zones)
{
    uint8_t table[2 + 2 * MAX_ZONES];

    zones.clear();

    if(!Read(ADDR_ZONE_TABLE, table, sizeof(table)))
    {
        return(false);
    }

    unsigned int count = ((unsigned int)table[0] << 8) | table[1];

    if(count == 0 || count > MAX_ZONES)
    {
        return(false);
    }

    unsigned int total = 0;

    for(unsigned int idx = 0; idx < count; idx++)
    {
        unsigned int length = ((unsigned int)table[2 + 2 * idx] << 8) | table[3 + 2 * idx];

        if(length == 0)
        {
            zones.clear();
            return(false);
        }

        zones.push_back(length);
        total += length;
    }

    if(total > MAX_LEDS)
    {
        zones.clear();
        return(false);
    }

    return(true);
}

bool EvniaAmbiglowDevice::ReadControl(ControlSnapshot& snapshot)
{
    return(Read(ADDR_CONTROL_A, snapshot.data(), (uint16_t)snapshot.size()));
}

bool EvniaAmbiglowDevice::IsCaptured(bool& captured)
{
    uint8_t block[CONTROL_BLOCK_SIZE];

    if(!Read(ADDR_CONTROL_A, block, sizeof(block)))
    {
        return(false);
    }

    captured = (block[CONTROL_ENABLE_BYTE] == 0x01);
    return(true);
}

bool EvniaAmbiglowDevice::SnapshotIsCaptured(const ControlSnapshot& snapshot)
{
    return(snapshot[CONTROL_ENABLE_BYTE] == 0x01 || snapshot[CONTROL_BLOCK_SIZE + CONTROL_ENABLE_BYTE] == 0x01);
}

EvniaAmbiglowDevice::ControlSnapshot EvniaAmbiglowDevice::DefaultStaticSnapshot()
{
    /*-----------------------------------------------------*\
    | Both blocks as the 34M2C8600 reports them in the      |
    | OSD's Static mode. Used to give the LEDs back when    |
    | the real state is unknown (e.g. after a crash).       |
    \*-----------------------------------------------------*/
    static const uint8_t block[CONTROL_BLOCK_SIZE] =
    {
        0x00, 0x01, 0x02, 0x00, 0x00, 0x05, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };

    ControlSnapshot snapshot;
    memcpy(snapshot.data(),                      block, CONTROL_BLOCK_SIZE);
    memcpy(snapshot.data() + CONTROL_BLOCK_SIZE, block, CONTROL_BLOCK_SIZE);
    return(snapshot);
}

bool EvniaAmbiglowDevice::Capture()
{
    return(Write(ADDR_CONTROL_A, capture_block, CONTROL_BLOCK_SIZE)
        && Write(ADDR_CONTROL_B, capture_block, CONTROL_BLOCK_SIZE));
}

bool EvniaAmbiglowDevice::WriteFrame(const std::vector<uint8_t>& data)
{
    if(data.empty() || data.size() > 3 * MAX_LEDS)
    {
        return(true);
    }

    return(Write(ADDR_FRAME, data.data(), (uint16_t)data.size()));
}

bool EvniaAmbiglowDevice::Release(const ControlSnapshot& snapshot)
{
    /*-----------------------------------------------------*\
    | Restoring the blocks only takes effect with the apply |
    | byte set; without it the LEDs keep the last frame.    |
    \*-----------------------------------------------------*/
    uint8_t block_a[CONTROL_BLOCK_SIZE];
    uint8_t block_b[CONTROL_BLOCK_SIZE];

    memcpy(block_a, snapshot.data(),                      CONTROL_BLOCK_SIZE);
    memcpy(block_b, snapshot.data() + CONTROL_BLOCK_SIZE, CONTROL_BLOCK_SIZE);

    block_a[CONTROL_ENABLE_BYTE] = 0x00;
    block_b[CONTROL_ENABLE_BYTE] = 0x00;
    block_a[CONTROL_APPLY_BYTE]  = 0x01;
    block_b[CONTROL_APPLY_BYTE]  = 0x01;

    return(Write(ADDR_CONTROL_A, block_a, CONTROL_BLOCK_SIZE)
        && Write(ADDR_CONTROL_B, block_b, CONTROL_BLOCK_SIZE));
}
