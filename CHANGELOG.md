# Changelog

The controller firmware and the touch panel firmware have their own version numbers.
Releases on GitHub carry both.

## Controller 0.3.7 · panel 0.3.10 (2026-12-19)

Three drivers on one controller, each on its own channel.

### Controller firmware 0.3.7

- New: an off switch per channel. It turns that driver off in every mode, survives a power cut, and
  leaves the other channels alone.
- New: sync. Synced channels share one schedule curve and one manual level, and keep their own
  minimum, maximum, gamma and effects. Both are on the Dashboard, per channel, with *Sync all*.
- New: `POST /api/channels`, and `sync` and `off` for each channel in `/api/status`.

### Touch panel 0.3.10

- New: tap a channel's row for its own screen: switch it on or off, sync it, or sync all. It needs
  controller 0.3.7 or later and more than one enabled channel.

### Hardware

- New, separate from the one-driver files: a [three-channel board](hardware/pcb-3ch/) and an
  [enclosure with three RJ12 jacks](hardware/enclosure-3ch/). Neither has been made yet. The
  one-driver board and enclosure are unchanged.

### Tests

- New: `test/engine` runs the real `src/Engine.cpp` on a PC.

## Controller 0.3.6 · panel 0.3.9 (2026-12-16)

Fixes from a second and a third review, mostly of changes made in 0.3.5.

### Controller firmware 0.3.6

- **Fixed:** at start-up, clashing saved pins were settled in favour of the built-in
  defaults, so a working 0.3.4 setup (for example a knob moved onto a channel's default
  pin) could be changed silently. Saved pins are now settled among themselves: knob, then
  sensors, then relay, then channels. A channel that loses is switched off and keeps its pin.
- **Fixed:** boards with acclimation ticked but never started dropped to the start level
  after updating to 0.3.5. Ticking *Enabled* now starts the count (at the first known time
  if the clock is not set yet), and the web UI shows "waiting for the clock".
- **Fixed:** an upload that stalled and was replaced could still write into the new one, and
  the abandoned-upload check could cancel an upload as it started.
- **Fixed:** while a phone stayed on the setup network, the board never retried the home
  network. It now retries after 15 minutes at the latest.
- A new firmware is kept once it has run more than 60 s with a network up for 15 s. It
  goes back to the previous version only if it crashes before that, or if no network comes
  up within 3 minutes; a weak link that keeps dropping no longer causes a rollback.
- Uploads: a dedicated lock between the upload and the clean-up of abandoned uploads; a
  late chunk after the 30 s clean-up gets 408; a web upload can no longer abort an
  ArduinoOTA (PlatformIO) update in progress.
- Restoring a backup with no Wi-Fi details keeps the current network. Backups record the
  board type, and a restore from a different board keeps this board's pins. So does a 0.3.5 backup,
  which has no board type, and on an S3 any older backup.
- Refused settings (a pin in use, a bad hostname) are shown after saving, and pins changed
  at start-up are shown on the System tab.
- The page keeps working under its name after a rename on the setup network.
- Acclimation values stored by 0.3.4's "Start now" before the clock was set count as
  finished, as they did then.
- `/api/sensors` answers 400 for a temperature outside −50…125 °C; a POST without a
  Content-Type gets 415. An empty profile list keeps the current schedules.

### Touch panel 0.3.9

- A command that cannot be delivered shows a short red message on the dashboard.
- Before sending to a controller it has not heard from for 2 s, the panel checks that the
  same controller still answers at that address.
- Fixed: an address skipped once could be skipped again for weeks (timer wraparound), and a
  failed settings read was retried twice in a row.
- A reply lost to low memory no longer marks a controller as "not a controller" for an hour;
  other devices that answer with an HTTP error are skipped for an hour again.
- Controllers are told apart by their MAC address, so a controller that gets a new address
  keeps one entry, and two boards with the same name stay separate.
- A "not sent" message only shows on the controller it is about.

### Hardware

- R5 is a ½ W part (Stackpole CFM12JT47R0), so a lasting short in the sensor cable is safe.
- The perfboard drawing marks the M10–M11 gap that must not be bridged.
- `gen_pcb.py` puts the last good KiCad files back when a check or an export fails, and
  replaces `fab/`, the STEP model and the renders only after every export succeeded.

### Documentation

- Corrections from the second review; panel screenshots retaken with board IDs masked
  (the screenshot build leaves its red corner marker out of the pictures).
- Sensor housing: an exploded render of the assembly (`render_exploded.png`), made by
  `gen_housing.py`.

## Controller 0.3.5 · panel 0.3.8 (2026-12-16)

Fixes from a review of the whole project.

### Controller firmware 0.3.5

- New build `xiao-s3` for the Seeed XIAO ESP32-S3, a drop-in for the XIAO C3: every
  function keeps its D-pin, and the board's orange LED shows the Wi-Fi state. Flashing
  steps are in [docs/BUILD.md](docs/BUILD.md#flashing-a-xiao-esp32-s3).
- **Fixed:** Reboot, Start access point, Factory reset and "Close the setup network now"
  did nothing in the web UI (they were sent as GET and answered "not found").
- **Fixed:** each lightning flash left the light near 100 % for seconds while it slewed
  back down; flashes are now short again.
- **Fixed:** the thermal protection fields could block saving in °F.
- **Fixed:** changing the hostname (or restoring another board's backup) locked the page
  out with "unknown host"; the old name now works until the next reboot. Hostnames are
  checked: 1–31 letters, digits or `-`.
- **Fixed:** a channel, relay or sensor set on the BOOT button's pin made the board start
  its access point and then factory-reset itself. That pin, the status LED's pin and pins
  already used by another function are now refused.
- Thermal protection uses the hottest valid reading when an SHT31-D and a DS18B20 are both
  fitted, and ignores the DS18B20's 85 °C power-on value.
- Acclimation started before the clock is set now waits for the clock instead of being
  skipped.
- A channel's maximum can no longer be set below its minimum.
- A firmware update that never brings up Wi-Fi or the setup network rolls back to the
  previous version.
- While the setup network is up, the board stops scanning for the home network between
  retries, so phones stay connected during setup. Pages opened under another site's name
  on the setup network go to the setup page.
- Uploads: a second upload no longer breaks one in progress, and a firmware file uploaded
  as the web UI is refused.
- Restoring a backup with other Wi-Fi details joins that network; an empty profile list
  falls back to the default profiles.
- The API answers 415 instead of 404 when a POST's Content-Type is not exactly
  `application/json`.
- BLE build: Wi-Fi details are only accepted while the board has no network saved or its
  setup network is up.

### Touch panel 0.3.8

- Commands are kept per controller: switching controllers can no longer drop a command
  that was still waiting to be sent.
- Controllers are told apart by hostname, so a router that swaps two controllers' IPs no
  longer mixes up their settings.
- Manual waits until the controller's "Back to Auto after" setting has been read, so it is
  never sent without it.
- Device discovery runs in the background and offline controllers are polled less often,
  so taps reach the controller without delay.
- Replies are capped at 16 KB, and other devices on the network are probed less often.
- The clock shows `--:--` while the controller's clock is not set.
- The setup network's password is longer (10 characters) and generated with the radio on.
- Changing the OTA password restarts the panel so it takes effect.
- Screenshot build: controller IPs and board IDs are masked too, and a red corner marks
  the build on screen.

### Hardware

- Controller PCB (hardware/pcb, not fabricated yet), enclosure v10 (hardware/enclosure)
  and a printable SHT31-D housing (hardware/sensor-housing).
- R4, 4.7 kΩ: pull-up on SCL, so both I2C lines have one over the 1 m TRRS cable.
- R5, 47 Ω: in series with the 3.3 V feed to the probe jack, so plugging the jack in or a
  crushed cable no longer resets the controller.
- R3 now stands upright next to R4 and R5, and the probe-jack keep-out reaches 15.5 mm, on
  the PCB and the perfboard alike.
- `gen_pcb.py` only exports the Gerbers when ERC and DRC are clean. `gen_enclosure.py` has a
  jack table (`JACK = "PJ-392"` for the 6 mm jacks), fails when the board model is missing,
  and the knob hole is 7.3 mm.
- The pin-map drawing includes the XIAO ESP32-S3.

### Documentation

- Corrected statements left over from the SHT31-D and Wi-Fi changes, the 10 V pull-up
  advice, and the KiCad library notice. Added what has been tested on hardware so far.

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
