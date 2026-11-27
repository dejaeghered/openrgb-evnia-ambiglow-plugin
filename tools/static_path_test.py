"""34M2C8600: frames through the monitor's own Static mode (0xC450) instead of capture + 0xE100.
Does that path show the last LED correctly, without the blue shift, and fast enough for effects?"""
import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=int(sys.argv[2], 16), backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
STATIC = bytes.fromhex("00 01 02 00 00 05 00 00 00 00 00 00 00 00 00 01")
N = 46
snap = rd(0xE020, 48); c450 = rd(0xC450, N * 3)
print("snapshot A/B/C:", snap.hex(' '))
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"

def leds(fill=b"\0\0\0", **at):
    f = bytearray(fill * N)
    for k, v in at.items():
        i = int(k[1:]); f[i*3:i*3+3] = bytes.fromhex(v)
    return bytes(f)

try:
    for a in (0xE020, 0xE030, 0xE040): wr(a, STATIC)
    time.sleep(0.3)
    print(ts(), "1 all purple"); wr(0xC450, leds(b"\xff\x00\xff")); time.sleep(8)
    print(ts(), "2 all blue");   wr(0xC450, leds(b"\x00\x00\xff")); time.sleep(8)
    print(ts(), "3 black, first LED and last LED blue"); wr(0xC450, leds(s0="0000ff", s45="0000ff")); time.sleep(8)
    print(ts(), "4 one white LED running at 60 fps")
    t = time.perf_counter(); n = 0
    while time.perf_counter() - t < 10:
        wr(0xC450, leds(**{f"s{n % N}": "ffffff"})); n += 1; time.sleep(1/60)
    print(ts(), f"   {n} frames")
finally:
    wr(0xC450, c450)
    for i, a in enumerate((0xE020, 0xE030, 0xE040)): wr(a, bytes([0]) + snap[i*16+1:i*16+15] + bytes([1]))
    time.sleep(0.5); print(ts(), "released")
