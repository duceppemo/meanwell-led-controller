# Touch display client

Technical notes for the panel firmware. For installing and using the panel, see
[docs/DISPLAY.md](../docs/DISPLAY.md).

Firmware for an **ESP32-2432S028** "cheap yellow display" (2.8", 320 × 240, resistive
touch) that works as a remote panel for the LED controllers. It is a passive client of
their REST API over Wi-Fi: nothing in the controller firmware is changed for it, and one
panel can drive every controller on the network.

## What it does

- **First boot:** a touch calibration (tap 4 crosses, one at a time; each waits 20 s,
  3 tries; it stops at the first cross nobody taps), then Wi-Fi setup. Wi-Fi and the setup
  network keep running during calibration, so a faulty touch panel cannot stop them.
- **Wi-Fi setup:** with no saved network the panel opens an access point named
  `LEDpanel-xxxx`, protected by a 10-character password shown on the screen (lower-case
  letters and digits, without look-alikes such as 0/o or 1/l). Join it with a
  phone; the setup page opens (or browse to `http://192.168.4.1`), pick the network, enter
  the password, save. Later, hold **BOOT** for 5 s or tap *Settings → Wi-Fi setup* twice.
  *Cancel* (or 10 min without anyone connected, 30 min at most) goes back to the saved network.
- **Finds the controllers** by mDNS (`_http._tcp`) and keeps the ones whose
  `/api/status` looks like a controller. It remembers them, so they come back at once
  after a restart, and follows a controller to a new IP address by its MAC address
  (by its hostname until the MAC is learnt from its first answer).
  *Search again* repeats the search, *Forget offline* drops the ones that do not answer.
- **Dashboard** for one controller at a time, `<` / `>` to switch:
  - mode (Auto with the active profile, Manual with the knob note, Off with the time
    left) and the controller's clock and temperature;
  - one bar per enabled channel (output, with the target marker), up to three, in the
    web UI's channel colours; in Manual, drag a bar's white knob to set that channel (a
    press elsewhere on the bar does not change the level);
  - with several enabled channels (controller 0.3.7 or later), a tap on a channel's row opens its
    own screen: switch it on or off, sync it, sync or unsync all;
  - master slider, sent when you let go (the controller saves master to flash);
  - **Auto**, **Manual** (starts from the current level, like the web UI, and returns to
    Auto after the controller's knob *Back to Auto after* time, like the knob), **Off** and
    **30 min off** (timed pause, back to Auto by itself).
- **Settings:** panel name and firmware, Wi-Fi and IP, controllers known / answering,
  search again, calibrate touch (keeps the old calibration if the new one fails), forget
  offline, Wi-Fi setup, and the **Touch: …** pressure button (Extra light 120, Light 250, Medium 400,
  Firm 650, Extra firm 1000; the label shows the level in use, a tap moves to the next).
  The panel reads the XPT2046 directly for its pressure, z = Z1 + 4095 − Z2, as the
  Arduino XPT2046_Touchscreen library does; LovyanGFX does not drive the touch chip. The
  settings screen shows the pressure of the last touch to help choose a level.
- The backlight dims after 1 minute without touch and turns off after 5; the next touch
  only wakes it.

Schedules, effects, controller settings, backups and controller updates stay in the
controllers' web UI.

## Hardware notes

| Item | Result |
|---|---|
| Display controller | ST7789 or ILI9341, on the same pins. `CydDisplay::begin()` (`src/Board.h`) reads register 04: the first byte is 85 on the ST7789 and 00 on the ILI9341. Colour inversion is **off** on both boards tested. `lcd` on the serial console shows the result; `lcd st7789`, `lcd ili9341`, `lcd invert` and `lcd auto` override it (saved in NVS). |
| Touch | XPT2046 on its own SPI bus; in landscape the raw axes are swapped. The guided calibration (4 crosses, one at a time) finds this and stores it in NVS. |
| USB | CH340C. The ST7789 board tested does **not** enter the bootloader by itself (see below); the ILI9341 one does. |

## Build and flash

The first flash is over USB. Some boards do not switch to the bootloader by themselves, so
start the upload with endless connection attempts, then hold **BOOT**, tap **RST**, and
keep holding BOOT about 5 s:

```powershell
$env:PLATFORMIO_UPLOAD_FLAGS = "--connect-attempts=0"
pio run -e cyd -t upload --upload-port COM3
```

After that, update over Wi-Fi, no buttons:

```sh
pio run -e cyd-ota -t upload --upload-port <panel IP>
```

**Optional update password.** With none set (the default), anyone on the network can
update the panel. To require one, set it on the panel's Wi-Fi setup page (*Update
password*), or over USB on its serial console with `otapass <password>` (`otapass` alone
removes it). The panel restarts after a change, because the update service only reads the
password when it starts. Then put the same password in the `PANEL_OTA_PASS` environment variable
before uploading, for example in PowerShell:

```powershell
$env:PANEL_OTA_PASS = "your password"
pio run -e cyd-ota -t upload --upload-port <panel IP>
```

The partition table is `min_spiffs.csv` (two 1.9 MB app slots), the same as the
controllers.

**Screenshots.** The images in `docs/DISPLAY.md` come from the `cyd-shot-ota` build
(`src/Shot.cpp`). It reads the screen back from its controller chip and serves it at
`http://<panel IP>:8080/screen.bmp`, and `/tap?x=&y=` presses the screen at a point
(320 × 240 coordinates). It shows `HomeWiFi` and `192.168.1.50` instead of the real
network name and IP, made-up `192.168.1.x` addresses for the controllers, and `xxxx` in
place of the board IDs in `LEDpanel-xxxx` and `ledctrl-xxxx`. A small red corner at the top
right of every screen marks this build: its server has no password, so flash `cyd-ota`
back afterwards.

## Code

| File | Role |
|---|---|
| `src/Board.h` | pins, screen detection and configuration, colour helper |
| `src/Touch.*` | guided calibration, raw to screen mapping; a touch counts after 60 ms and its position is the median of settled readings, leaving out the skewed press and lift edges |
| `src/Net.*` | Wi-Fi, setup portal, mDNS discovery, API polling and commands on their own task, OTA |
| `src/Ui.*` | screens, redraw-on-change, touch actions, backlight |
| `src/main.cpp` | setup, loop, BOOT button, serial console (`cal`, `wifi`, `lcd`, `otapass`) |
| `src/Shot.cpp` | screenshot server, only in the `cyd-shot-ota` build |

API use: `GET /api/status` every 1.5 s for the shown controller, and the others every 5 s
each (one that does not answer is asked less and less often, down to once a minute);
`GET /api/config` for the shown controller once a minute (5 s after a failed read), for
its knob *Back to Auto after* time (`knob.timeoutMin`) and its `units`; `POST /api/mode`
(channel drags at most 4 per second) and `POST /api/master` (on release) with JSON bodies
and an `X-Requested-With` header, always addressed by IP. Each controller has its own
command slot, so switching controllers never redirects or drops a command. Manual waits
until that controller's `/api/config` has been read, so it always carries the right
auto-return time; it is dropped after 8 s if the settings cannot be read. Controllers are
told apart by MAC address (`wifi.mac` in `/api/status`, saved with the list; by hostname
until it is known): when the router gives one controller's address to another, the panel
keeps them apart, two boards that share a hostname stay two entries, and entries that turn
out to be one controller merge, keeping its settings and waiting commands. A controller not
heard from for 2 s is polled before a command goes to its address, so the command never
reaches another controller. A command that does not get through (no answer, dropped Manual,
error from the controller) shows for 5 s in red where the clock is, only while that
controller is on screen. Discovery runs in the background, so a search never delays a tap,
and devices that answer but are not controllers (any reply other than a controller's
status, a 404 too) are not asked again for an hour.

Updates over Wi-Fi have no password unless one is set (see *Optional update password*
above); without one, keep the panel on a trusted network.
