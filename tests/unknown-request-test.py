#!/usr/bin/env python3
# Usage: python3 unknown-request-test.py   on the tablet; every camera device has to refuse requests it does not know, about a second
# A device that accepts them keeps programs such as Cheese in an endless loop while they list the inputs. No camera is started.
import errno, fcntl, glob, struct, sys

REQUESTS = {
    "input 999": (0xC050561A, struct.pack("I76x", 999)),
    "unknown request": (0xC00456FE, bytes(4)),
}
devices = sorted(glob.glob("/dev/v4l-subdev*") + glob.glob("/dev/video*"))
if not devices:
    sys.exit("no camera devices found. Run: miix-camera check")
failed = 0
for path in devices:
    with open(path, "rb+", buffering=0) as device:
        for name, (number, data) in REQUESTS.items():
            try:
                fcntl.ioctl(device, number, bytearray(data))
                answer = "accepted"
            except OSError as error:
                answer = errno.errorcode[error.errno]
            good = answer in ("ENOTTY", "EINVAL")
            failed += not good
            print("%-6s %s, %s: %s" % ("ok" if good else "FAILED", path, name, answer))
sys.exit(1 if failed else 0)
