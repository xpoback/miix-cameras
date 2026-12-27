#!/bin/sh
# Usage: ./build-deb.sh   on Debian or Ubuntu; writes the package to dist/
# On another system: docker run --rm -v "$PWD":/w debian:12 /w/build-deb.sh
set -e
cd "$(dirname "$0")"
V=$(sed -n 's/^Version: //p' debian/control); grep -q "PACKAGE_VERSION=\"$V\"" src/dkms.conf || { echo "version differs in src/dkms.conf"; exit 1; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
D=$T/usr/share/doc/miix300-cameras; I=$T/usr/share/icons/hicolor/scalable/apps
mkdir -p "$T/DEBIAN" "$T/usr/src/miixcam-$V" "$T/lib/firmware/updates/intel/ipu" "$T/usr/bin" "$T/usr/share/applications" "$I" "$D" dist
cp -R src/. "$T/usr/src/miixcam-$V/"
# The kernel looks in "updates" first, so the file cannot collide with one from a Debian firmware package.
cp firmware/intel/ipu/shisp_2400b0_v21.bin "$T/lib/firmware/updates/intel/ipu/"
cp bin/miix-camera "$T/usr/bin/"; cp desktop/*.desktop "$T/usr/share/applications/"; cp desktop/*.svg "$I/"
cp README.md docs/*.md "$D/"; cp LICENSE "$D/copyright"; cp firmware/LICENSE.ivsc "$D/"
cp debian/control debian/postinst debian/prerm "$T/DEBIAN/"
find "$T" -type d -exec chmod 755 {} +; find "$T" -type f -exec chmod 644 {} +
chmod 755 "$T/usr/bin/miix-camera" "$T/DEBIAN/postinst" "$T/DEBIAN/prerm"
dpkg-deb --root-owner-group -b "$T" "dist/miix300-cameras_${V}_all.deb"
