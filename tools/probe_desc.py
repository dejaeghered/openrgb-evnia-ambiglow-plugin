import sys, usb.core, usb.util, usb.backend.libusb1 as lb
be = lb.get_backend(find_library=lambda x: sys.argv[1])
d = usb.core.find(idVendor=0x0CF2, idProduct=0xA201, backend=be)
print(d)
for i in (1,2,3):
    try: print("str", i, repr(usb.util.get_string(d, i)))
    except Exception as e: print("str", i, "ERR", e)
# MS OS descriptor string 0xEE
try: print("0xEE", bytes(d.ctrl_transfer(0x80, 6, 0x03EE, 0, 255)))
except Exception as e: print("0xEE ERR", e)
# HID report descriptor of interface 1 (standard GET_DESCRIPTOR, recipient interface)
try:
    r = bytes(d.ctrl_transfer(0x81, 6, 0x2200, 1, 1024)); print("HID report desc", len(r), r.hex(' '))
except Exception as e: print("HID desc ERR", e)
