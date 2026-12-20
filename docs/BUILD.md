# Build, flash and test

## Prebuilt binaries (no compiling)

Each [GitHub release](https://github.com/duceppemo/meanwell-led-controller/releases)
has ready-made files for the XIAO ESP32-C3 and XIAO ESP32-S3 controllers and the touch panel:

| File | What it is | How to use it |
|---|---|---|
| `…-xiao-c3-factory.bin`, `…-xiao-s3-factory.bin` | controller: bootloader, partition table and firmware in one image | first flash over USB, at offset **0x0** |
| `…-xiao-c3-webui-littlefs.bin`, `…-xiao-s3-webui-littlefs.bin` | controller web UI | after the first flash: upload it on the page the controller shows, or flash at **0x3D0000** |
| `…-xiao-c3-firmware.bin`, `…-xiao-s3-firmware.bin` | controller firmware only | updates: System → Firmware update in the web UI |
| `led-panel-…-cyd-factory.bin` | touch panel, full image | first flash over USB, at offset **0x0** |
| `led-panel-…-cyd-firmware.bin` | touch panel firmware only | updates over Wi-Fi (see [DISPLAY.md](DISPLAY.md)) |

The easiest way to flash a factory image without installing anything is Espressif's
browser flasher, [ESP Tool](https://espressif.github.io/esptool-js/) (Chrome or Edge):
connect, add the file at offset 0x0, then *Program*. With Python's `esptool`:

```sh
esptool --chip esp32c3 write-flash 0x0 meanwell-led-controller-0.3.7-xiao-c3-factory.bin
esptool --chip esp32c3 write-flash 0x3D0000 meanwell-led-controller-0.3.7-xiao-c3-webui-littlefs.bin
esptool --chip esp32s3 write-flash 0x0 meanwell-led-controller-0.3.7-xiao-s3-factory.bin
esptool --chip esp32s3 write-flash 0x3D0000 meanwell-led-controller-0.3.7-xiao-s3-webui-littlefs.bin
esptool --chip esp32 write-flash 0x0 led-panel-0.3.10-cyd-factory.bin
```

A XIAO that does not show up on USB goes into download mode by holding **BOOT** while you
plug it in. Some touch panels need BOOT held while you tap RST (see
[DISPLAY.md](DISPLAY.md)). Then set the controller up as in [WEB_UI.md](WEB_UI.md).

The XIAO ESP32-S3 files are published from 0.3.5 on; see
[Flashing a XIAO ESP32-S3](#flashing-a-xiao-esp32-s3). The binaries for other boards
(classic ESP32, C3 DevKit, S3 DevKit) are not published: build them as below.

## Toolchain

- [PlatformIO](https://platformio.org/) Core 6.x (CLI or the VS Code extension).
- Platform: [pioarduino/platform-espressif32](https://github.com/pioarduino/platform-espressif32)
  release 55.03.31x (Arduino-ESP32 core 3.3.x), pinned by URL in `platformio.ini`.
  The upstream `platformio/espressif32` platform is stuck on core 2.x and will not build
  this project (it uses the core 3 LEDC API `ledcAttach` / `ledcOutputInvert`).
- Libraries are fetched automatically: ESP32Async/ESPAsyncWebServer + AsyncTCP,
  ArduinoJson 7, OneWire, DallasTemperature, and NimBLE-Arduino 2.x for the BLE env.

## Environments

| env | board | notes |
|---|---|---|
| `esp32dev` (default) | classic ESP32 WROOM-32 | 8 channels |
| `esp32dev-ble` | same | adds NimBLE Wi-Fi provisioning (+250 KB flash) |
| `xiao-c3` | Seeed Studio XIAO ESP32-C3 | one board per driver: 1 channel enabled by default, 3 available, Invert ticked by default, knob on D2–D4, USB CDC console |
| `xiao-s3` | Seeed Studio XIAO ESP32-S3 | drop-in for the XIAO C3: same D-pins, same defaults; orange user LED blinks the Wi-Fi state |
| `esp32-c3` | ESP32-C3 DevKitM-1 | 6 channels, USB CDC console |
| `esp32-s3` | ESP32-S3 DevKitC-1 | 8 channels, USB CDC console |

```sh
pio run                              # build default env
pio run -e esp32-c3                  # build another env
pio run -t upload                    # flash firmware over USB (default env)
pio run -t uploadfs                  # flash the web UI (data/ -> LittleFS)
pio run -e xiao-c3 -t upload         # any other board: add -e <env> to every command
pio run -e xiao-c3 -t uploadfs
pio run -t buildfs                   # only build littlefs.bin
pio device monitor                   # 115200 baud, exception decoder enabled
```

Both `upload` and `uploadfs` are needed on a fresh board: the firmware serves the UI from
the LittleFS partition. Without it the root URL shows a hint page and the API still works.
Settings, schedules and Wi-Fi credentials are kept in NVS, so `uploadfs` never erases
them.

**Updating a board that runs firmware from before 2026-12:** flash the firmware first and
let it boot once before uploading the web UI. That first boot moves the settings from
LittleFS into NVS; uploading the UI first would overwrite them before they are moved.

### Flashing a XIAO ESP32-S3

The XIAO ESP32-S3 fits the same perfboard, PCB and enclosure as the XIAO C3. The firmware
keeps every function on the same D-pin, so nothing is rewired: channels D1/D5/D10, knob
D2/D3/D4, SHT31-D on D6 (SDA) and D7 (SCL). Only the GPIO numbers behind them differ (see
the pin map in [HARDWARE.md](HARDWARE.md#default-pin-maps)).

1. Screw the u.FL antenna that comes with the board onto its connector. Without it Wi-Fi
   barely reaches across a room.
2. Plug the board into USB with a data cable. It shows up as a serial port (USB VID 303A).
   On Windows, `pio device list` shows it as "USB Serial Device (COMx)".
3. Flash the firmware, then the web UI:

   ```sh
   pio run -e xiao-s3 -t upload   --upload-port COMx   # /dev/ttyACM0 on Linux
   pio run -e xiao-s3 -t uploadfs --upload-port COMx
   ```

4. If the upload cannot connect, put the board in download mode by hand: hold **B** (BOOT),
   press and release **R** (RESET), then release B and run the upload again. Unplugging the
   board and plugging it back in while holding B also works. After a download-mode flash,
   press R once to start the new firmware.
5. Open the serial console with `pio device monitor -e xiao-s3` and set the controller up
   as in [WEB_UI.md](WEB_UI.md). The orange LED blinks fast while the setup network
   `LEDctrl-xxxx` is up, slowly while it joins your Wi-Fi, and flashes briefly every
   3 s once connected.

Later updates go over Wi-Fi as for any board: System → Firmware update with
`.pio/build/xiao-s3/firmware.bin`, or `pio run -e xiao-s3 -t upload --upload-port
ledctrl-xxxx.local`.

To flash without PlatformIO, build once and use the files in `.pio/build/xiao-s3/`:

```sh
esptool --chip esp32s3 write-flash 0x0 firmware.factory.bin
esptool --chip esp32s3 write-flash 0x3D0000 littlefs.bin
```

The S3 has 8 MB of flash, but the build uses the same 4 MB partition table as the C3, so
the web UI goes to the same offset and the two boards behave alike.

**Backups from a XIAO C3:** backups record the board they come from, and a restore from a
different board keeps this board's pins and takes everything else. Older backups (before
0.3.6) carry no board, so their GPIO numbers are copied: on an S3 they are different
D-pins (GPIO 21, the C3's SDA, is the S3's LED). After restoring one of those, check the
pins in Settings → Channels, Knob and Sensors.

### Windows note

The RISC-V toolchain installer used by the `xiao-c3` and `esp32-c3` envs refuses to run from Git Bash /
MSYS ("MSys/Mingw is not supported"). Run PlatformIO from PowerShell, cmd or the VS Code
PlatformIO toolbar for that target. The Xtensa targets build from any shell.

## Over-the-air updates

- **Browser:** System → Firmware update. Upload `.pio/build/<env>/firmware.bin` as
  *Firmware* or `.pio/build/<env>/littlefs.bin` as *Web UI filesystem*. The device reboots
  when the upload completes.
- **PlatformIO (ArduinoOTA, port 3232):**
  `pio run -e <env> -t upload --upload-port ledctrl-xxxx.local` (or the IP). Only available once the
  controller is on your Wi-Fi.

Both OTA paths are unauthenticated; see the Security section of
[WEB_UI.md](WEB_UI.md).

## Touch panel firmware

The panel (ESP32-2432S028R "cheap yellow display") is a separate PlatformIO project in
`display/`, with the same platform. Details and the first-flash button sequence are in
[display/README.md](../display/README.md).

```sh
pio run -d display -e cyd                                   # build
pio run -d display -e cyd -t upload --upload-port COM3      # first flash over USB
pio run -d display -e cyd-ota -t upload --upload-port <IP>  # later, over Wi-Fi
```

## Release binaries

Both `platformio.ini` files run `scripts/strip_paths.py` before compiling. It rewrites
the build machine's folders in `__FILE__` (used by asserts and log messages) to `.`,
`~/.platformio` and `~`, so a published binary carries no user name or local path.

To publish a release:

1. Bump `FW_VERSION` (`platformio.ini`) and / or `PANEL_VERSION` (`display/platformio.ini`),
   and add the changes to [CHANGELOG.md](../CHANGELOG.md).
2. Build: `pio run -e xiao-c3 -e xiao-s3`, `pio run -e xiao-c3 -e xiao-s3 -t buildfs`,
   `pio run -d display -e cyd`.
3. Check the binaries for personal strings, for example
   `strings firmware.bin | grep -i <your user name>`: nothing should match.
4. Attach `firmware.factory.bin`, `firmware.bin` and `littlefs.bin` from
   `.pio/build/xiao-c3/` and `.pio/build/xiao-s3/`, and `firmware.factory.bin` and `firmware.bin` from
   `display/.pio/build/cyd/`, renamed as in the table above, and a `SHA256SUMS.txt` of
   all of them (`sha256sum *.bin > SHA256SUMS.txt`).

## Versioning

`FW_VERSION` is set in `platformio.ini` (`build_flags`) and reported by `/api/status`
and the System tab; the panel's `PANEL_VERSION` is in `display/platformio.ini` and shown on
its settings screen. Bump them before publishing a release binary.

## Tests

The compile check for every target is

```sh
pio run -e esp32dev -e esp32dev-ble -e xiao-c3 -e xiao-s3 -e esp32-c3 -e esp32-s3
```

(from PowerShell on Windows, see the note above).

The web UI's pure helpers (schedule interpolation, time formatting, HTML escaping) are
unit-tested with Node.js only, no npm packages:

```sh
node test/ui/helpers.test.js
```

The test also runs `node --check` on `data/www/app.js`. The interpolation cases mirror
`scheduleLevelAt()` in `src/Schedule.cpp` so the graph in the browser matches what the
firmware outputs.

The engine's channel logic (sync, the off switches, manual levels, the knob) has a test that runs
the real `src/Engine.cpp` on a PC, with stand-ins for the hardware. It needs a C++17 compiler and the
ArduinoJson library, which any firmware build downloads. The command is at the top of
[test/engine/engine_test.cpp](../test/engine/engine_test.cpp).
