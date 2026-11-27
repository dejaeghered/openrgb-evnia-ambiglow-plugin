# Which channel is shifted? Single LEDs on the rear zone: cyan plain, purple with red in previous slot, yellow plain.
import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=int(sys.argv[2],16), backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
z = rd(0xE0A0, 18); zones = [int.from_bytes(z[2+2*i:4+2*i], "big") for i in range(z[1])]; N = sum(zones)
CAP = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
snap = rd(0xE020, 32)
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"
i = zones[0] // 2
def frame(sets):
    f = bytearray(3*N)
    for slot, ch, v in sets: f[3*slot + ch] = v
    return bytes(f)
try:
    wr(0xE020, CAP); wr(0xE030, CAP)
    steps = [("cyan plain",                   frame([(i, 1, 0xFF), (i, 2, 0xFF)])),
             ("purple, red in previous slot", frame([(i - 1, 0, 0x80), (i, 2, 0xFF)])),
             ("yellow plain",                 frame([(i, 0, 0xFF), (i, 1, 0xFF)]))]
    for label, f in steps:
        wr(0xE100, f); print(ts(), label); time.sleep(10)
finally:
    for a, o in ((0xE020, 0), (0xE030, 16)):
        blk = bytearray(snap[o:o+16]); blk[0] = 0; blk[15] = 1; wr(a, bytes(blk))
    print(ts(), "released")
