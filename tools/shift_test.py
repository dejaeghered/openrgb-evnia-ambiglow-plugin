# Verify the "red comes from the next LED's slot" model: uncorrected vs corrected single purple LED.
import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=int(sys.argv[2],16), backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
z = rd(0xE0A0, 18); zones = [int.from_bytes(z[2+2*i:4+2*i], "big") for i in range(z[1])]; N = sum(zones)
CAP = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
R, G, B = 0x80, 0x00, 0xFF
snap = rd(0xE020, 32)
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"
def plain(i):
    f = bytearray(3*N + 1); f[3*i:3*i+3] = bytes((R, G, B)); return bytes(f)
def corrected(i):
    f = bytearray(3*N + 1); f[3*i+1] = G; f[3*i+2] = B; f[3*i+3] = R; return bytes(f)
mid = [sum(zones[:k]) + zones[k] // 2 for k in range(len(zones))]
try:
    wr(0xE020, CAP); wr(0xE030, CAP)
    last = len(zones) - 1
    steps = [("rear, uncorrected", plain(mid[0])), ("rear, corrected", corrected(mid[0])), ("underside, uncorrected", plain(mid[last])), ("underside, corrected", corrected(mid[last]))]
    for label, f in steps:
        wr(0xE100, f); print(ts(), label); time.sleep(10)
finally:
    for a, o in ((0xE020, 0), (0xE030, 16)):
        blk = bytearray(snap[o:o+16]); blk[0] = 0; blk[15] = 1; wr(a, bytes(blk))
    print(ts(), "released")
