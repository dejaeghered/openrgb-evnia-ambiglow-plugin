import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=int(sys.argv[2],16), backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
N = 34; W = b"\xff\xff\xff"
CAP = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
snap = rd(0xE020, 32); e100 = rd(0xE100, 3*40)
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"
def show(label, writes):
    print(ts(), label)
    for a, b in writes: wr(a, b)
    rb = rd(0xE100, 3*40); lit = [i for i in range(40) if rb[3*i:3*i+3] != b"\0\0\0"]
    print("        readback lit idx:", f"{lit[0]}..{lit[-1]} ({len(lit)})" if lit else "none"); time.sleep(6)
try:
    wr(0xE020, CAP); wr(0xE030, CAP)
    show("1 OFF", [(0xE100, bytes(3*40))])
    show("2 WHITE one 102-byte transfer", [(0xE100, W*N)])
    show("3 OFF", [(0xE100, bytes(3*40))])
    show("4 WHITE split 63+39 bytes", [(0xE100, W*21), (0xE100+63, W*13)])
    show("5 WHITE 40 LEDs (120 bytes)", [(0xE100, W*40)])
finally:
    wr(0xE100, e100)
    for a, o in ((0xE020, 0), (0xE030, 16)): wr(a, snap[o:o+15] + bytes([1]))
    time.sleep(0.5); print(ts(), "released; E020:", rd(0xE020, 16).hex(' '))
