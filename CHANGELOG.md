# Changelog

The controller firmware and the touch panel firmware have their own version numbers.
Releases on GitHub carry both.

## Unreleased

## Controller 0.3.4 · panel 0.3.7 (2026-12-11)

### Controller firmware 0.3.4

- Version number only, to match the release; no change from 0.3.3.

### Touch panel 0.3.7

- Works on both versions of the ESP32-2432S028: the screen chip (ST7789 or ILI9341) is
  detected at start-up. Earlier versions only knew the ST7789, so boards with an ILI9341
  stayed white.
- Serial console: `lcd` shows the chip found; `lcd st7789`, `lcd ili9341`, `lcd invert`
  and `lcd auto` override it.

## Controller 0.3.3 · panel 0.3.6 (2026-12-10)

Controllers 0.3.2 and 0.3.3 were released together.

### Controller firmware 0.3.3

- **Units:** Settings → Units chooses a 12- or 24-hour clock and °C or °F. The web UI
  shows the clock, the schedule graph, the temperature and the thermal protection settings
  in them. The API and the stored settings stay in 24-hour time and °C. The time fields of
  the schedule editor keep the browser's own format.

### Touch panel 0.3.6

- The clock and temperature on the mode line follow the controller's units (12-hour shows
  as `6:30p`).

### Controller firmware 0.3.2

- Wi-Fi setup reports the result: after *Connect*, the page shows *Connected* with the
  controller's IP and `.local` address, or why it failed (wrong password, network not
  found). It used to show only a short "connecting" message.
- After a successful setup the access point closes 1 minute after the connection (it could
  stay up to 3 minutes), or at once with *Close the setup network now*, so the phone
  returns to the home network sooner.
- API: `/api/status` `wifi.state`, `wifi.reason`, `wifi.attempt`, `wifi.apClosesInS`;
  `POST /api/wifi` returns `attempt`; new `POST /api/wifi/apclose`.

## Controller 0.3.1 · panel 0.3.5 (2026-12-10)

### Controller firmware 0.3.1

- Version number only, to match the release; no change from 0.3.0.

### Touch panel 0.3.5

- The clock, temperature and humidity fit on the mode line; in 0.3.4 the humidity was cut
  off. The mode box is a little narrower to make room.
- Screenshots of the panel in [docs/DISPLAY.md](docs/DISPLAY.md), and a `cyd-shot-ota`
  build to take them.

## Controller 0.3.0 · panel 0.3.4 (2026-12-10)

First public release with binaries.

### Controller firmware 0.3.0

- **SHT31-D temperature and humidity sensor** on I2C, read every 10 s and found when
  plugged in later. Temperature comes from the SHT31-D, then a DS18B20, then a posted value.
  New settings: SDA / SCL pins (on the XIAO, D6 / D7 by default). The DS18B20 is now off by
  default on the XIAO, because D6 is the SHT31-D's SDA pin.
- `/api/status` reports `sensors.source`. The System tab shows which sensor the temperature
  comes from.
- Binaries no longer contain the build machine's folders.

### Touch panel 0.3.4

- Shows humidity next to the temperature.
- Manual set on the panel returns to Auto after the controller's knob *Back to Auto after*
  time (0.3.3).
- Optional password for updates over Wi-Fi (0.3.3).
- Fixes from a code review: calibration stops when nobody taps and keeps Wi-Fi running,
  sliders reach 0 and 100 %, controllers that changed IP are found again, and the setup
  network closes after 30 min (0.3.2).
- Shorter pressure line on the settings screen; the button reads *Touch: <level>* (0.3.1).

### Hardware and docs

- Perfboard layout for a 60 × 40 mm board that fits the printed enclosure (STEP in
  `hardware/enclosure/`), with an RJ12 keystone jack for the driver and a 3.5 mm TRRS jack
  for the SHT31-D.
- Bill of materials with Digi-Key and Amazon parts.
- Build guide covers the touch panel and the prebuilt binaries.
- MIT licence and community files.

## Earlier development (2026-10 to 2026-12)

Not released as binaries:

- **Controller 0.2.0:** settings in NVS, unique names per board, Invert on by default on the
  XIAO, and a reliable knob with diagnostics.
- **Touch panel 0.1 to 0.3.0:** the touch panel client for the ESP32-2432S028R, with five
  touch pressure levels and screen dimming.
- **Controller 0.1:** first version, with schedules and profiles, the web UI and JSON API,
  thermal protection, an optional relay, the XIAO ESP32-C3 target and the hardware docs.
