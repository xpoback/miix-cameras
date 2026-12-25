# How the drivers work

Both cameras end in the camera processor (ISP) of the Bay Trail chip. Linux has a driver for it, `atomisp`, which looks for a PCI device `8086:0f38`. On this tablet the firmware hides that device: the ISP is a part of the graphics device `00:02.0` (`8086:0f31`). The BIOS calls this mode "ISP PCI Device = B0D2F0".

| Missing without the PCI device | Replacement |
|---|---|
| Device to bind to | `intel-gfx-isp` creates the platform device `intel-gfx-isp` |
| Memory window | 4 MB at `0x90C00000`, from the ACPI device `\_SB.PCI0.GFX0.ISP0` |
| PCI configuration registers | IOSF sideband port `0x1C`, read `0x10`, write `0x11`, same offsets as in PCI (`atomisp_config.c`) |
| Interrupt | The line belongs to the graphics driver `i915`. A timer in `intel-gfx-isp` calls the interrupt handler every 1 ms while a camera is open (`poll_us`). `atomisp_isr` returns early when nothing happened |
| Power | `intel-gfx-isp` keeps the graphics device awake while a camera is open |

## Modules

| Module | Task |
|---|---|
| `intel-gfx-isp` | See above. Has no unload function, because `ipu-bridge` ties its description of the cameras to this device until shutdown |
| `ipu-bridge` | Describes the two sensors to the drivers. Never unload it |
| `atomisp`, `atomisp_gmin_platform` | ISP driver |
| `ov5648`, `hm2056` | Sensors. They load after `atomisp` (`MODULE_SOFTDEP`), which sets the sensor clock |
| `v4l2-cci` | Register access for `hm2056`. Linux 6.1 does not have it |

`src/include/miixcam-compat.h` maps names of newer kernels to Linux 6.1.

## Details that matter when porting

- `atomisp_csi2_bridge.c` maps the reset and powerdown pins itself, because Debian builds no `int3472` driver. The pin names are copied, since the table outlives the module.
- The sensors need a 16 pixel border: they run at 1936x1096, 1616x1216, 1296x736 and 656x496, programs get the standard sizes.
- The OV5648 sends no picture lines when its readout window is as wide as the output. Its clock is 19.2 MHz.
- The HM2056 takes single-byte register access only. `0x0101=1` applies the exposure limits, `0x0100=1` applies exposure and gain.
- The sensor gets power after the ISP receiver is ready.
- ISP false color reduction has to stay off, the colors are weak otherwise.
- Linux 6.1 holds the queue lock while a program waits for a picture, so `atomisp_vb2_ops` needs `vb2_ops_wait_prepare` and `vb2_ops_wait_finish`.

## Dangerous

- Reading the ISP addresses `0x8A000` or `0x8B000` through `/dev/mem` freezes the tablet.
- Switching the ISP off through the power unit without first closing the camera ports (register `0xE8`) freezes the graphics.

## Not tested

Sleep and wake-up, recordings longer than some minutes, video call websites, autofocus of the back camera (focus motor DW9714, not used).
