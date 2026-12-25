# Hardware facts: Lenovo Miix 300-10IBY (80NR)

| Part | Value |
|---|---|
| Processor | Intel Bay Trail, 64-bit, with 2 GB memory |
| Firmware | 32-bit UEFI, Secure Boot can be turned off |
| Graphics | `8086:0f31` at `00:02.0`, driver `i915` |
| Screen | `DSI-1`, 800x1280, mounted upright |
| Touch panel | `FTSC1000`, range 0 to 800 and 0 to 1280 |
| Keyboard | USB `258a:1015`, detachable, contact drops out easily |
| Wi-Fi, Bluetooth | `r8723bs`, `hci_uart` |
| Sound | `bytcr-rt5640` |
| Motion sensor | `SMO8500` |

## Cameras

| | Back | Front |
|---|---|---|
| Sensor | OmniVision OV5648 | Himax HM2056 |
| ACPI | `\_SB.I2C3.CAM1`, `INT5648` | `\_SB.I2C2.CAM2`, `HIMX2056` |
| I2C address | 0x36 | 0x24, on bus 1, chip ID 0x2056 |
| Data lanes | 2, port 1 | 1, port 0 |
| Clock | 0, 19.2 MHz | 1, 19.2 MHz |
| Pins (`GPO1`) | 0x11, 0x15 | 0x12, 0x16 |
| Power | P28P, P18P | P28P, P18P |
| Focus motor | DW9714 at 0x0C | none |

ISP: ISP2400, firmware `intel/ipu/shisp_2400b0_v21.bin`, version `irci_stable_candrpv_0415_20150423_1753`, SHA-256 `3847b95fb9f1f8352c595ba7394d55b33176751372baae17f89aa483ec02a21b`.

## HM2056 registers

| Register | Meaning |
|---|---|
| `0x0006` | Bit 0 turns the picture upside down, bit 1 mirrors it |
| `0x0380` | Bit 0 automatic exposure, bit 1 automatic white balance |
| `0x032D` to `0x0332` | White balance gains, 8.8 fixed point, read only |
| `0x038F`, `0x0390` | Exposure limit |
| `0x0540`, `0x0541` | Exposure step in lines |
