# Touch display client (work in progress)

Firmware for an **ESP32-2432S028** "cheap yellow display" (2.8", 320 × 240, resistive
touch) that will act as a remote panel for the LED controllers. It talks to their REST API
over Wi-Fi only. The controller firmware in the parent folder is not changed by anything
here.

## Status

Only the bring-up test exists so far: `src/main.cpp` identifies the display controller,
shows a colour test pattern and runs a guided touch calibration. The panel client itself
is not written yet.

Results on the 2-USB revision (one micro-USB, one USB-C, CH340C serial chip):

| Item | Result |
|---|---|
| Display controller | ST7789 (ID register 04 reads 85 85 52) |
| Colour order / inversion | RGB, inversion **off** |
| Touch | XPT2046 on its own SPI bus; in landscape the raw axes are swapped (raw y follows screen x). The guided calibration finds this by itself and stores it in NVS. |

## Build and flash

From this folder, with the board on USB:

```sh
pio run -t upload --upload-port COM3
```

This board does not switch to its bootloader by itself over USB. Start the upload with
endless connection attempts, then put the board in flashing mode by hand: hold **BOOT**,
tap **RST**, keep holding BOOT about 5 s.

```powershell
$env:PLATFORMIO_UPLOAD_FLAGS = "--connect-attempts=0"
pio run -t upload --upload-port COM3
```

## Serial console (115200)

| Command | Effect |
|---|---|
| `id` | read the display controller ID again |
| `st` / `ili` | use the ST7789 or ILI9341 driver (saved, reboots) |
| `inv` | toggle colour inversion |
| `bgr` | toggle RGB / BGR order (saved, reboots) |
| `rot N` | rotation 0–3, then recalibrate |
| `cal` | run the touch calibration again |
| `draw` | redraw the test pattern |
