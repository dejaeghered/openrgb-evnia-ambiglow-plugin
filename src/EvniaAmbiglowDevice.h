/*---------------------------------------------------------*\
| EvniaAmbiglowDevice.h                                     |
|                                                           |
|   USB protocol for the Ambiglow LED controller (ENE MCU)  |
|   inside Philips Evnia monitors. Independent of OpenRGB.  |
|                                                           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct libusb_context;
struct libusb_device;
struct libusb_device_handle;

#define EVNIA_VID                   0x0CF2

/*---------------------------------------------------------*\
| Known monitors. The LED count and zone layout are read    |
| from the monitor itself; the table supplies what cannot   |
| be read: the model name, the colour byte order and the    |
| zone names.                                               |
\*---------------------------------------------------------*/
struct EvniaModel
{
    uint16_t                    pid;
    const char*                 model;          /* e.g. "Evnia 34M2C8600"                   */
    const char*                 chip;           /* LED controller, informational            */
    const char*                 color_order;    /* byte order of each LED, e.g. "RGB"       */
    unsigned int                default_leds;   /* used if the zone table cannot be read    */
    std::vector<std::string>    zone_names;     /* used if the zone count matches           */
    bool                        verified;       /* tested on real hardware                  */

    /*-----------------------------------------------------*\
    | true: show frames through the monitor's own Static    |
    | mode (colour buffer 0xC450) instead of taking USB     |
    | control and writing 0xE100. On the 34M2C8600 the      |
    | 0xE100 path shows each LED's blue on the previous LED |
    | and cannot drive the last LED's blue fully; the       |
    | Static buffer has neither problem.                    |
    \*-----------------------------------------------------*/
    bool                        static_buffer;
};

const EvniaModel*   FindEvniaModel(uint16_t pid);
bool                IsValidColorOrder(const std::string& order);

/*---------------------------------------------------------*\
| Reorders an R,G,B buffer in place into the given order    |
\*---------------------------------------------------------*/
void                ApplyColorOrder(std::vector<uint8_t>& rgb, const std::string& order);

class EvniaAmbiglowDevice
{
public:
    /*-----------------------------------------------------*\
    | Control blocks, 16 bytes each from 0xE020: one per    |
    | zone (A = 0xE020, B = 0xE030, C = 0xE040, ...), as    |
    | read before taking control. For Static-buffer models  |
    | followed by the Static colours (3 bytes per LED).     |
    \*-----------------------------------------------------*/
    typedef std::vector<uint8_t> ControlSnapshot;

    EvniaAmbiglowDevice();
    ~EvniaAmbiglowDevice();

    EvniaAmbiglowDevice(const EvniaAmbiglowDevice&)            = delete;
    EvniaAmbiglowDevice& operator=(const EvniaAmbiglowDevice&) = delete;

    static std::string          GetPortPath(libusb_device* dev);

    bool                        Open(libusb_device* dev, std::string& error);
    void                        Close();
    bool                        IsOpen() const;

    uint16_t                    GetPID() const          { return(pid); }
    const std::string&          GetSerial() const       { return(serial); }
    const std::string&          GetProduct() const      { return(product); }
    const std::string&          GetPortPathString() const { return(port_path); }

    /*-----------------------------------------------------*\
    | Zone table at 0xE0A0: zone count, then u16 lengths.   |
    | Returns false if it cannot be read or looks invalid.  |
    \*-----------------------------------------------------*/
    bool                        ReadZones(std::vector<unsigned int>& zones);

    /*-----------------------------------------------------*\
    | Zone layout as read with ReadZones: one control block |
    | per zone (at least two) is taken over and restored.   |
    | Until set, two blocks and the model's default LED     |
    | count are used.                                       |
    \*-----------------------------------------------------*/
    void                        SetZones(const std::vector<unsigned int>& zones);
    unsigned int                GetControlBlocks() const { return(control_blocks); }

    bool                        ReadControl(ControlSnapshot& snapshot);
    bool                        IsCaptured(bool& captured);
    bool                        SnapshotIsCaptured(const ControlSnapshot& snapshot) const;
    ControlSnapshot             DefaultStaticSnapshot() const;

    /*-----------------------------------------------------*\
    | Take the LEDs from the monitor, push a frame, give    |
    | them back (restoring the given snapshot). Static-     |
    | buffer models are "taken" by switching every zone to  |
    | Static; frames then go to the Static colour buffer.   |
    \*-----------------------------------------------------*/
    bool                        Capture();
    bool                        WriteFrame(const std::vector<uint8_t>& data);
    bool                        Release(const ControlSnapshot& snapshot);

    /*-----------------------------------------------------*\
    | Error reporting for the last failed transfer          |
    \*-----------------------------------------------------*/
    int                         GetLastError() const    { return(last_error); }
    std::string                 GetLastErrorString() const;
    bool                        LastErrorIsDisconnect() const;

private:
    libusb_device_handle*       handle;
    uint16_t                    pid;
    std::string                 serial;
    std::string                 product;
    std::string                 port_path;
    int                         last_error;
    unsigned int                control_blocks;
    unsigned int                led_count;
    bool                        static_buffer;

    bool                        Read(uint16_t address, uint8_t* data, uint16_t length);
    bool                        Write(uint16_t address, const uint8_t* data, uint16_t length);
};
