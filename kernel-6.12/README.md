# Camera drivers for Linux 6.12

For Debian 13 "trixie" and LMDE 7. `patches/miixcam-6.12.patch` changes the sources in `../src` to the interfaces of Linux 6.12. dkms applies it before it builds, so fixes in `../src` also reach 6.12.

```bash
sudo apt install dkms linux-headers-amd64
```

```bash
sudo ./install.sh
```

Then restart the tablet. dkms rebuilds the drivers after kernel updates. The command `miix-camera` is not installed. Removal: `sudo ./install.sh remove`, then restart.

After changes in `../src`, check that the patch still applies: `patch -p1 --dry-run -d ../src < patches/miixcam-6.12.patch`

## Tested

2026-12-26, Saphir WinPad 10.1 FHD (Atom Z3735F, HM2056 and OV5648), LMDE 7, kernels 6.12.48+deb13-amd64 and 6.12.122+deb13-amd64: both cameras deliver pictures at 1280x720 and 640x480, also after suspend. Not tested on the Miix 300.
