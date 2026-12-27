# Camera drivers as a patch for Linux 6.18.71

`miixcam-6.18.71.patch` changes `i915`, `atomisp`, `ipu-bridge` and `ov5648` and adds `hm2056`. Here `i915` hands the camera processor and its interrupt to `atomisp`, so the helper module `intel-gfx-isp` and its timer are not needed.

A kernel built from this patch and `config-6.18.71-miixcam` ran on the tablet on 2026-12-25 with both cameras, sound, Wi-Fi and touch panel detected. The current versions of `atomisp_cmd.c`, `atomisp_ioctl.c` and `atomisp_subdev.c` are compiled, but not run on the tablet.

1. Get `linux-6.18.71.tar.xz` from <https://cdn.kernel.org/pub/linux/kernel/v6.x/> and unpack it.
2. In the unpacked folder: `patch -p1 < …/miixcam-6.18.71.patch`
3. `cp …/config-6.18.71-miixcam .config && make olddefconfig`
4. `make -j4 bindeb-pkg` builds Debian packages. This step was not tested, the tested kernel was packed by hand.
5. Copy `../firmware/intel` to `/lib/firmware/` on the tablet.

The configuration contains only the parts this tablet uses.

A start without cameras is possible: the sensor drivers can load before `atomisp`, `hm2056` then reports error -121. The fix is the line `MODULE_SOFTDEP(...)` at the end of `src/hm2056.c` and `src/ov5648.c`; with this kernel it has to name `i915` in place of `intel-gfx-isp`.
