#!/bin/sh
# Usage: sh failure-test.sh   on the tablet; misuses the cameras and checks that they still work after each case
F=/dev/video0; V=/dev/video1; PATH=$PATH:/usr/sbin
good() { for i in 0 1; do n=$(timeout -s INT 5 v4l2-ctl -d /dev/video$i --set-fmt-video=width=1280,height=720,pixelformat=NV12 --stream-mmap=4 --stream-count=5 --stream-to=/dev/null --verbose </dev/null 2>&1 | grep -c "cap dqbuf"); printf " input%s:%s/5" $i $n; done; echo; }
printf "start:"; good
v4l2-ctl -d $V --set-fmt-video=width=1280,height=720,pixelformat=NV12 --stream-mmap=4 --stream-to=/dev/null </dev/null >/dev/null 2>&1 & P=$!
sleep 1
echo "second program while streaming: $(timeout 3 v4l2-ctl -d $V --stream-mmap=4 --stream-count=2 --stream-to=/dev/null 2>&1 </dev/null | grep -v '^$' | tail -1)"
echo "other camera while streaming: $(v4l2-ctl -d $F -i 0 2>&1 | grep -v '^$' | tail -1)"
echo "size change while streaming: $(v4l2-ctl -d $V --set-fmt-video=width=640,height=480 2>&1 | grep -v '^$' | tail -1)"
kill -9 $P; wait $P 2>/dev/null; printf "after killed program:"; good
echo "unknown input 5: $(v4l2-ctl -d $V -i 5 2>&1 | tail -1)"
for s in 1x1 5000x5000 1281x719; do v4l2-ctl -d $V --set-fmt-video=width=${s%x*},height=${s#*x},pixelformat=NV12 >/dev/null 2>&1; echo "size $s gives $(v4l2-ctl -d $V --get-fmt-video | grep Width | grep -o '[0-9]*/[0-9]*$')"; done
for f in YU12 YUYV RGBP; do n=$(timeout -s INT 5 v4l2-ctl -d $V --set-fmt-video=width=1280,height=720,pixelformat=$f --stream-mmap=4 --stream-count=5 --stream-to=/dev/null --verbose </dev/null 2>&1 | grep -c "cap dqbuf"); echo "format $f: $n/5"; done
for k in 1 2 3 4 5 6 7 8; do timeout -s KILL 0.4 v4l2-ctl -d /dev/video$((k % 2)) --stream-mmap=4 --stream-to=/dev/null </dev/null >/dev/null 2>&1; done
# A killed program keeps the camera for up to 0.3 s while it closes.
sleep 1; printf "after 8 abrupt stops:"; good
sudo rmmod atomisp ov5648 hm2056 && sudo modprobe -a hm2056 ov5648; sleep 1; printf "after driver reload:"; good
sudo dmesg | grep -v "supply\|AVDD\|staging\|detected\|part of the\|FPS" | tail -8 | cut -c1-150
