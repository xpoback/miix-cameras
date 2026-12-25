#!/bin/sh
# Usage: sh sizes-test.sh [FRAMES] ["INPUT WxH" ...]   on the tablet; captures each size and prints frame count and rate
N=${1:-15}; [ $# -gt 0 ] && shift
[ $# -gt 0 ] || set -- "1 1920x1080" "1 1600x1200" "1 1280x720" "1 640x480" "0 1600x1200" "0 1280x720" "0 640x480"
for z; do
  i=${z% *}; s=${z#* }
  timeout -s INT 6 v4l2-ctl -d /dev/video$i --set-fmt-video=width=${s%x*},height=${s#*x},pixelformat=NV12 --stream-mmap=4 --stream-count=$N --stream-to=/dev/null --verbose </dev/null > /tmp/sizes.txt 2>&1
  echo "input $i $s: $(grep -c "cap dqbuf" /tmp/sizes.txt)/$N frames, got $(grep -m1 "Width/Height" /tmp/sizes.txt | grep -o "[0-9]*/[0-9]*$") $(grep "cap dqbuf" /tmp/sizes.txt | tail -1 | grep -o "fps: [0-9.]*")"
done
sudo dmesg | grep -v "translate\|report FPS\|supply\|AVDD\|staging\|detected\|part of the" | tail -5 | cut -c1-150
