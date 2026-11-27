# Capture -> R/G/B via E100 -> single-LED chase with red(0)/blue(last) markers -> release with apply flag.
# usage: python -I map_test.py <libusb dll> <PID hex>
import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
PID = int(sys.argv[2], 16)
d = usb.core.find(idVendor=0x0CF2, idProduct=PID, backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
z = rd(0xE0A0, 18); zones = [int.from_bytes(z[2+2*i:4+2*i], "big") for i in range(z[1])]; N = sum(zones)
print(f"PID {PID:04x} zones={zones} N={N}")
CAP = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
snap = rd(0xE020, 32); e100 = rd(0xE100, 3*N)
print("snapshot E020:", snap.hex(' ')); print("E100 before:", e100[:24].hex(' '))
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"
try:
    wr(0xE020, CAP); wr(0xE030, CAP)
    for name, c in (("RED", (255,0,0)), ("GREEN", (0,255,0)), ("BLUE", (0,0,255))):
        print(ts(), name); wr(0xE100, bytes(c)*N); time.sleep(5)
    print(ts(), "chase 0 ->", N-1, "| zone starts at", [sum(zones[:i]) for i in range(len(zones))])
    for i in range(N):
        f = bytearray(3*N); f[0:3] = b"\xff\x00\x00"; f[3*(N-1):] = b"\x00\x00\xff"; f[3*i:3*i+3] = b"\xff\xff\xff"
        wr(0xE100, bytes(f)); time.sleep(0.4)
    time.sleep(1)
    print(ts(), "E020 while captured:", rd(0xE020, 16).hex(' '))
finally:
    wr(0xE100, e100)
    for a, o in ((0xE020, 0), (0xE030, 16)): wr(a, snap[o:o+15] + bytes([1]))
    time.sleep(0.5); print(ts(), "released; E020 now:", rd(0xE020, 32).hex(' '))
