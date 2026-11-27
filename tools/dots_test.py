# Isolated lit LEDs on black: static full, static teal, static dim, fading. Then release.
import sys, time, math, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=int(sys.argv[2],16), backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
z = rd(0xE0A0, 18); N = sum(int.from_bytes(z[2+2*i:4+2*i], "big") for i in range(z[1]))
CAP = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
P, T = (0x80,0x00,0xFF), (0x2E,0x7D,0x7D)
snap = rd(0xE020, 32)
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"
def dots(c, k=1.0): return b"".join(bytes(int(v*k) for v in c) if i % 4 == 0 else b"\0\0\0" for i in range(N))
try:
    wr(0xE020, CAP); wr(0xE030, CAP)
    print(ts(), "purple dots");      wr(0xE100, dots(P)); time.sleep(10)
    print(ts(), "teal dots");        wr(0xE100, dots(T)); time.sleep(10)
    print(ts(), "dim purple dots");  wr(0xE100, dots(P, 0.3)); time.sleep(10)
    print(ts(), "fading purple dots @60fps")
    start = time.perf_counter(); nxt = start
    while time.perf_counter() - start < 10:
        k = 0.5 - 0.5*math.cos((time.perf_counter()-start) * 2.5)
        wr(0xE100, dots(P, k)); nxt += 1/60; time.sleep(max(0, nxt - time.perf_counter()))
finally:
    for a, o in ((0xE020, 0), (0xE030, 16)):
        blk = bytearray(snap[o:o+16]); blk[0] = 0; blk[15] = 1; wr(a, bytes(blk))
    print(ts(), "released")
