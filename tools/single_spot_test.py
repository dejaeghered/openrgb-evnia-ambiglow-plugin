# One purple LED per zone (middle of each zone), everything else black. Then release.
import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=int(sys.argv[2],16), backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
z = rd(0xE0A0, 18); zones = [int.from_bytes(z[2+2*i:4+2*i], "big") for i in range(z[1])]; N = sum(zones)
CAP = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
COLOR = bytes.fromhex(sys.argv[3]) if len(sys.argv) > 3 else bytes((0x80, 0x00, 0xFF))
snap = rd(0xE020, 32)
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"
try:
    wr(0xE020, CAP); wr(0xE030, CAP)
    start = 0
    for zi, count in enumerate(zones):
        led = start + count // 2
        f = bytearray(3*N); f[3*led:3*led+3] = COLOR
        wr(0xE100, bytes(f)); print(ts(), f"zone {zi} ({count} LEDs): LED {led} = {COLOR.hex()}"); time.sleep(10)
        start += count
finally:
    for a, o in ((0xE020, 0), (0xE030, 16)):
        blk = bytearray(snap[o:o+16]); blk[0] = 0; blk[15] = 1; wr(a, bytes(blk))
    print(ts(), "released")
