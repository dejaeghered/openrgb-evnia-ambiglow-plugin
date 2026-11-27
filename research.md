# Philips Evnia Ambiglow – OpenRGB control research (2026-11-26)

Goal: an OpenRGB plugin, like [openrgb-wireless-strimer-plugin](https://github.com/dejaeghered/openrgb-wireless-strimer-plugin), that gives per-LED "Direct" control of the built-in Ambiglow LEDs on Philips Evnia monitors.

## Verdict
**Feasible, and confirmed on real hardware (34M2C8600, Windows 11, 2026-11-26).** Per-LED control works through USB vendor control transfers using the stock WinUSB driver. There's no handshake, compression or checksum.

## Summary: protocol for the plugin (verified)
All transfers are on EP0 of interface 0. `wValue = 0`, `wIndex = address`.
- **Read:** `0xC0 / 0x81 / 0 / addr`. **Write:** `0x40 / 0x80 / 0 / addr`.
- **Detect:** `0xE0A0` = zone count, then the zone lengths as u16 (here `00 03 | 00 0E 00 12 00 0E` → 14/18/14 = 46 LEDs).
- **Control blocks: one 16-byte block per zone** from `0xE020` (A = `0xE020`, B = `0xE030`, C = `0xE040`, …). A monitor with three zones (34M2C8600) needs block C too, or its third zone (the underside) stays on the OSD effect.
- **Capture (any OSD mode):** read and keep a snapshot of every zone's block. Then write `01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01` to each block. The firmware clears byte 15 once it applies the block.
- **Frame:** write 3·N bytes of R,G,B to `0xE100`.
- **Release:** write each block's snapshot back, **with byte 15 set to `01` (the apply flag)**. The firmware clears it within 0.5 s and the OSD's mode takes effect again.
  - Verified: restoring Static that way brought the purple back.
  - **Writing the snapshot with byte 15 = `00` does not apply.** The registers showed Static, but the LEDs stayed on the last captured frame (solid green).
  - Earlier, a release to Follow Video *seemed* to work without the flag. It's unclear whether that applied or something else happened, so always set the flag.
- **Static-buffer path (no capture):** with every block in Static (`00 01 02 00 00 05 00 … 01`), frames written to `0xC450` show directly. That's the Static colour buffer, which is what the HyperHDR fork uses. **The plugin uses this path for the 34M2C8600**, because its `0xE100` path misplaces blue (see below). Release restores the saved `0xC450` colours, then the blocks.
- **Physical order (34M2C8600; "right" as reported by the user looking at the rear):**
  - Zone 0, idx 0–13: rear perimeter LEDs, starting bottom-right and going up and around.
  - Zone 1, idx 14–31: the middle (vertical) strip, running downward.
  - Zone 2, idx 32–45: the underside LEDs, running left → right, ending at idx 45.

  Zone boundaries match the device's zone table. Left/right is from the user's description, so check whether it's front- or rear-view before giving the zones fixed names.
- **Colour order is per model:** 34M2C8600 (`A201`) R,G,B. **32M2N6901A (`B219`) R,B,G.** 49M2C8900 (`B201`) R,G,B according to tomasf.
- **32M2N6901A layout:** zone 0 (idx 0–17) is the rear perimeter, starting bottom-right and going up and around. Zone 1 (idx 18–33) is the middle strip. 34 LEDs, no underside zone.
- Control byte 1 = OSD effect: `0x01` Static, `0x0B` Follow Video. Others are unknown.
- **Brightness: capture-block byte 3 has no visible effect in capture mode** on either monitor ([tools/brightness_toggle_test.py](tools/brightness_toggle_test.py)). It toggled 4↔0 with no change; a sweep over 0–4 and 8 showed nothing either. The firmware does store and apply the value (the apply flag clears). Changing the RGB values (255↔64) dims the LEDs clearly. **The plugin dims by scaling the RGB values itself.** Low values still need a visual check: is the scale linear, does it cut off below a threshold, and is gamma correction needed?

The rest of this file is the research trail, kept for reference. Where the early sections disagree with the summary above, the summary is right.

### Original verdict (before hardware testing)
One community driver (a HyperHDR fork, not merged) claimed it works.

Existing support elsewhere:
- **OpenRGB:** none. No issue or MR found for Evnia/Ambiglow.
- **SignalRGB:** none. Its forum says Ambiglow LEDs are not detected or supported.
- **HyperHDR:** issue #1598 plus the fork branch `grigosback/HyperHDR@ambiglow-driver` (commit `0a2cea86`). The issue is open, with no maintainer response. The author tested only a **34M2C8600**, at ~45 fps on Arch Linux and Windows 11. The issue claims the fork's CI is green on all 17 targets, but the CI page shows 16 error annotations. The cause is unknown, because the logs need a GitHub login.
- **Philips official:** Evnia Precision Center (Ambiglow profiles, AmbiScape/Matter sync from v1.9). Evnia monitors also support **Windows Dynamic Lighting** over the USB upstream cable. No public developer API.

## Hardware facts (from the HyperHDR fork)
| Item | Value |
|---|---|
| Controller | ENE **6K7732** MCU on the monitor's internal USB hub |
| USB ID | **VID `0x0CF2`, PID `0xA201`** |
| Interface | 0, vendor-specific, **no endpoints** (control transfers only) |
| Windows driver | Device reports a WCID "WINUSB" compatible ID, so winusb.sys binds automatically and Zadig isn't needed (claimed, not verified) |
| LED count | 34M2C8600 = **46**. Other models (27M2N8500, 42M2N8900, …) are unknown |
| Requirement | **USB upstream cable connected to the PC.** DisplayPort/HDMI alone isn't enough. Models without USB (e.g. 32M2C5501) can't be controlled |

## Protocol
```c
libusb_control_transfer(handle,
    0x40,          // bmRequestType: host->device | vendor | device
    0x80,          // bRequest: write
    0x0000,        // wValue  = (address >> 16) & 0xFFFF
    0xC450,        // wIndex  = address & 0xFFFF   (address 0x0000C450)
    data, 3 * n,   // R,G,B,R,G,B,... no header, checksum or padding
    1000);         // timeout ms
```
- **Open sequence:** `libusb_init` → `libusb_open_device_with_vid_pid(0x0CF2, 0xA201)` → `libusb_set_auto_detach_kernel_driver(h, 1)` (Linux only) → `libusb_claim_interface(h, 0)`. There's no init or mode command. The fork sends nothing besides the frame writes.
- **One transfer per frame.** For 46 LEDs that's 138 bytes.
- ~~The OSD Ambiglow mode must be set to "Static" by hand.~~ That's only true for the fork's 0xC450 path. The E020/E030 capture plus 0xE100 path works in any mode (see the summary).
- **Byte order:** R,G,B, verified on hardware.
- **HDR quirk:** in HDR mode the firmware's own Ambiglow falls back to white. Host-driven colours reportedly still work.
- `wIndex` looks like an MCU memory/register address (the 32-bit address is split across wValue/wIndex). Other addresses probably control mode and brightness, but none are documented.

## Verified on real hardware (2026-11-26, this PC)
Setup: two Evnias (34M2C8600 + 32M2N6901A), both on DisplayPort. Only **one** `0CF2:A201` exists: it sits behind a VIA `2109:2817`/`2211` hub (the monitor's built-in USB hub), so only one monitor has its USB upstream cable to this PC. DP carries no USB. Which physical monitor it is still needs confirming.
- **Enumeration:** `USB\VID_0CF2&PID_A201`, composite (usbccgp), bcdDevice 1.00, 16 mA. Strings: manufacturer `ENE`, product `6K7732`, serial `62431680xx (redacted)` (the serial lets a plugin tell several monitors apart).
- **MI_00:** vendor class ff/ff/ff with 0 endpoints. **WinUSB binds automatically** (compat ID `USB\MS_COMP_WINUSB`, MS OS string `MSFT100`, vendor code `0x87`). Confirmed: no Zadig is needed.
- **MI_01: HID, not LampArray.** Report descriptor (32 B): `06 72 ff 09 a1 a1 01 | 09 01 15 00 25 ff 75 08 95 40 81 00 | 09 02 ... 95 40 91 00 c0`. That's usage page **0xFF72**, usage 0xA1, a 64-byte input and a 64-byte output report, no report IDs, and interrupt IN EP 0x82 (32 B, 4 ms). It's probably a vendor command channel (Precision Center / mode / DDC?). Not explored yet.
- **No LampArray from the monitor.** The only usage page 0x59 device on this PC is `048D:5711` (Gigabyte/ITE motherboard RGB). So Windows Dynamic Lighting is not offered by this monitor over USB, at least not with this firmware.
- **Vendor READ works:** `ctrl_transfer(0xC0, 0x81, wValue=addr>>16, wIndex=addr&0xFFFF, n)`. Request 0x80 as IN gives a STALL. Reading `0xC450` returns the **live LED buffer**: currently 14× `7F 00 FF`, 18× `FF 00 00`, 14× `7F 00 FF` (46 LEDs, which matches the fork), then zeros.
- **Vendor WRITE works:** writing 44× green to `0xC450` reads back as written (the last 2 LEDs keep their old value, so a short write updates only a prefix and the length need not be exactly 46). After 3 s the buffer still holds the data. Restoring the original bytes worked. *Not yet confirmed whether the physical LEDs changed (depends on the OSD mode).*
- **Memory around the buffer** (`0xC3FC–0xC44F`) contains little-endian `0x2000xxxx` words (Cortex-M SRAM pointers) and repeated small values `0e 0b 00 00 0a 00 0a 00`, `2a` (=42), `60` (=96). It looks like firmware structs, perhaps per-zone/effect descriptors. 0xC300–0xC3FB and 0xC4DA–0xC6FF are all zero. **Don't write anywhere except 0xC450 without a capture to justify it.**
- Implication for the plugin: read-back gives **auto-detection of the current colours** (initial state for OpenRGB) and a cheap liveness/health check.

### The 0xE0xx "app-layer" register family exists on the 6K7732 too (read-only so far)
Dump of `0xE000–0xE0FF` (backup in [captures/backup_E000_E0FF.bin](captures/backup_E000_E0FF.bin); LED buffer backup in [captures/orig_c450.bin](captures/orig_c450.bin)):
```
E020: 00 0b 00 00 00 05 00 00 00 00 00 00 00 00 00 00   control block A
E030: 00 00 00 00 00 05 00 00 00 00 00 00 00 00 00 00   control block B
E040: 00 0b 00 00 00 05 00 00 00 00 00 00 00 00 00 00   control block C?
E0A0: 00 03 00 0e 00 12 00 0e 00 00 00 00 00 00 00 00   zone table: 3 zones = 14 / 18 / 14 LEDs (=46)
E0B0: 00 0e 00 12 00 0e 00 ...                           zone table (copy / alt form)
E0C0: ff 01 ff 00 00 00 00 00 b0 b0 b0 00 00 00 00 00   colour/brightness params? (unknown)
E0D0: ff ff ff ff ff ff 00 ...
E0E0: 7f 7f 7f 00 00 00 00 00 19 f0 1a 1a 1a 50 00 00
E0F0: ff 00 ...
E100+: all zero (the KB7730 frame buffer is here; on the 6K7732 the frame buffer is 0xC450)
```
- **The LED count and zone layout are readable from the device** at `0xE0A0`: a zone count, then the zone lengths (14/18/14 matches the colour pattern at 0xC450). A plugin can create its zones automatically instead of using a hard-coded model table. Whether it's big-endian u16 or (pad, u8) pairs can't be told from this one dump.
- Control-block byte 5 = `05` matches tomasf's KB7730 "device selection = AllZone". Byte 0 = `00` there means "not under app control". Byte 1 = `0x0B` might be the current OSD effect (to test: change the OSD mode and re-read).

### Live LED tests on the 34M2C8600 (user watching)
> **Correction after test 4:** tests 1 and 3 were misread. The OSD was really in **Follow Video** (the "white" was screen content), not Static. The OSD **does** mirror into the register space: control byte 1 = **0x0B Follow Video**, **0x01 Static**. And `0xC450` is the **Static colour buffer** (it became 46× purple after the user picked Static).
>
> 4. **OSD really in Static (E020 = `00 01 02 00 00 05 …`, the same as tomasf's baseline): 0xC450 writes show immediately** (red and green seen, restore went back to purple). So **both paths work**:
>    - **Path A (HyperHDR fork):** the user sets the OSD to Static, then frames go to 0xC450. No control-register writes.
>    - **Path B (tomasf):** capture at E020/E030, then frames go to 0xE100. Works in any OSD mode. **Release = write back the E020–E05F snapshot read just before capture.** That's what test 3 did, correctly restoring Follow Video. The "flashing" was Follow Video, not a fault.
>    - The plugin should use Path B (no OSD dependency), with Path A as a fallback.
>
1. **0xC450 writes alone (OSD = Follow Video, *not* Static as first thought): no visible change** at all (R/G/B 5 s each plus a single-LED chase). The HyperHDR fork's method does **not** work on this unit/firmware. The OSD also doesn't show up in the register space: switching the OSD to Static changed no byte in C440–C4FF or E000–E0FF.
2. **Capture test:** wrote tomasf's block `01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01` to `0xE020` and `0xE030`, then:
   - red via `0xC450`: **not seen**
   - green via `0xE100` (46 × RGB): **worked**
   - blue via both: **worked**
   - The firmware **cleared byte 15 (`01`→`00`) in both blocks** after the write. That looks like an "apply" latch the firmware consumes.
   - So **the working path on the 6K7732 is the same as the KB7730: capture at E020/E030, frame at E100.** 0xC450 looks like a stale or secondary buffer (maybe the firmware's own static pattern).
3. **Release by writing back the pre-test bytes of E020–E05F (byte 0 = 00, byte 1 = 0x0B) made the LEDs flash** instead of returning to the OSD's white. Byte 1 is probably the effect index, and 0x0B is some flashing effect. Our "backup" wasn't the OSD's real state, because the OSD doesn't mirror into these registers. Recovery to try: toggle the Ambiglow mode in the OSD, or power-cycle.
   - **TODO:** find a release sequence that really hands control back to the OSD. Candidates: tomasf's baseline (byte 1 = 01, everything else similar), or byte 0 = 00 with byte 15 = 01 as the apply latch. Or don't release at all and tell the user to toggle the OSD mode.
   - Byte order RGB looks right (green showed as green, blue as blue). Single-LED mapping via E100 is still to do.

### Related prior art: tomasf/evnia (verified by reading the source)
https://github.com/tomasf/evnia is a macOS Swift library for the **49M2C8900**. It uses an **ENE KB7730**, `0CF2:B201`, 44 LEDs.
- Same transport: write `0x40/0x80`, read `0xC0/0x81`, wValue 0, wIndex = address. So this is an ENE protocol family, and a plugin should match VID 0x0CF2 with a per-PID profile.
- **Capture (software takes ownership, no OSD Static mode needed):** write `01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01` to both `0xE020` and `0xE030`. Byte 0 = app control on, 1 = mode Normal, 2 = speed, 3 = brightness 4, 5 = AllZone.
- Frame buffer `0xE100`, 44 × RGB, R,G,B order.
- **Release to OSD:** one write of a 64-byte baseline to `0xE020–0xE05F` (see the repo). A one-byte toggle is not enough.
- It says HID is "not the real lighting path". That fits with the 0xFF72 HID here.
- **Hypothesis to test:** the same capture block at E020/E030 on the 6K7732 removes the "set OSD to Static" requirement. Release is then done by writing back our own backup of E020–E05F instead of tomasf's baseline.

## 34M2C8600: blue is one LED out of step (2026-11-27)
- **Symptom:** in OpenRGB, Starry Night (purple `80 00 FF` and teal `2E 7D 7D` stars on black) showed **red and green** stars on the 34M2C8600 only. Solid colours, dim colours, pulsing colours and wide moving bands all looked right. It's the same without OpenRGB ([tools/stars_test.py](tools/stars_test.py)), so it's firmware/hardware, not the plugin. Toggling control off/on was a red herring.
- **Single-LED tests on the rear zone** ([tools/shift_test.py](tools/shift_test.py), [tools/shift_test2.py](tools/shift_test2.py)):
  - one slot `80 00 FF` lights **two** LEDs, blue and red;
  - one slot `00 FF FF` (cyan) lights two LEDs, green and blue;
  - one slot `FF FF 00` (yellow) lights **one** LED;
  - red in slot i−1 plus blue in slot i lights **one** LED.
- **Model:** red and green of slot *s* light LED *s*+1, blue of slot *s* lights LED *s*. So **write each LED's blue byte one slot later** (frame becomes 3·(N+1) bytes). With that, the star effect shows correct purple/teal ([tools/stars_test.py](tools/stars_test.py) `fix`).
- Uniform colours can't show this (every slot is equal), which is why every earlier test passed.
- Plugin: `EvniaModel::slot_shift` = `{0,0,1}` for A201 only. The 32M2N6901A shows effects correctly (user observation) and keeps `{0,0,0}`. The 49M2C8900 is unknown.
- Not verified per zone: tested on the rear; the corrected star effect looked right on the whole monitor.

## 34M2C8600: underside and last LED; switch to the Static buffer (2026-11-27)
- **Underside not reacting:** only blocks A and B were captured, so zone 3 (the underside) stayed on Follow Video, and Identify didn't light it. **Each zone has its own control block**; capturing block C (`0xE040`) too made the underside follow. (The earlier note that block C "made no visible difference" came from a test where the underside wasn't being watched.)
- **Last underside LED red:** with the blue shift, LED 45's blue lives in slot 46, past the 46 LEDs. Single-byte tests ([tools/lastled_test.py](tools/lastled_test.py)) showed slot 45 R/G and slot 46 B do drive that LED, and the bytes read back intact at 60 fps ([tools/lastled_test2.py](tools/lastled_test2.py)), yet its blue stays visibly dimmer than the others, so purple looks red. The same LED is fine in the OSD's own Static mode.
- **Static-buffer path** ([tools/static_path_test.py](tools/static_path_test.py)): all blocks set to Static, frames written to `0xC450` as plain R,G,B. All purple, all blue, a single last LED and a single white LED running at 60 fps were all correct: **no blue shift, last LED correct, smooth**. The plugin now uses this for A201 only (`EvniaModel::static_buffer`); `slot_shift` is gone. The 32M2N6901A keeps the capture + `0xE100` path.
- Side effects: the OSD shows Ambiglow as Static while the plugin drives it; if the user picks another mode there, the plugin sets Static again within a second. A crash leaves the last frame as the Static colour (it can't be told apart from a real Static setting). Unknown: whether the firmware ever saves `0xC450` to non-volatile memory.

## Other findings from the plugin test (2026-11-27)
- **Clean shutdown works:** when OpenRGB was stopped through its scheduled task, the plugin's `Unload` released both monitors (both "released to the monitor" 5 ms apart in the log, registers byte 0 = 0 afterwards).
- When the plugin has control, the **32M2N6901A's OSD shows Ambiglow "off" and locks it**. The 34M2C8600's OSD stays changeable but has no visible effect: an all-black frame stays black with the OSD in Follow Video. Writing the capture block to block C (`0xE040`) too is accepted (apply flag cleared) but made no visible difference.

## Frame rate and timeout (34M2C8600, [tools/fps_timeout_test.py](tools/fps_timeout_test.py), run twice)
- The controller runs at **USB full speed**. A 138-byte E100 write takes **~3.0 ms** (min 2.0, p99 3.1, max 4.0), so **~333 frames/s** back-to-back. The last frame always reads back exactly as written.
- Visually: at the maximum rate the rainbow ran very fast with no freezing or garbling, so the LEDs really apply frames well above 30 fps. A fixed 30 fps was smooth and clean.
- **No idle timeout:** after capture, a solid frame and **90 s with no USB traffic**, the LEDs stayed green, the capture block was still set (byte 0 = 01) and the frame was intact. **No keep-alive is needed.** Re-sending at a low rate (e.g. once every few seconds) is still a cheap guard against the OSD or a power event taking over.
- Plugin consequence: cap at ~60 fps (OpenRGB rarely goes higher). USB time per frame is ~3 ms, so even two monitors on one thread are fine.

## Second monitor: 32M2N6901A (connected over USB later)
- **`0CF2:B219`**, product string **`Philips Evnia Gaming Monitor 32M2N6901A`** (a real model name, unlike the 34M2C8600's `6K7732`), serial `62431680yy (redacted)`. Bus speed full. The same vendor read works without any driver install.
- Zone table at E0A0: `00 02 | 00 12 00 10` → **2 zones: 18 + 16 = 34 LEDs**. That confirms the table is a zone count followed by u16 zone lengths.
- E020 = `00 0b 00 00 00 05 …` (OSD in Follow Video). It's the same control layout as the 34M2C8600.
- So **one protocol covers at least three PIDs** (A201, B201, B219). Match on VID 0x0CF2 and read the zones from E0A0. Detecting the LED count needs no per-model table.
- **Capture/E100/release work the same as on the 34M2C8600** ([tools/map_test.py](tools/map_test.py)). Release with the apply flag restores Follow Video.
- **Physical order** is like the 34M2C8600:
  - Zone 0 (idx 0–17) is the rear perimeter, starting bottom-right (user's rear view) and going up and around.
  - Zone 1 (idx 18–33) is the middle strip. It's diffused, so single LEDs can't be told apart.
  - There's no underside zone.
- **Colour order is R,B,G (green and blue swapped)**, unlike the 34M2C8600's R,G,B. [tools/order_test.py](tools/order_test.py) showed green→blue, blue→green, magenta→yellow, yellow→magenta, while red, cyan and white were unchanged.
  - This explains the earlier "end of the strip stays green, blue LED 33 not visible": blue showed as green.
  - **Confirmed for the whole monitor** (rear perimeter and middle strip). The colour order is per model, so the plugin keys it on PID: A201 → RGB, B219 → RBG, B201 → RGB (tomasf). Unknown PIDs default to RGB, with a user override in the widget.
  - **No colour-order register found.** A byte-by-byte compare of E000–E0FF on both monitors: E0C0–E0DF identical, E0E0–E0E2 identical (`7f 7f 7f`), E0F0 identical. Differences:
    - **E0E8** (A201 `19 f0 1a 1a 1a 50`, B219 `15 b7 15 ed`): firmware version or checksum?
    - **E0FE** (`d0` on B219 only).
    - **E040** on B219 is all zero apart from byte 15 = `01`.
    - **E030** on B219 has byte 1 = `00`, while E020 has `0b`.

    So the colour order comes from a per-PID table plus an override.
- USB isn't the issue: frames of 102 B, split 63+39 B and 120 B (40 LEDs) all read back correctly. Writing past N lights no extra LEDs.
- WinUSB: confirmed. MI_00 is named "Philips Evnia Gaming Monitor 32M2N6901A" with service WINUSB.
- **MI_01 is a HID LampArray (`UP:0059_U:0001`), i.e. Windows Dynamic Lighting.** That's unlike the 34M2C8600, whose MI_01 is vendor page 0xFF72.
  - OpenRGB 1.1 detects it natively as **"Philips Evnia Gaming Monitor 32M2N6901A"** (DetectionManager, single device with no zones). So with the plugin, this monitor appears **twice** in OpenRGB, and both can drive it.
  - To find out: is the native LampArray path good enough for this model (LED count and positions from LampArray reports, colour order handled by firmware)? How do the two paths interact (does USB capture override LampArray, or the other way round)? Windows' own Dynamic Lighting can also drive it.
  - For now: don't select both devices in an effect.

## Still open (after hardware testing)
1. ~~Frame rate and keep-alive~~: answered above.
2. ~~Brightness~~: answered (byte 3 is ignored; use RGB scaling). Still unknown: whether the speed and zone-select bytes matter in capture mode (probably not).
3. **Conflicts:** does Evnia Precision Center (if installed) overwrite E020 or take back control? Does the OSD menu take control back if the user opens it while captured?
4. **Second monitor (32M2N6901A):** it has a USB-B upstream port. Once its cable is connected, check the PID (A201 like the 34M2C8600, or B201 like the 49M2C8900), the zone table at E0A0, and the frame address.
5. **Sleep/resume and monitor power-off:** re-enumeration, and whether capture needs to be re-sent.
6. The HID 0xFF72 interface is still unexplored. It isn't needed for LED control.

## Open questions (original list; 1, 2, 3, 7 answered above)
1. Does the device show up as `0CF2:A201`? In PowerShell: `Get-PnpDevice -PresentOnly | ? InstanceId -match 'VID_0CF2'`. Which driver is bound (WinUSB?).
2. Does the hub also expose a **HID LampArray** interface (usage page 0x59), because of the Dynamic Lighting support? If so, that's a standard, self-describing alternative path (hidapi), and LampArray reports give the LED count and positions.
3. Byte order (RGB/GRB/BGR), and which physical LED is index 0 and in which direction they run.
4. Does a written frame persist, or does the firmware revert after a timeout? Is a keep-alive needed?
5. Conflicts with **Evnia Precision Center** and Windows Dynamic Lighting (both may fight over the LEDs). The Strimer plugin had the same issue with L-Connect, so it probably needs the same "close the vendor app" rule. Also turn off Dynamic Lighting's "use in background" for the monitor.
6. To find the mode/brightness registers: capture Precision Center with **USBPcap + Wireshark** while changing Ambiglow settings. Filter on `usb.idVendor == 0x0cf2` and look for other wIndex values and IN (0xC0) reads.
7. Can the model or LED count be read from the device (string descriptors, a read request), so it doesn't have to be configured by hand?

## Quick hardware test
Python with pyusb + libusb-1.0.dll, or a tiny C++ probe like `tools/strimer_probe.cpp` in the Strimer plugin:
```python
import usb.core
d = usb.core.find(idVendor=0x0CF2, idProduct=0xA201)
n = 46
d.ctrl_transfer(0x40, 0x80, 0x0000, 0xC450, bytes([255, 0, 0]) * n)   # all red
d.ctrl_transfer(0x40, 0x80, 0x0000, 0xC450, bytes([255, 0, 0]) + bytes(3 * (n - 1)))  # only LED 0 → find start/direction
```
Then sweep a single lit LED to map the positions, and try a wrong n to see whether the length must match exactly (the Strimer silently ignored a wrong LED count).

## Reuse from the Strimer plugin
That plugin already has everything this one needs, so copy its structure:
- `CMakeLists.txt`: Qt6, OpenRGB 1.1 source tree (plugin API 5), **libusb 1.0.27 linked statically** from `OpenRGB/dependencies`, and a standalone probe tool target. Reuse as-is and rename.
- `LianLiWirelessProtocol.*` → `EvniaAmbiglowDevice.*`: replace with a thin libusb wrapper. Keep the device-list / open / "connected but cannot be opened" error handling. The protocol shrinks to one `libusb_control_transfer`.
- `WirelessStrimerController.*` → RGBController: one **linear zone**, N LEDs, mode "Direct", with software brightness scaling (as in the Strimer plugin).
- `WirelessStrimerManager.*`: discovery, rescan, recovery after USB failures, per-device rate limit (USB control transfers are fast, so ~30–60 fps should be fine instead of 5), and profile save/restore.
- `WirelessStrimerWidget.*` → "Ambiglow" tab: LED count / model selection, flip direction, start offset, Identify, and a "set OSD to Static mode" hint.
- The plugin JSON, the README style (tested and untested hardware tables, AI-assisted disclaimer, known limitations) and GPL-2.0-or-later licence.

Alternative: a native OpenRGB controller (`Controllers/PhilipsEvniaController`) could be upstreamed to OpenRGB later. Start as a plugin for speed, and keep the protocol class OpenRGB-agnostic so it can move over.

## Other models (web research, partly unverified)
| Model | Ambiglow | USB upstream | Notes |
|---|---|---|---|
| 34M2C8600 | 4-sided | yes (USB-B) | 46 LEDs, verified here (3 zones 14/18/14). `0CF2:A201` 6K7732 |
| 32M2N6901A | 3-sided | **yes**: 1× USB-B up, 2× USB-A + 1× USB-C down ([spec](https://www.evnia.philips/uk/monitors/32m2n6901a_00)) | LED count and chip/PID unknown. Not on USB on this PC yet |
| 49M2C8900 | yes | yes | 44 LEDs, ENE KB7730 `0CF2:B201` (tomasf/evnia) |
| 32M2N6800M | yes | yes (USB-B) | spec sheet reportedly mentions Dynamic Lighting (unverified) |
| 27M2N8500, 42M2N8900 | yes | yes | listed in HyperHDR #1598, LED counts unknown |
| 32M2C5501 | yes | **no USB** | can't be controlled |

## Sources
- tomasf/evnia (49M2C8900, KB7730, capture/release registers): https://github.com/tomasf/evnia
- HyperHDR issue #1598: https://github.com/awawa-dev/HyperHDR/issues/1598
- Fork branch: https://github.com/grigosback/HyperHDR/tree/ambiglow-driver
- Driver commit: https://github.com/grigosback/HyperHDR/commit/0a2cea86d8c1e92ad26cdc6919aa8e9961a0f931
- SignalRGB request (no Ambiglow support): https://forum.signalrgb.com/t/request-philips-evnia-6000/8887
- Philips Evnia AmbiScape / Precision Center / Dynamic Lighting: https://www.evnia.philips/uk/blog/philips-evnia-ambiscape-room-synced-gaming-lighting
- HID LampArray tooling (if a LampArray interface exists): https://github.com/mrp2003/lampctl
- OpenRGB USB reverse-engineering guide: https://gitlab.com/santeri.pikarinen/OpenRGB/-/wikis/Reverse-engineering-a-new-USB-protocol-(Linux)
