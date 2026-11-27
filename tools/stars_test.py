# Starry-night style animation (purple/teal stars fading on black) at two frame rates, then release.
import sys, time, random, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=int(sys.argv[2],16), backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
z = rd(0xE0A0, 18); N = sum(int.from_bytes(z[2+2*i:4+2*i], "big") for i in range(z[1]))
CAP = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
COLS = [(0x80,0x00,0xFF), (0x2E,0x7D,0x7D)]
snap = rd(0xE020, 32)
def fix(f):
    # 34M2C8600: blue lands one LED later than red/green -> write each LED's blue into the next slot
    out = bytearray(len(f) + 3)
    for j in range(len(f) // 3):
        out[3*j] = f[3*j]; out[3*j+1] = f[3*j+1]; out[3*(j+1)+2] = f[3*j+2]
    return bytes(out) if FIX else f
FIX = len(sys.argv) > 3 and sys.argv[3] == "fix"
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"
def run(fps, seconds):
    stars = {}  # led -> (color, phase 0..1)
    end = time.perf_counter() + seconds; nxt = time.perf_counter(); frames = 0
    while time.perf_counter() < end:
        for led in range(N):
            if led not in stars and random.random() < 0.6 / fps: stars[led] = (random.choice(COLS), 0.0)
        f = bytearray(3*N)
        for led, (c, p) in list(stars.items()):
            p += 1.0 / (1.5 * fps)
            if p >= 1: del stars[led]; continue
            stars[led] = (c, p); k = 1 - abs(2*p - 1)
            f[3*led:3*led+3] = bytes(int(v*k) for v in c)
        wr(0xE100, fix(bytes(f))); frames += 1
        nxt += 1/fps; time.sleep(max(0, nxt - time.perf_counter()))
    return frames
try:
    wr(0xE020, CAP); wr(0xE030, CAP)
    print(ts(), "stars @60 fps", "fixed" if FIX else "raw"); n = run(60, 20); print(ts(), f"  {n} frames")
finally:
    for a, o in ((0xE020, 0), (0xE030, 16)):
        blk = bytearray(snap[o:o+16]); blk[0] = 0; blk[15] = 1; wr(a, bytes(blk))
    print(ts(), "released")
