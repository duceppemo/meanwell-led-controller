# Web UI, Wi-Fi setup and REST API

## First start

1. Power up. The controller opens an access point named **LEDctrl-xxxx** (on boards with
   a status LED, which the XIAO lacks, the LED blinks fast). Join it; the captive portal
   opens the UI (or browse to `http://192.168.4.1`).
2. **Settings → Wi-Fi → Scan**, pick your network, enter the password, **Connect**.
   The page then shows how it went, within about 20 s: either *Connected*, with the
   controller's IP address and its `http://ledctrl-xxxx.local` name (the same four
   characters as the access point name), or why it failed (wrong password, network not
   found) so you can try again. Each board gets its own name, so several controllers can
   share a network.
   After a successful connection the access point closes 1 minute later, or at once with
   *Close the setup network now*. Your phone then goes back to your home network: open the
   address shown. The IP always works; some Android phones do not find `.local` names.
   While connecting, the page may lose the controller for a few seconds: the access point
   moves to your network's channel, and the phone has to reconnect to it.
   The access point comes back automatically if the link is lost for more than 20 s, or
   when you hold the BOOT button for 5 s (or press *Start access point* on the System
   page); while the home network is up, that one closes again after 3 minutes. While the
   access point is up the board retries your network every 2 minutes, but waits while a
   phone is connected to the access point, for at most about 15 minutes.
3. **Settings → Time**: pick your timezone. NTP syncs automatically; without internet use
   *Set clock from this browser*.
4. **Settings → Channels**: number of channels, GPIO per channel, **Invert** when using an
   open-collector transistor (see [HARDWARE.md](HARDWARE.md); already ticked on the
   `xiao-c3` build), the driver's minimum % and an optional maximum.
5. **Schedule**: pick a profile, use the wizard or click on the graph to add points,
   **Save**, **Set active**. **Dashboard → Preview day** plays the curve in 60 s on the
   real fixture.

Hold BOOT for 15 s to factory-reset (erases config, schedules and Wi-Fi credentials).
Updating the web UI does not erase them: they are stored in NVS, not with the UI files.

**Boards set up with firmware from before 2026-12** keep their saved hostname (`ledctrl`)
and their saved Invert setting; the new defaults only apply to fresh or factory-reset
boards. Give each board its own hostname in Settings → Device, otherwise two of them clash
on `ledctrl.local`.

**Settings that take effect at the next reboot:** hostname (mDNS and OTA name), sensor
pins (I2C and 1-Wire) and knob pins. The UI labels say so next to each one.

## Several channels: sync and On / Off

With more than one active channel (for example the [three-channel board](../hardware/pcb-3ch/), one
driver per channel), each channel on the Dashboard has two buttons:

- **On / Off** switches that channel alone. Switched off, it stays off in every mode, through knob
  turns and power cuts, until you switch it on again. It then goes to the level it would have had.
  The other channels don't change.
- **Sync** makes the channel move together with the other synced ones: they share one curve in the
  Schedule and one level in Manual, where dragging one slider moves them all. Synced channels
  start from the curve and the level of the first one in the list. *Sync all* / *Unsync all* does it for
  every enabled channel.

Each channel keeps its own minimum, maximum, gamma and effects, so an XLG and an HLG-C driver can be
synced. A channel's own curve stays stored while it is synced, and comes back when you unsync it,
unless you edited the shared curve in the meantime: saving a shared curve stores it for every synced
channel.

A new controller has one active channel. To use more, set *Active channels* in Settings →
Channels and tick *On* for each one.

## Pages

| Tab | What it does |
|---|---|
| **Dashboard** | Live bars per channel (output, target marker, driver %), On / Off and Sync per channel, mode buttons Auto / Manual / Off, manual sliders, timed pause (15 min – 4 h, returns to Auto), master level, Preview day, Storm trigger, current moon / cloud / thermal / acclimation / relay state. |
| **Schedule** | Profiles (up to 5, e.g. Seedling / Veg / Bloom): rename, add, delete, set active. Interactive 24 h graph of all channels, click to add a point, point table with time and level, smooth (cosine) toggle, sunrise/sunset wizard, copy curve to all channels. |
| **Effects** | Lunar cycle (max % at full moon, per-channel opt-in), passing clouds (depth, min/max gap), lightning enable, acclimation (start %, days, start now), thermal protection thresholds. |
| **Settings** | Device name, hostname, AP password (empty or 8–63 characters), units (12- or 24-hour clock, °C or °F, for this page and the touch panel), Wi-Fi scan and connect, timezone and NTP, PWM frequency / resolution, max change rate (slew), level while the clock is unknown, relay pin / active low / off delay, SHT31-D I2C pins and DS18B20 1-Wire pin, knob pins / % per click / steps per click / reverse / auto-return (also used by the touch panel's Manual), channel table (enable, name, GPIO, invert, min, max, gamma, moon, effects). Each Save sends only that page; the Wi-Fi network is changed with *Connect*, not with Save. |
| **System** | Firmware version, uptime, heap, IP / MAC, settings-storage health, OTA upload (firmware or filesystem; the page reloads itself when the board is back), backup download and restore, reboot, start access point, factory reset. |

The UI polls `/api/status` every 2 s (0.7 s during preview) and keeps working from the
access point and from the LAN at the same time. If the controller stops answering, a red
banner says the values on screen are the last known state.

## Security

There is **no authentication**. Anyone on your LAN, or on the access point while it is
open, can control the lights and flash firmware. From the LAN the backup also contains the
Wi-Fi password in clear text. Mitigations:

- Set an **access point password** (Settings → Device, 8–63 characters) so the fallback AP
  is not open. A backup downloaded through the AP never contains passwords.
- Keep the controller on a trusted network; never port-forward it.
- Web pages from other sites cannot drive it from your browser: the API sends no CORS
  headers, every write needs a JSON body or an `X-Requested-With` header (which a page on
  another site cannot add without the board's consent), and requests whose `Host` is not
  the board's IP or hostname are refused, which stops DNS-rebinding tricks.
- ArduinoOTA (port 3232) is enabled without a password once on Wi-Fi.
- In the `esp32dev-ble` build, Wi-Fi details sent over Bluetooth are only accepted while the
  setup access point is up (first start, lost network, or *Start access point*).

## REST API

All endpoints return JSON. `GET` reads; `POST` writes a JSON body and **requires**
`Content-Type: application/json` (a parameter such as `; charset=utf-8` is fine); any
other content type, or none, gets 415. The endpoints without a body (`/api/wifi/ap`,
`/api/wifi/apclose`, `/api/reboot`, `/api/factory`) and the multipart `/api/update` need an
`X-Requested-With` header instead (any value). Use the board's IP or `ledctrl-xxxx.local`
as the host: other host names are refused with 403.

Replace `xxxx` with your board's four characters, or use its IP address.

```sh
curl http://ledctrl-xxxx.local/api/status
curl -X POST -H "Content-Type: application/json" \
     -d '{"mode":"off","timeoutS":900}' http://ledctrl-xxxx.local/api/mode
curl -X POST -H "X-Requested-With: curl" http://ledctrl-xxxx.local/api/reboot
```

| Endpoint | Body / result |
|---|---|
| `GET /api/status` | `fw`, `name`, `uptimeS`, `heap`, `time{now,epoch,synced,approx,known,minute,tz}`, `wifi{ap,apSsid,apIp,connected,state,reason,attempt,apClosesInS,ssid,ip,rssi,hostname,mac}`, `sensors{temp,hum,local,source}`, `engine{mode,manualSource,modeTimeoutS,profile,profileIndex,simMinute (preview only),thermal,acclimation,cloud,shutdown,flash,relay,stormS,moon,moonPhase,channels[{name,enabled,sync,off,target,output,driver,manual,base}]}`, `master`, `knob` (encoder fitted), `knobDiag{a,b,btn,running,levelA,levelB,levelBtn,rawChanges,edges,skips,clicks,presses,stepsPerClick}` (see the knob troubleshooting table in HARDWARE.md), `storageError` (an NVS save failed since boot), `bootWarnings` (only when the stored settings had something this firmware refused or changed at boot, such as a pin it cannot use: the same kind of text as `"warning"`; the web UI shows it once per page load and in System). `sensors.source` is `sht31`, `ds18b20`, `external` or null; `manualSource` is `knob` or `web`; `base` is the level before master, acclimation and thermal scaling. |
| `GET /api/config` | all settings (passwords masked as `********`) plus `maxChannels`, `maxProfiles`, `maxPoints` |
| `POST /api/config` | same shape; unknown keys ignored, missing keys keep their value, masked passwords are not overwritten. Pins the chip cannot use, the BOOT button's and status LED's pins, a pin already used by another function (an enabled channel, relay, knob, I2C, 1-Wire; a disabled channel's pin is free), a hostname that is not 1–31 of `A–Z a–z 0–9 -` without a leading or trailing `-`, and AP passwords of 1–7 characters are refused: the old value stays, and an enabled channel that would lose its pin to a clash is disabled instead. The response then carries `"warning"` listing what was refused in that request, and the web UI shows it. A changed hostname keeps working alongside the old one until the next reboot, so the page that saved it is not locked out. `units{clock:"24h"\|"12h", temp:"C"\|"F"}` only changes how the web UI and the touch panel show values: the API always uses 24-hour time and °C, thermal protection settings and `/api/sensors` included. |
| `GET /api/profiles` | `{active, profiles:[{name, smooth, channels:[[[minute, level], …], …]}]}` |
| `POST /api/profiles` | same shape, replaces all profiles |
| `POST /api/profiles/active` | `{"index": 1}` |
| `POST /api/mode` | `{"mode":"auto"}` · `{"mode":"off","timeoutS":900}` · `{"mode":"manual","levels":[50,50,0,0],"timeoutS":0}`; `timeoutS` up to 7 days |
| `POST /api/channels` | `{"channels":[{"index":0,"off":true},{"index":1,"sync":true}]}` switches channels on or off and syncs them. `index` counts from 0; `off` and `sync` are optional, and what you leave out stays as it is. If any entry is invalid, the answer is 400 and nothing changes. Controller 0.3.7 or later |
| `POST /api/master` | `{"master": 80}` |
| `POST /api/preview` | `{"seconds": 60}` or `{"stop": true}` |
| `POST /api/storm` | `{"seconds": 60}` or `{"stop": true}` (lightning must be enabled) |
| `POST /api/acclimation/start` | `{"start": 50, "days": 14}` — enables and restarts acclimation now (before NTP has set the clock, the count starts at the first moment the clock is known). Ticking *Enabled* in Effects and saving also starts the count (at the first moment the clock is known, if it is not yet) |
| `POST /api/sensors` | `{"temp": 42.5, "hum": 55}` from an external system, in °C; used for 10 min. A temperature outside −50…125 °C is refused with 400 and nothing is stored. The reported temperature prefers a local sensor (SHT31-D, then DS18B20); thermal protection uses the hottest valid reading, the posted one included |
| `POST /api/time` | `{"epoch": 1760000000}` (UTC seconds) |
| `GET /api/wifi/scan` | `{networks:[{ssid,rssi,secure}]}`; first call starts a scan and may return an empty list |
| `POST /api/wifi` | `{"ssid": "...", "pass": "..."}` saves and connects; returns `{ok, attempt}`. Follow it in `/api/status`: `wifi.attempt` reaches that number, then `wifi.state` goes `connecting` → `connected` or `failed` (with `wifi.reason`) |
| `POST /api/wifi/ap` | start the access point |
| `POST /api/wifi/apclose` | close the access point now; 409 unless the controller is connected to a network |
| `GET /api/backup` | config + profiles as one JSON file; includes passwords from the LAN, never through the access point. Records the board type (`"board"`). Restoring it on another board also copies the hostname: change it afterwards. |
| `POST /api/restore` | that file, or any subset `{config}` / `{profiles}`. A backup from a different board type keeps this board's pins and answers `"note": "pins kept: backup is from <board>"`; a backup with no `"board"` does the same when it comes from 0.3.5 (which also ran on the S3) or is restored on an ESP32-S3 (0.3.4 and older ran only on C3 and classic ESP32 boards), with `"note": "pins kept: backup has no board type"`. An empty SSID keeps the current network. Answers with `"warning"` like `POST /api/config` only when the file has a `config` part |
| `POST /api/update?type=fw\|fs` | multipart upload of `firmware.bin` or `littlefs.bin`; reboots on success. Answers 409 while another upload is running; a firmware image sent as the web UI is refused; an upload that stalls for more than 5 s can be taken over by a new one, and then fails with 409; one that sends nothing for 30 s is dropped and fails with 408 |
| `POST /api/reboot`, `POST /api/factory` | system |

### Home Assistant example

```yaml
rest_command:
  grow_light_pause:
    url: http://ledctrl-xxxx.local/api/mode
    method: post
    content_type: application/json
    payload: '{"mode":"off","timeoutS":900}'
  grow_light_2_off:                      # one driver off, the others unchanged
    url: http://ledctrl-xxxx.local/api/channels
    method: post
    content_type: application/json
    payload: '{"channels":[{"index":1,"off":true}]}'
  grow_light_temp:
    url: http://ledctrl-xxxx.local/api/sensors
    method: post
    content_type: application/json
    payload: '{"temp": {{ states("sensor.tent_temperature") }} }'

sensor:
  - platform: rest
    name: Grow light channel 1
    resource: http://ledctrl-xxxx.local/api/status
    value_template: "{{ value_json.engine.channels[0].output | round(0) }}"
    unit_of_measurement: "%"
```

## BLE provisioning (optional build)

With the `esp32dev-ble` environment the controller advertises as its hostname with
service `0xFFF0`. Using nRF Connect or similar: write the SSID to `0xFFF1`, the password
to `0xFFF2`, then any byte to `0xFFF3`. `0xFFF4` notifies the Wi-Fi status JSON every 2 s while
the board is being set up, and only `{"provisioning":false}` outside that window.
Writes are only accepted while no network is saved or the setup access point is up, and the SSID and password are
cleared after each connect attempt, so send both every time.
