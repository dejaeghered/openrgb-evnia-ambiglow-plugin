# Visible Ambiglow test: R, G, B (3 s each), then single-LED chase for byte order + index 0/direction, then restore.
import sys, time, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=0xA201, backend=be)
N = 46
rd = lambda: bytes(d.ctrl_transfer(0xC0, 0x81, 0, 0xC450, 3*N, timeout=1000))
wr = lambda b: d.ctrl_transfer(0x40, 0x80, 0, 0xC450, b, timeout=1000)
orig = rd()
try:
    for name, c in (("bytes FF0000", (255,0,0)), ("bytes 00FF00", (0,255,0)), ("bytes 0000FF", (0,0,255))):
        print("showing", name); wr(bytes(c)*N); time.sleep(5)
    print("chase: LED index 0 -> 45 in white, 0.25 s each")
    for i in range(N):
        f = bytearray(3*N); f[3*i:3*i+3] = b"\xff\xff\xff"; wr(bytes(f)); time.sleep(0.4)
finally:
    wr(orig); print("restored original colours")
