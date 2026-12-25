#!/bin/sh
# Usage: sh reload-test.sh [ROUNDS]   on the tablet; reloads the camera drivers and checks both cameras after each round
# Other modules are loaded in between, so that the drivers get a different place in memory.
PATH=$PATH:/usr/sbin; n=0; set -- "${1:-4}" xfs btrfs nfs f2fs ocfs2 cifs
N=$1; shift; HELD=
while [ $n -lt "$N" ]; do
	n=$((n+1)); OLD=$(sudo awk '$1=="atomisp"{print $6}' /proc/modules)
	sudo rmmod atomisp ov5648 hm2056 || exit 1
	[ $# -gt 0 ] && { sudo modprobe "$1" 2>/dev/null && HELD="$HELD $1"; shift; }
	sudo modprobe -a hm2056 ov5648; sleep 1
	NEW=$(sudo awk '$1=="atomisp"{print $6}' /proc/modules)
	printf "round %s, moved: %s, frames:" $n "$([ "$OLD" = "$NEW" ] && echo no || echo yes)"
	for d in 0 1; do printf " %s" "$(timeout -s INT 5 v4l2-ctl -d $d --stream-mmap=4 --stream-count=5 --stream-to=/dev/null --verbose 2>&1 | grep -c 'cap dqbuf')/5"; done; echo
done
for m in $HELD; do sudo modprobe -r "$m"; done
echo "kernel faults: $(sudo dmesg | grep -cE 'BUG|Call Trace')"
