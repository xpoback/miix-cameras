#!/usr/bin/env python3
# Usage: python3 shared-open-test.py   on the tablet; several programs open, use and close the cameras in different orders, about a minute
# Needs drivers that allow a second open(). Prints numbers only, no picture is stored.
import errno, glob, os, signal, subprocess, sys, threading, time

failed = 0


def cameras():
    found = {}
    for name in glob.glob("/sys/class/video4linux/video*/name"):
        text = open(name).read().strip()
        if text in ("Front Camera", "Back Camera"):
            found[text.split()[0].lower()] = "/dev/" + name.split("/")[-2]
    if len(found) < 2:
        sys.exit("both cameras are needed, found: %s. Run: miix-camera check" % (found or "none"))
    return dict(sorted(found.items(), reverse=True))


def check(text, good, detail=""):
    global failed
    failed += not good
    print("%-6s %s%s" % ("ok" if good else "FAILED", text, ": " + str(detail) if detail != "" else ""), flush=True)


class Stream:
    def __init__(self, dev, *options):
        self.count, self.text = 0, []
        self.run = subprocess.Popen(["v4l2-ctl", "-d", dev, *options, "--stream-mmap=4", "--stream-to=/dev/null", "--verbose"],
                                    stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.reader = threading.Thread(target=self.read, daemon=True)
        self.reader.start()

    def read(self):
        for line in self.run.stdout:
            if "cap dqbuf" in line:
                self.count += 1
            elif "returned -1" in line:
                self.text.append(line.strip())

    def rate(self, seconds=1.5):
        start = self.count
        time.sleep(seconds)
        return round((self.count - start) / seconds, 1)

    def starts(self, limit=4):
        end = time.time() + limit
        while self.count < 5 and time.time() < end and self.run.poll() is None:
            time.sleep(0.05)
        return self.count >= 5

    def stop(self, how=signal.SIGINT):
        self.run.send_signal(how)
        try:
            self.run.wait(6)
        except subprocess.TimeoutExpired:
            self.run.kill()
            self.run.wait()
        time.sleep(0.2)


def formats(dev):
    run = subprocess.run(["v4l2-ctl", "-d", dev, "--list-formats-ext"], capture_output=True, text=True, timeout=10)
    return run.stdout


def size(name):
    return "--set-fmt-video=width=%d,height=%d,pixelformat=NV12" % name


cams = cameras()
idle = {name: formats(dev) for name, dev in cams.items()}
check("the cameras list formats while idle", all("Size" in x for x in idle.values()), {k: v.count("Size") for k, v in idle.items()})

for name, other in (("front", "back"), ("back", "front")):
    dev, dev2 = cams[name], cams[other]
    s = Stream(dev, size((1280, 720)))
    check("%s starts" % name, s.starts(), s.text or "")
    alone = s.rate()
    check("format lists stay the same while %s runs" % name, all(formats(d) == idle[n] for n, d in cams.items()))
    for n, d in ((name, dev), (other, dev2)):
        second = Stream(d, size((640, 480)))
        refused = not second.starts(2)
        second.stop()
        check("a second program cannot start %s while %s runs" % (n, name), refused, second.text[:1])
    stop = time.time() + 3
    opened = 0
    start, begun = s.count, time.time()
    while time.time() < stop:
        for d in (dev, dev2):
            os.close(os.open(d, os.O_RDWR | os.O_NONBLOCK))
            opened += 1
    rate = round((s.count - start) / (time.time() - begun), 1)
    check("%s keeps its rate during %d opens" % (name, opened), rate > alone * 0.85, "%s before, %s during" % (alone, rate))
    held = os.open(dev, os.O_RDWR | os.O_NONBLOCK)
    s.stop()
    t = Stream(dev2)
    check("%s starts after %s ended, with %s still open elsewhere" % (other, name, name), t.starts(), t.text or t.rate())
    os.close(held)
    check("%s goes on after that program closed" % other, t.rate() > 5)
    held = os.open(dev, os.O_RDWR | os.O_NONBLOCK)
    t.stop(signal.SIGKILL)
    t = Stream(dev, size((640, 480)))
    check("%s starts after the program using %s was killed" % (name, other), t.starts(), t.text or t.rate())
    t.stop()
    os.close(held)

for n in range(6):
    name = list(cams)[n % 2]
    s = Stream(cams[name], size(((1280, 720), (640, 480), (640, 480))[n % 3]))
    if not s.starts():
        check("quick change %d, %s" % (n + 1, name), False, s.text)
    s.stop()
else:
    print("6 quick changes between the cameras done")
time.sleep(1)
print("result: %s" % ("%d checks failed" % failed if failed else "all checks passed"))
sys.exit(1 if failed else 0)
