# Lenovo Miix 300-10IBY camera drivers for Linux

Linux drivers for both built-in cameras of the Lenovo Miix 300-10IBY tablet (type 80NR, Intel Atom Z3735F, Bay Trail). They run on Debian 12 with its own 6.1 kernel. A kernel rebuild is not required.

## Symptoms without these drivers

- No program finds a webcam, and there is no `/dev/video0`.
- `lspci -nn` does not list the camera processor `8086:0f38`, so the `atomisp` driver has nothing to bind to.
- The ACPI tables name the sensors `INT5648` (OmniVision OV5648) and `HIMX2056` (Himax HM2056).

The tablet's firmware hides the camera processor inside the graphics device. These drivers access it there, see [How the drivers work](docs/how-it-works.md).

## Supported hardware

The drivers are tested on the Miix 300-10IBY. They are also reported to run on the Saphir WinPad 10.1 FHD ([issue 1](https://github.com/xpoback/miix-cameras/issues/1)). Other tablets with the Atom Z3735F or Z3735G can have the same hidden camera processor, and the access method (`src/intel-gfx-isp.c`) may apply there as well. Sensors, pins and power supplies differ between models.

| Camera | Sensor | Device | Sizes, pictures per second |
|---|---|---|---|
| Front | Himax HM2056, 2 megapixels | "Front Camera", usually `/dev/video0` | 1600x1200 at 14, 1280x720 at 25, 640x480 at 30 |
| Back | OmniVision OV5648, 5 megapixels | "Back Camera", usually `/dev/video1` | 1920x1080 and 1600x1200 at 15, 1280x720 and 640x480 at 29 |

Tested on 2026-12-25 with Debian 12.15 and kernel 6.1.0-59-amd64, also in Firefox.

## Installation

Requirements: Debian 12 on the tablet and an internet connection. Copy this folder to the tablet, open a terminal in it and run:

```bash
./build-deb.sh
```

```bash
sudo apt install ./dist/miix300-cameras_1.3_all.deb
```

This also installs the compiler and the kernel headers from Debian (about 50 MB) and builds the drivers, which takes about 5 minutes. Then restart the tablet and check:

```bash
miix-camera check
```

Every line should begin with `ok`. A line with `PROBLEM` contains the solution.

After kernel updates of Debian 12, the drivers are rebuilt automatically.

## Usage

```bash
miix-camera show front
```

`miix-camera` alone lists all commands: `show`, `record`, `photo`, `rate`, `check`. The start menu has "Front Camera" and "Back Camera". Other programs, such as Firefox, list the cameras by name.

One camera can run at a time. A second program can open the cameras and read their formats, but gets "Device or resource busy" when it changes settings or starts a camera.

## Setting up the tablet from scratch

1. The tablet's firmware is a 32-bit UEFI with a 64-bit processor. It starts `EFI/boot/bootia32.efi` only. Debian 12's 64-bit (amd64) images contain that file, and the installer chooses the matching boot program `grub-efi-ia32`. Use a USB stick in the keyboard's port.
2. Install **Debian 12 "bookworm"**. If it is no longer on the normal servers, take the installer from <https://cdimage.debian.org/cdimage/archive/> and set `http://archive.debian.org/debian` as the package source.
3. Turn Secure Boot off in the firmware settings. The kernel refuses these drivers otherwise, because they are not signed.
4. Packages for the rest of the hardware: `firmware-realtek` (Wi-Fi, Bluetooth), `firmware-intel-sound` (speakers), `iio-sensor-proxy` (rotation), from the sections `main` and `non-free-firmware`.
5. Continue with [Installation](#installation).

## Newer Debian versions and other distributions

The drivers in `src/` build for 6.1 kernels only. Options on a newer system:

- **Keep a 6.1 kernel.** Install Debian 12's packages `linux-image-6.1.0-…-amd64` and `linux-headers-6.1.0-…-amd64` beside the newer kernel and choose it in the start menu.
- **Linux 6.12 (Debian 13, LMDE 7).** `kernel-6.12/` builds the same drivers for these kernels. Tested on the Saphir WinPad 10.1 FHD only, see [kernel-6.12/README.md](kernel-6.12/README.md).
- **Port the drivers.** `kernel-6.18/` has the same work as a patch for Linux 6.18.71. It is the better start for newer kernels, see [kernel-6.18/README.md](kernel-6.18/README.md).

## Troubleshooting

| Symptom | Solution |
|---|---|
| General diagnosis | `miix-camera check`, then `sudo dmesg \| grep -iE "isp\|hm2056\|ov5648"` |
| The build failed | Read `/var/lib/dkms/miixcam/1.3/build/make.log`, repeat with `sudo dpkg-reconfigure miix300-cameras` |
| The tablet does not start with the drivers | Press `e` in the start menu, add `modprobe.blacklist=intel_gfx_isp` to the line that begins with `linux`, press F10 |
| "Device or resource busy" | Find the program that holds the camera: `sudo fuser -v /dev/video0 /dev/video1` |

Removal: `sudo apt remove miix300-cameras`, then restart.

## Related projects

- [lenovo-miix-300-linux](https://github.com/xpoback/lenovo-miix-300-linux): the guide, what works and what does not
- [miix-rotate](https://github.com/xpoback/miix-rotate): screen, touch and automatic rotation
- [miix-wifi](https://github.com/xpoback/miix-wifi): keeps the Wi-Fi connected

## Contents

| Folder | Content |
|---|---|
| `src/` | Driver sources, built by dkms under the name `miixcam` |
| `firmware/` | Firmware of the camera processor, from the linux-firmware collection |
| `bin/`, `desktop/` | The command `miix-camera`, the menu entries and their icons |
| `debian/`, `build-deb.sh`, `dist/` | Package scripts and the finished package |
| `docs/` | [How the drivers work](docs/how-it-works.md), [hardware facts](docs/hardware.md) |
| `tests/` | Test scripts, each with a usage line |
| `kernel-6.12/` | The same drivers for Linux 6.12, Debian 13 |
| `kernel-6.18/` | The same drivers as a patch for Linux 6.18.71 |

## Origin and license

GPL-2.0, see `LICENSE`. Each source file names its own variant.

- `atomisp`, `ov5648`, `ipu-bridge`, `v4l2-cci`: Linux 6.18.71, changed.
- `hm2056`: new. Its register settings come from the `hm2056` driver in Intel's Android kernels (GPL).
- `intel-gfx-isp`: new.
- The color matrices, the white balance line and some analog register values of the OV5648 come from the calibration and setting files of Lenovo's Windows camera driver.
- The firmware file is an unmodified binary by Intel from [linux-firmware](https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/), under the terms in `firmware/LICENSE.ivsc`. The GPL does not cover it.

## Support

This is a spare-time project, tested on one Lenovo Miix 300-10IBY with Debian 12. Small fixes are welcome as pull requests. Support for other devices or kernels cannot be promised, and answers may take a while. Forks are welcome.
