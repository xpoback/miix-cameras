#!/usr/bin/env python3
# Usage: python3 cache-open-range-test.py start [STARTS]     on the tablet; starts the cameras in turns with a full page cache, 20 starts unless given
#        python3 cache-open-range-test.py open               opens both cameras a second time while one is running
#        python3 cache-open-range-test.py range [PICTURES]   share of brightness values outside 16 to 235, 5 pictures per camera unless given
# Prints numbers only. Pictures stay in memory and are never written to a file.
import collections, errno, fcntl, glob, os, struct, subprocess, sys, threading, time

W, H = 1280, 720
G_FMT, S_FMT, REQBUFS = 0xC0D05604, 0xC0D05605, 0xC0145608
CAPTURE, MMAP = 1, 1
NV12 = int.from_bytes(b"NV12", "little")


def cameras():
    found = {}
    for name in glob.glob("/sys/class/video4linux/video*/name"):
        text = open(name).read().strip()
        if text in ("Front Camera", "Back Camera"):
            found[text.split()[0].lower()] = "/dev/" + name.split("/")[-2]
    if len(found) < 2:
        sys.exit("both cameras are needed, found: %s. Run: miix-camera check" % (found or "none"))
    return dict(sorted(found.items(), reverse=True))


def capture(dev, *options, out="/dev/null"):
    return ["v4l2-ctl", "-d", dev, "--set-fmt-video=width=%d,height=%d,pixelformat=NV12" % (W, H),
            "--stream-mmap=4", "--stream-to=" + out, *options]


def free_mb():
    for line in open("/proc/meminfo"):
        if line.startswith("MemFree:"):
            return int(line.split()[1]) // 1024


def kernel_failures():
    log = subprocess.run(["sudo", "-n", "dmesg"], capture_output=True, text=True)
    return log.stdout.count("alloc_pages_bulk() failed") if log.returncode == 0 else None


def files():
    """Endless walk through /usr. It is larger than the memory, so most reads are not in the cache yet."""
    while True:
        for folder, _, names in os.walk("/usr"):
            for name in names:
                path = os.path.join(folder, name)
                if os.path.isfile(path) and not os.path.islink(path):
                    yield path


def fill_cache(source, most_mb):
    """Reads files until the free memory no longer shrinks. The kernel keeps a small reserve free."""
    read, lowest, since = 0, free_mb(), 0
    while read < most_mb << 20 and since < 64 << 20:
        try:
            with open(next(source), "rb", buffering=0) as f:
                while part := f.read(1 << 20):
                    read += len(part)
                    since += len(part)
        except OSError:
            continue
        now = free_mb()
        if now < lowest - 2:
            lowest, since = now, 0


def test_start(starts):
    cams, source = cameras(), files()
    print("filling the page cache, %d MB free" % free_mb(), flush=True)
    fill_cache(source, 3000)
    before, bad = kernel_failures(), collections.Counter()
    for n in range(starts):
        name = list(cams)[n % 2]
        fill_cache(source, 400)
        free, logged = free_mb(), kernel_failures()
        try:
            run = subprocess.run(capture(cams[name], "--stream-count=3", "--verbose"), stdin=subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=8)
            text = run.stdout
        except subprocess.TimeoutExpired as late:
            text = late.stdout or ""
            if isinstance(text, bytes):
                text = text.decode(errors="replace")
        got = text.count("cap dqbuf")
        if got < 3:
            bad[name] += 1
            reason = [x.strip() for x in text.splitlines() if "returned -1" in x or "fail" in x.lower() or "error" in x.lower()]
            print("start %d, %s: %d of 3 pictures, %d MB free, %s" % (n + 1, name, got, free, reason[:1] or "no message"), flush=True)
        elif logged is not None and (more := kernel_failures()) is not None and more > logged:
            print("start %d, %s: pictures arrived, %d allocation failures in the kernel log" % (n + 1, name, more - logged), flush=True)
    after = kernel_failures()
    print("failed starts: %d of %d (front %d, back %d), %d MB free before the last start" % (sum(bad.values()), starts, bad["front"], bad["back"], free))
    print("\"alloc_pages_bulk() failed\" in the kernel log: %s" % ("not readable" if None in (before, after) else after - before))


def attempt(fd, request, data):
    try:
        fcntl.ioctl(fd, request, data)
        return "ok"
    except OSError as e:
        return errno.errorcode.get(e.errno, str(e.errno))


def second_open(dev):
    try:
        fd = os.open(dev, os.O_RDWR | os.O_NONBLOCK)
    except OSError as e:
        return "open " + errno.errorcode.get(e.errno, str(e.errno))
    try:
        fmt = bytearray(struct.pack("I4x", CAPTURE) + bytes(200))
        result = ["open ok", "read format " + attempt(fd, G_FMT, fmt)]
        result[-1] += " %dx%d" % struct.unpack_from("II", fmt, 8)
        fmt = bytearray(struct.pack("I4xIIII", CAPTURE, 640, 480, NV12, 1) + bytes(184))
        result.append("change format " + attempt(fd, S_FMT, fmt))
        result.append("request buffers " + attempt(fd, REQBUFS, bytearray(struct.pack("IIIII", 2, CAPTURE, MMAP, 0, 0))))
        return ", ".join(result)
    finally:
        os.close(fd)


def test_open():
    cams = cameras()
    for name, dev in cams.items():
        pictures = [0]
        run = subprocess.Popen(capture(dev, "--verbose"), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

        def count():
            for line in run.stdout:
                pictures[0] += "cap dqbuf" in line
        reader = threading.Thread(target=count)
        reader.start()
        try:
            time.sleep(3)
            if not pictures[0]:
                print("%s camera delivers no pictures, it may be in use" % name)
                continue
            for other, path in cams.items():
                print("%s is running, second open of %s: %s" % (name, other, second_open(path)), flush=True)
            time.sleep(0.5)
            start = pictures[0]
            time.sleep(2)
            print("%s afterwards: %.1f pictures per second" % (name, (pictures[0] - start) / 2), flush=True)
        finally:
            run.terminate()
            try:
                run.wait(5)
            except subprocess.TimeoutExpired:
                run.kill()
            reader.join()
            time.sleep(0.5)


def outside(picture, width, height, stride):
    """Counts for one NV12 picture: brightness below 16, above 235, all, color outside 16 to 240, all"""
    def rows(first, number):
        if stride == width:
            return picture[first * stride:(first + number) * stride]
        return b"".join(picture[(first + r) * stride:(first + r) * stride + width] for r in range(number))
    y, uv = collections.Counter(rows(0, height)), collections.Counter(rows(height, height // 2))
    return (sum(n for v, n in y.items() if v < 16), sum(n for v, n in y.items() if v > 235), sum(y.values()),
            sum(n for v, n in uv.items() if v < 16 or v > 240), sum(uv.values()))


def test_range(pictures):
    for name, dev in cameras().items():
        # The first pictures are for exposure and white balance.
        try:
            run = subprocess.run(capture(dev, "--stream-skip=45", "--stream-count=%d" % pictures, out="-"),
                                 stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=10 + pictures)
        except subprocess.TimeoutExpired:
            print("%s: no pictures within %d seconds" % (name, 10 + pictures), flush=True)
            continue
        info = subprocess.run(["v4l2-ctl", "-d", dev, "--get-fmt-video"], capture_output=True, text=True).stdout
        value = {k.strip(): v.strip() for k, _, v in (x.partition(":") for x in info.splitlines())}
        if value.get("Width/Height") != "%d/%d" % (W, H):
            print("%s: size is %s, expected %d/%d" % (name, value.get("Width/Height"), W, H))
            continue
        stride, size = int(value["Bytes per Line"]), int(value["Size Image"])
        if len(run.stdout) < size or len(run.stdout) % size:
            print("%s: %d bytes received, a picture has %d. %s" % (name, len(run.stdout), size, run.stderr.decode(errors="replace").strip()[-150:]))
            continue
        low, high, all_y, color, all_uv = map(sum, zip(*(outside(run.stdout[i:i + size], W, H, stride) for i in range(0, len(run.stdout), size))))
        print("%s, %d pictures, reported as %s, %s: below 16: %.1f %%, above 235: %.1f %%, color outside 16 to 240: %.2f %%" % (
            name, len(run.stdout) // size, value.get("Colorspace"), value.get("Quantization"),
            100 * low / all_y, 100 * high / all_y, 100 * color / all_uv), flush=True)


def usage():
    sys.exit("".join(line[2:] for line in open(__file__).readlines()[1:4]).rstrip())


if __name__ == "__main__":
    command, rest = (sys.argv + [""])[1], sys.argv[2:]
    if len(rest) > 1 or (rest and (command == "open" or not rest[0].isdigit() or int(rest[0]) < 1)):
        usage()
    if command == "start":
        test_start(int(rest[0]) if rest else 20)
    elif command == "open":
        test_open()
    elif command == "range":
        test_range(int(rest[0]) if rest else 5)
    else:
        usage()
