import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=0xA201, backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
N = 46
bk = open("backup_E000_E0FF.bin","rb").read(); orig_c450 = open("orig_c450.bin","rb").read()[:3*N]
base = bk[0x20:0x60]; e100 = rd(0xE100, 3*N)
cap = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
t0 = time.time(); ts = lambda: f"t={time.time()-t0:4.1f}s"
try:
    wr(0xE020, cap); wr(0xE030, cap)
    print(ts(), "capture written; E020 readback:", rd(0xE020, 32).hex(' '))
    print(ts(), "RED via 0xC450 (5s)"); wr(0xC450, bytes([255,0,0])*N); time.sleep(5)
    print(ts(), "GREEN via 0xE100 (5s)"); wr(0xE100, bytes([0,255,0])*N); time.sleep(5)
    print(ts(), "BLUE via both (5s)"); wr(0xC450, bytes([0,0,255])*N); wr(0xE100, bytes([0,0,255])*N); time.sleep(5)
    print(ts(), "E020..:", rd(0xE020, 48).hex(' '))
finally:
    wr(0xE100, e100); wr(0xC450, orig_c450)
    for a, o in ((0xE020, 0), (0xE030, 16)): wr(a, base[o:o+15] + bytes([1]))  # release: restore blocks A/B with apply flag
    print(ts(), "restored; E020..E05F E020 now:", rd(0xE020, 16).hex(" "))
