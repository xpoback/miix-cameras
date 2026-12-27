#!/bin/sh
# Usage: sudo ./install.sh          builds and installs the drivers for every installed 6.12 kernel
#        sudo ./install.sh remove   removes them
set -e
cd "$(dirname "$0")"
[ "$(id -u)" = 0 ] || { echo 'run: sudo ./install.sh' >&2; exit 1; }
PATH=$PATH:/usr/sbin:/sbin
name=miixcam version=$(sed -n 's/^PACKAGE_VERSION="\(.*\)"/\1/p' dkms.conf)
firmware=/lib/firmware/updates/intel/ipu/shisp_2400b0_v21.bin
command -v dkms >/dev/null || { echo 'needs dkms: sudo apt install dkms linux-headers-amd64' >&2; exit 1; }
if [ "$1" != remove ]; then
	ls -d /lib/modules/6.12.*/build/ >/dev/null 2>&1 || { echo 'needs the headers of a 6.12 kernel: sudo apt install linux-headers-amd64' >&2; exit 1; }
fi
if [ -n "$(dkms status "$name/$version")" ]; then
	dkms remove "$name/$version" --all
fi
rm -rf "/usr/src/$name-$version"
if [ "$1" = remove ]; then
	rm -f "$firmware"
	echo 'removed, restart the tablet'
	exit
fi
cp -R ../src "/usr/src/$name-$version"
cp -R dkms.conf patches "/usr/src/$name-$version/"
install -D -m 644 ../firmware/intel/ipu/shisp_2400b0_v21.bin "$firmware"
dkms add "$name/$version"
for build in /lib/modules/6.12.*/build/; do
	kernel=${build%/build/}; kernel=${kernel##*/}
	echo "Building the camera drivers for $kernel, about 5 minutes on the tablet"
	dkms install "$name/$version" -k "$kernel" --force
done
echo 'installed, restart the tablet'
