#!/bin/sh
# Usage: sudo sh hw-check.sh > report.txt
# Lists the tablet's working hardware, one item per line, for comparing kernels.
echo "sound cards:"; sed -n 's/.*: \(.*\)/  \1/p' /proc/asound/cards
echo "sound devices:"; sed 's/^/  /' /proc/asound/pcm
echo "input devices:"; sed -n 's/^N: Name=/  /p' /proc/bus/input/devices | sort
echo "network:"; for n in /sys/class/net/*; do echo "  $(basename $n) $(cat $n/operstate)"; done
echo "bluetooth:"; ls /sys/class/bluetooth 2>/dev/null | sed 's/^/  /'
echo "power:"; for p in /sys/class/power_supply/*; do echo "  $(basename $p) $(cat $p/type) present=$(cat $p/present 2>/dev/null)"; done
echo "backlight:"; for b in /sys/class/backlight/*; do echo "  $(basename $b) max=$(cat $b/max_brightness)"; done
echo "screen:"; for c in /sys/class/drm/card*-*; do echo "  $(basename $c | sed 's/card[0-9]/card/') $(cat $c/status)"; done
echo "sensors:"; cat /sys/bus/iio/devices/*/name 2>/dev/null | sort | sed 's/^/  /'
echo "thermal:"; cat /sys/class/thermal/thermal_zone*/type 2>/dev/null | sort | sed 's/^/  /'
echo "storage:"; lsblk -dno NAME,TYPE,SIZE | sed 's/^/  /'
echo "rtc:"; cat /sys/class/rtc/rtc*/name | sed 's/^/  /'
echo "sleep states:"; sed 's/^/  /' /sys/power/state
echo "i2c drivers:"; for d in /sys/bus/i2c/devices/i2c-*:*; do echo "  $(basename $d) $(basename "$(readlink $d/driver 2>/dev/null)")"; done
echo "failed services:"; systemctl --failed --no-legend --plain | awk '{print "  "$1}'
