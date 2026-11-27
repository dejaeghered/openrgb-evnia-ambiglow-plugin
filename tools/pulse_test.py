# Dynamic colour test: pulsing purple, pulsing teal, moving purple/teal bands, all at 60 fps. Then release.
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
def animate(seconds, frame_fn, fps=60):
    start = time.perf_counter(); nxt = start
    while time.perf_counter() - start < seconds:
        wr(0xE100, frame_fn(time.perf_counter() - start))
        nxt += 1/fps; time.sleep(max(0, nxt - time.perf_counter()))
pulse = lambda c: (lambda t: bytes(int(v * (0.55 + 0.45*math.sin(t*3))) for v in c) * N)
def bands(t):
    shift = int(t * 12)
    return b"".join(bytes(P if ((i + shift) // 6) % 2 == 0 else T) for i in range(N))
try:
    wr(0xE020, CAP); wr(0xE030, CAP)
    print(ts(), "pulsing purple"); animate(10, pulse(P))
    print(ts(), "pulsing teal");   animate(10, pulse(T))
    print(ts(), "moving bands");   animate(10, bands)
finally:
    for a, o in ((0xE020, 0), (0xE030, 16)):
        blk = bytearray(snap[o:o+16]); blk[0] = 0; blk[15] = 1; wr(a, bytes(blk))
    print(ts(), "released")
