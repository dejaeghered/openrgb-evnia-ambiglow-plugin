"""Which bytes drive the last underside LED of the 34M2C8600 (46 LEDs, blue one slot late)?
Everything is black except what each step names. Raw bytes, no colour order or shift applied."""
import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=int(sys.argv[2], 16), backend=be)
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
CAP = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
N, SLOTS = 46, 52
snap = rd(0xE020, 48); e100 = rd(0xE100, SLOTS * 3)
print("E100 slots 44..51 before:", " | ".join(e100[i*3:i*3+3].hex(' ') for i in range(44, SLOTS)))
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:5.1f}s]"

def frame(**slots):
    f = bytearray(SLOTS * 3)
    for k, v in slots.items():
        i = int(k[1:]); f[i*3:i*3+3] = bytes.fromhex(v)
    return bytes(f)

steps = [
    ("1 all black (52 slots)",                 frame()),
    ("2 slot 45 = red only",                   frame(s45="ff0000")),
    ("3 slot 45 = green only",                 frame(s45="00ff00")),
    ("4 slot 46 = blue only",                  frame(s46="0000ff")),
    ("5 slot 46 = white",                      frame(s46="ffffff")),
    ("6 slot 44 = white",                      frame(s44="ffffff")),
]
try:
    for a in (0xE020, 0xE030, 0xE040): wr(a, CAP)
    for label, f in steps:
        wr(0xE100, f); print(ts(), label); time.sleep(6)
finally:
    wr(0xE100, e100)
    for i, a in enumerate((0xE020, 0xE030, 0xE040)): wr(a, bytes([0]) + snap[i*16+1:i*16+15] + bytes([1]))
    time.sleep(0.5); print(ts(), "released")
