# Channel-order test: solid colours 5 s each, all LEDs, then release.
import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=int(sys.argv[2],16), backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
z = rd(0xE0A0, 18); N = sum(int.from_bytes(z[2+2*i:4+2*i], "big") for i in range(z[1]))
CAP = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
snap = rd(0xE020, 32); e100 = rd(0xE100, 3*N)
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"
cols = [("red",(255,0,0)),("green",(0,255,0)),("blue",(0,0,255)),("magenta",(255,0,255)),
        ("cyan",(0,255,255)),("yellow",(255,255,0)),("white",(255,255,255))]
try:
    wr(0xE020, CAP); wr(0xE030, CAP)
    for name, c in cols:
        wr(0xE100, bytes(c)*N); print(ts(), name); time.sleep(5)
finally:
    wr(0xE100, e100)
    for a, o in ((0xE020, 0), (0xE030, 16)): wr(a, snap[o:o+15] + bytes([1]))
    time.sleep(0.5); print(ts(), "released; E020:", rd(0xE020, 16).hex(' '))
