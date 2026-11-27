# Does capture-block C (0xE040) stop the OSD effect showing through? Watch the 34M2C8600.
import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=int(sys.argv[2],16), backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
z = rd(0xE0A0, 18); N = sum(int.from_bytes(z[2+2*i:4+2*i], "big") for i in range(z[1]))
CAP = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
snap = rd(0xE020, 48)
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"
show = lambda: print("        E020:", rd(0xE020,16).hex(' '), "| E030:", rd(0xE030,16).hex(' '), "| E040:", rd(0xE040,16).hex(' '))
print("snapshot A/B/C:", snap.hex(' '))
try:
    wr(0xE020, CAP); wr(0xE030, CAP); wr(0xE100, bytes(3*N))
    print(ts(), "1: capture A+B, all black"); time.sleep(0.3); show(); time.sleep(9.7)
    wr(0xE040, CAP); wr(0xE100, bytes(3*N))
    print(ts(), "2: + capture C, all black"); time.sleep(0.3); show(); time.sleep(9.7)
    half = N // 2
    wr(0xE100, b"\xff\xff\xff"*half + bytes(3*(N-half)))
    print(ts(), f"3: LEDs 0..{half-1} white, rest black"); time.sleep(10)
    show()
finally:
    for a, o in ((0xE020, 0), (0xE030, 16), (0xE040, 32)):
        blk = bytearray(snap[o:o+16]); blk[0] = 0; blk[15] = 1; wr(a, bytes(blk))
    time.sleep(0.5); print(ts(), "released:"); show()
