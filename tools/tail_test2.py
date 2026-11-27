import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=int(sys.argv[2],16), backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
CAP = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
snap = rd(0xE020, 32); e100 = rd(0xE100, 120)
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"
R,G,B,Wh,M = b"\xff\0\0", b"\0\xff\0", b"\0\0\xff", b"\xff\xff\xff", b"\xff\0\xff"
steps = [("1 red 34", R*34, False), ("2 green 34", G*34, False), ("3 blue 34", B*34, False),
         ("4 blue 34 resent + readback", B*34, True), ("5 white 40", Wh*40, False),
         ("6 blue 34", B*34, False), ("7 magenta 40", M*40, False)]
try:
    wr(0xE020, CAP); wr(0xE030, CAP)
    for label, f, readback in steps:
        wr(0xE100, f); extra = ""
        if readback: extra = " readback ok=" + str(rd(0xE100, len(f)) == f)
        print(ts(), label + extra); time.sleep(5)
    print(ts(), "final E100 readback == magenta:", rd(0xE100, 120) == M*40, "| E020:", rd(0xE020,16).hex(' '))
finally:
    wr(0xE100, e100)
    for a, o in ((0xE020, 0), (0xE030, 16)): wr(a, snap[o:o+15] + bytes([1]))
    time.sleep(0.5); print(ts(), "released; E020:", rd(0xE020, 16).hex(' '))
