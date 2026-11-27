import sys, usb.core, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=0xA201, backend=be)
def rd(addr, n):
    return bytes(d.ctrl_transfer(0xC0, 0x81, (addr>>16)&0xFFFF, addr&0xFFFF, n, timeout=1000))
start, length = int(sys.argv[2],16), int(sys.argv[3],16)
for a in range(start, start+length, 64):
    try: b = rd(a, 64); print(f"{a:08X}: {b.hex(' ')}")
    except Exception as e: print(f"{a:08X}: ERR {e}")
