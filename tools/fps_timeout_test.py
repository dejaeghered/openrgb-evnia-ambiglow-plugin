import sys, time, colorsys, statistics, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
PID = int(sys.argv[2],16) if len(sys.argv)>2 else 0xA201
d = usb.core.find(idVendor=0x0CF2, idProduct=PID, backend=be)
z = bytes(d.ctrl_transfer(0xC0,0x81,0,0xE0A0,2+2*8)); N = sum(int.from_bytes(z[2+2*i:4+2*i],"big") for i in range(z[1])); print(f"PID {PID:04x} zones={z[1]} N={N}")
print("speed:", {1:"low",2:"full",3:"high",4:"super"}.get(d.speed, d.speed))
rd = lambda a, n: bytes(d.ctrl_transfer(0xC0, 0x81, 0, a, n, timeout=1000))
wr = lambda a, b: d.ctrl_transfer(0x40, 0x80, 0, a, b, timeout=1000)
T0 = time.perf_counter(); ts = lambda: f"[{time.perf_counter()-T0:6.1f}s]"
CAP = bytes.fromhex("01 00 02 04 00 05 00 00 00 02 FF 00 00 00 00 01")
def rainbow(phase):
    out = bytearray()
    for i in range(N):
        r,g,b = colorsys.hsv_to_rgb(((i/N)+phase) % 1.0, 1, 1); out += bytes((int(r*255),int(g*255),int(b*255)))
    return bytes(out)
frames = [rainbow(k/120) for k in range(120)]
snap = rd(0xE020, 64); print(ts(), "snapshot E020:", snap[:16].hex(' '))
try:
    wr(0xE020, CAP); wr(0xE030, CAP)
    # 1. max rate
    print(ts(), "PHASE 1: max rate 10 s"); lat=[]; k=0; end=time.perf_counter()+10
    while time.perf_counter() < end:
        t=time.perf_counter(); wr(0xE100, frames[k%120]); lat.append((time.perf_counter()-t)*1000); k+=1
    print(ts(), f"  frames={k} fps={k/10:.1f} latency ms: min={min(lat):.2f} med={statistics.median(lat):.2f} p99={sorted(lat)[int(len(lat)*.99)]:.2f} max={max(lat):.2f}")
    ok = rd(0xE100, 3*N) == frames[(k-1)%120]; print(ts(), "  last frame readback matches:", ok)
    # 2. 30 fps
    print(ts(), "PHASE 2: 30 fps 10 s"); nxt=time.perf_counter(); k2=0
    for _ in range(300):
        wr(0xE100, frames[k2%120]); k2+=1; nxt+=1/30; time.sleep(max(0, nxt-time.perf_counter()))
    # 3. idle
    wr(0xE100, bytes([0,255,0])*N); print(ts(), "PHASE 3: solid GREEN, no USB traffic for 90 s")
    time.sleep(90)
    print(ts(), "  after idle E020:", rd(0xE020, 32).hex(' '))
    print(ts(), "  after idle E100[0:6]:", rd(0xE100, 6).hex(' '))
finally:
    for a, o in ((0xE020, 0), (0xE030, 16)): wr(a, snap[o:o+15] + bytes([1]))  # release: restore blocks A/B with apply flag
    print(ts(), "released; E020 now:", rd(0xE020, 16).hex(' '))
