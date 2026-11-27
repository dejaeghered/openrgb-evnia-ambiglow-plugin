"""34M2C8600: does the last LED's blue (slot 46, past the 46 LEDs) hold, sent once vs. at 60 fps?
Writes the plugin's layout (blue one slot later) and reads slot 46 back during each step."""
import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=int(sys.argv[2], 16), backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
CAP = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
N = 46
snap = rd(0xE020, 48); e100 = rd(0xE100, 156)
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"

def shifted(r, g, b):
    f = bytearray((N + 1) * 3)
    for i in range(N):
        f[i*3] = r; f[i*3+1] = g; f[(i+1)*3+2] = b
    return bytes(f)

steps = [("1 purple, sent once", shifted(255, 0, 255), False),
         ("2 purple, 60 fps",    shifted(255, 0, 255), True),
         ("3 blue, sent once",   shifted(0, 0, 255),   False),
         ("4 blue, 60 fps",      shifted(0, 0, 255),   True)]
try:
    for a in (0xE020, 0xE030, 0xE040): wr(a, CAP)
    for label, f, repeat in steps:
        print(ts(), label); seen = set(); t = time.perf_counter(); wr(0xE100, f)
        while time.perf_counter() - t < 8:
            if repeat: wr(0xE100, f)
            seen.add(rd(0xE100 + 135, 9).hex(' '))
            time.sleep(1/60)
        print("      slots 45..47 seen:", sorted(seen))
finally:
    wr(0xE100, e100)
    for i, a in enumerate((0xE020, 0xE030, 0xE040)): wr(a, bytes([0]) + snap[i*16+1:i*16+15] + bytes([1]))
    time.sleep(0.5); print(ts(), "released")
