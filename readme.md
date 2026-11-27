# OpenRGB Philips Evnia Ambiglow plugin

An OpenRGB plugin that gives you per-LED control of the **Ambiglow** LEDs built into **Philips Evnia** gaming monitors. It talks to the monitor's LED controller over the monitor's USB upstream cable.

> **Built with AI-assisted coding.** This plugin was written with Claude (Anthropic's AI coding assistant). The protocol was worked out by testing it on real monitors, building on earlier community work (see [Credits](#credits)). It has been tested on a single PC with two monitors (see [Hardware](#hardware)). Treat it as experimental. Please report what works and what doesn't on your hardware.

## Features

- **Automatic discovery.** Every supported Evnia connected over USB appears in OpenRGB's **Devices** tab. The LED count and zone layout are read from the monitor itself.
- **Direct mode, per-LED colour,** with brightness 0–100. Each hardware zone (for example rear, middle strip, underside) is a separate linear zone.
- **Fast.** A frame takes about 3 ms over USB. The default limit is 60 updates per second (up to 120).
- **Hands the LEDs back cleanly.** The plugin only takes over a monitor's LEDs once OpenRGB sends it colours. When you disable a monitor, or quit OpenRGB, its own Ambiglow mode (Static, Follow Video, …) comes back.
- **Takes control again** if the monitor reclaims its LEDs, for example after it's power-cycled.
- **Profiles.** Monitor colours are saved into OpenRGB profiles and restored when a profile loads, keyed by the monitor's USB serial number.
- **An "Evnia Ambiglow" tab** where you can:
  - rename each monitor, or enable and disable it,
  - override the colour byte order,
  - flash a monitor white with **Identify**,
  - cap the number of updates per second.

## Hardware

### Tested

| Monitor | USB ID | LEDs (zones) | Colour order |
|---|---|---|---|
| Evnia 34M2C8600 | `0CF2:A201` (ENE 6K7732) | 46 (rear 14, middle strip 18, underside 14) | RGB |
| Evnia 32M2N6901A | `0CF2:B219` | 34 (rear 18, middle strip 16) | RBG |

The test system was Windows 11 with OpenRGB 1.1 (commit `8e16de2`) and Qt 6.8.3.

### Not tested

| Monitor | USB ID | Assumed | Source |
|---|---|---|---|
| Evnia 49M2C8900 | `0CF2:B201` (ENE KB7730) | 44 LEDs, RGB | [tomasf/evnia](https://github.com/tomasf/evnia) (macOS), same protocol |

Other Evnia models with Ambiglow and a USB upstream port (27M2N8500, 42M2N8900, …) probably use the same protocol under a different USB product ID. They aren't picked up until their ID is added. The tab lists them under "Other ENE USB devices". If you own one, please open an issue with that line and the output of `ambiglow_probe`.

Models without a USB upstream port (for example the 32M2C5501) can't be controlled.

## Requirements

- **The monitor's USB upstream cable (USB-B or USB-C) must be connected to the PC.** DisplayPort or HDMI alone carries no USB.
- **No driver install.** The monitor's LED controller asks Windows for the WinUSB driver itself.
- **OpenRGB 1.0 / 1.1 or newer with plugin API version 5**, Windows x64, built with Qt 6.8.
- **Only one program can use a monitor's LED controller at a time.** That includes a second OpenRGB window and the `ambiglow_probe` tool. Philips' Evnia Precision Center hasn't been tested alongside the plugin; quit it to be safe.

## Install

1. Download `OpenRGBEvniaAmbiglowPlugin-<version>-OpenRGB-1.1-win64.dll` from the [releases page](https://github.com/dejaeghered/openrgb-evnia-ambiglow-plugin/releases), or build it yourself (see below).
2. Copy it to `%APPDATA%\OpenRGB\plugins\`.
3. Fully quit OpenRGB (tray icon → Exit) and start it again. The plugin appears under **Settings → Plugins**, and an **Evnia Ambiglow** tab appears.

## Known limitations

- **The plugin only runs while the OpenRGB window is open.** OpenRGB plugins are loaded by the window, not by the OpenRGB Windows service.
- **While OpenRGB has a monitor's LEDs, the monitor's OSD Ambiglow setting has no effect.** If the monitor takes its LEDs back, the plugin takes them again within a second. To use the OSD's own modes again, untick **OpenRGB control** for that monitor.
- **On the 34M2C8600 the plugin drives the LEDs through the monitor's own Static mode**, so the OSD shows Ambiglow as *Static* while OpenRGB has them. Picking another mode in the OSD is undone within a second.
- **If OpenRGB crashes while it has the LEDs,** they keep the last frame. When the plugin next starts, the monitor is released to its **Static** mode, because its earlier mode is unknown (on the 34M2C8600 the last frame stays as the Static colour). Run `ambiglow_probe release`, or pick a mode and colour in the OSD, to recover by hand.
- **The monitor's own brightness setting is ignored under USB control.** Brightness is applied by scaling the colours.
- **The colour byte order differs per model** (the 32M2N6901A uses R,B,G). Unknown models default to R,G,B; change *Color order* in the tab if colours come out swapped.
- **The 34M2C8600's USB-control frame buffer shows each LED's blue one LED out of step** with its red and green: effects with single lit LEDs (such as Starry Night) show red and green spots, and the last underside LED looks red. That's why the plugin uses the Static colour buffer on that model instead. If another model shows that pattern, please report it.
- **Direct mode only.** Animated effects come from OpenRGB, so they only run while OpenRGB runs.
- **Windows only, as built and tested.** The protocol code is portable, but Linux builds are untested and would need a udev rule.

## Troubleshooting

- **"No Evnia monitor found"**: connect the monitor's USB upstream cable to the PC, then press **Rescan**.
- **"cannot be opened" / "cannot claim interface 0"**: another program has the monitor's LED controller open. That might be a second OpenRGB, `ambiglow_probe`, or possibly Evnia Precision Center. Close it, then press **Rescan**.
- **Red, green and blue are swapped**: set *Color order* for that monitor. Try the order that maps what you see back to what you set.
- **The LEDs stay on the last colours after quitting OpenRGB**: run `ambiglow_probe release`, or change the Ambiglow mode in the monitor's OSD.
- **Logs**: `%APPDATA%\OpenRGB\logs`. Lines from this plugin are tagged `[EvniaAmbiglow]`.

## Build

You need:
- Visual Studio 2022 Build Tools (MSVC, plus the CMake that comes with them),
- Qt 6.8.x for `msvc2022_64`, for example: `pip install aqtinstall && python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 -O C:\Qt`,
- an OpenRGB source checkout matching your OpenRGB build, in `third_party/OpenRGB` (or point `OPENRGB_SOURCE_DIR` at an existing one):

```sh
git clone https://gitlab.com/CalcProgrammer1/OpenRGB.git third_party/OpenRGB
git -C third_party/OpenRGB checkout 8e16de27858cf2be6af54a33ce003df74cb9fd3e   # "OpenRGB version 1.1"
```

Then configure and build:

```sh
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/msvc2022_64
cmake --build build --config Release
```

The build links libusb statically from OpenRGB's `dependencies/` folder.

`build/Release/ambiglow_probe.exe` is a standalone test tool. Quit OpenRGB before you run it.
- `ambiglow_probe` lists the monitors, their zones and control state.
- `ambiglow_probe color RRGGBB [seconds]` shows a colour, then gives the LEDs back.
- `ambiglow_probe release` gives the LEDs back to the monitor.

The Python scripts in `tools/` were used to work out the protocol; see [research.md](research.md). They need `pyusb` and take the path to a 64-bit `libusb-1.0.dll` (for example from OpenRGB's `dependencies/` folder), most also a product ID: `python -I tools/map_test.py C:\path\to\libusb-1.0.dll A201`. Most of them take over the LEDs for a few seconds and then hand them back.

## How it works

All access is USB vendor control transfers on endpoint 0 of interface 0:
- read: `bmRequestType 0xC0`, `bRequest 0x81`
- write: `bmRequestType 0x40`, `bRequest 0x80`

In both, `wValue` is 0 and `wIndex` is a register address.

| Address | Size | Meaning |
|---|---|---|
| `0xE020`, `0xE030`, … | 16 B each | One control block per zone (A, B, C, …). Byte 0 = USB control on, byte 1 = OSD effect (`0x01` Static, `0x0B` Follow Video), byte 15 = apply flag (the firmware clears it once applied). |
| `0xE0A0` | 2 + 2·n B | Zone table: zone count, then each zone's LED count (big-endian u16). |
| `0xE100` | 3 B per LED | Frame buffer under USB control, one colour triplet per LED in the model's byte order. |
| `0xC450` | 3 B per LED | The OSD's Static colour per LED (R,G,B). |

- **Take control:** save every zone's block, then write `01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01` to each.
- **Show colours:** write the frame to `0xE100`.
- **Give control back:** write the saved blocks back with byte 0 = `00` and the apply flag (byte 15) = `01`. Without the apply flag the monitor keeps showing the last frame.
- **34M2C8600:** instead of taking control, the plugin saves the blocks and the `0xC450` colours, sets every block to Static (`00 01 02 00 00 05 00 … 01`) and writes frames to `0xC450`. Giving control back restores the colours, then the blocks.
- **Timeouts:** there's no idle timeout, so the plugin needs no keep-alive. Once a second it checks every block, to notice when the monitor has taken its LEDs back.

## Credits

- [tomasf/evnia](https://github.com/tomasf/evnia): the capture/release registers and the `0xE100` frame buffer, found on the 49M2C8900.
- [HyperHDR issue #1598](https://github.com/awawa-dev/HyperHDR/issues/1598) and grigosback's `ambiglow-driver` branch: the USB IDs and the `0xC450` Static-colour buffer on the 34M2C8600.

This project isn't affiliated with Philips, TP Vision, ENE or the OpenRGB project. The code was written with Claude, Anthropic's AI coding assistant.

## License

GPL-2.0-or-later, the same as OpenRGB.
