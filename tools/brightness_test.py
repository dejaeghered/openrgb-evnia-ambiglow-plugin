# Brightness test on all connected Evnia controllers: capture-block byte 3 sweep, then software dimming, then release.
import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
devs = []
for d in usb.core.find(find_all=True, idVendor=0x0CF2, backend=be):
    rd = lambda a, n, d=d: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
    z = rd(0xE0A0, 18); N = sum(int.from_bytes(z[2+2*i:4+2*i], "big") for i in range(z[1]))
    devs.append(dict(d=d, N=N, snap=rd(0xE020, 32), e100=rd(0xE100, 3*N)))
    print(f"{d.idProduct:04x}: N={N}")
wr = lambda dev, a, b: dev["d"].ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
rd = lambda dev, a, n: bytes(dev["d"].ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
def cap(bri): return bytes([0x01,0x00,0x02,bri,0x00,0x05,0,0,0,0x02,0xFF,0,0,0,0,0x01])
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"
steps = [(4,255),(3,255),(2,255),(1,255),(0,255),(4,64),(8,255)]
try:
    for bri, lvl in steps:
        for dev in devs:
            wr(dev, 0xE020, cap(bri)); wr(dev, 0xE030, cap(bri)); wr(dev, 0xE100, bytes([lvl])*3*dev["N"])
        time.sleep(0.3)
        print(ts(), f"byte3={bri} white={lvl}  E020:", " | ".join(rd(dev, 0xE020, 16).hex(' ') for dev in devs))
        time.sleep(3.7)
finally:
    for dev in devs:
        wr(dev, 0xE100, dev["e100"])
        for a, o in ((0xE020, 0), (0xE030, 16)): wr(dev, a, dev["snap"][o:o+15] + bytes([1]))
    time.sleep(0.5); print(ts(), "released:", " | ".join(rd(dev, 0xE020, 16).hex(' ') for dev in devs))
