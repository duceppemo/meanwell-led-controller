# Touch panel (optional)

A small touch screen that controls the LED controllers without a phone or computer. It
is a separate device on the same Wi-Fi network: it talks to the controllers through their
REST API, exactly as the web UI does, so the controllers need no change and one panel
drives all of them.

The panel firmware lives in [`display/`](../display/), with its own technical README.

## Hardware

An **ESP32-2432S028** "cheap yellow display": ESP32 (4 MB flash), 2.8" 320 × 240 screen,
resistive touch, powered from USB. The board is sold with one of two screen controller
chips, **ST7789** or **ILI9341**, and sellers rarely say which. The same firmware runs on
both: it reads the screen's ID at start-up and picks the driver (panel firmware 0.3.7 or
later; older ones only know the ST7789 and leave an ILI9341 screen white). Digi-Key does not sell this board; see [BOM.md](BOM.md#touch-panel-optional).

## Install

1. Plug the panel into the computer and start the first upload from the `display/`
   folder. Some of these boards do not switch to their flashing mode by themselves, so
   the upload waits until you put the board there:

   ```powershell
   $env:PLATFORMIO_UPLOAD_FLAGS = "--connect-attempts=0"
   pio run -e cyd -t upload --upload-port COM3
   ```

   While it waits: hold **BOOT**, tap **RST**, keep holding BOOT about 5 s. (Some boards
   do switch by themselves; then the upload just starts.)
2. **Touch calibration** runs on the first start: tap each red cross as it appears
   (four in all, one at a time). Use a fingernail or a stylus for accuracy.

   <img src="images/panel_calibration.png" width="400" alt="Touch calibration screen with the first red cross at the top left">
3. **Wi-Fi setup:** the screen shows the name of the panel's own network
   (`LEDpanel-xxxx`) and its password: 10 characters, lower-case letters and digits. Join it with a phone; the setup page opens
   (or browse to `http://192.168.4.1`). Pick your network, enter its password, save. The
   panel restarts and joins your network.
4. The panel finds the controllers by itself within a few seconds and shows the first
   one.

Later updates go over Wi-Fi, no buttons:

```sh
pio run -e cyd-ota -t upload --upload-port <panel IP>
```

**Optional update password.** With none set (the default), anyone on the network can
update the panel. To require one, set it on the panel's Wi-Fi setup page (*Update
password*), or over USB on its serial console with `otapass <password>` (`otapass` alone
removes it). The panel restarts about a second after the password changes, so the new
one takes effect. Then put the same password in the `PANEL_OTA_PASS` environment variable
before uploading, for example in PowerShell:

```powershell
$env:PANEL_OTA_PASS = "your password"
pio run -e cyd-ota -t upload --upload-port <panel IP>
```

The panel's IP is on its settings screen. If an update reports "No response from
device", run it again.

## Using it

The dashboard shows one controller at a time.

<img src="images/panel_dashboard_auto.png" width="400" alt="Dashboard in Auto, Veg 18/6 profile, channel 1 at 25 %"> <img src="images/panel_dashboard_manual.png" width="400" alt="Dashboard in Manual, with the knob on the channel bar">

*Left: Auto, following the Veg 18/6 profile. Right: Manual, where each bar gets a knob to drag.*

| Area | What it does |
|---|---|
| **Top bar** | `<` `>` switch between controllers. The name is the controller's device name, or its hostname (`ledctrl-xxxx`) if it was never renamed. The three lines on the right open the settings. |
| **Mode line** | Auto with the active schedule profile, Manual (with "knob" when set by the controller's knob), Off, Preview, or THERMAL SHUTDOWN. A timed mode shows the minutes left. On the right: the controller's clock, temperature and humidity (when it has an SHT31-D or one is posted to it), in the units chosen in that controller's web UI (Settings → Units: 12- or 24-hour, °C or °F); a change shows within a minute. |
| **Channel bars** | Up to three enabled channels, in the web UI's colours, with a white marker at the level the light is heading for. In **Manual**, drag a bar's white knob to set that channel; a press elsewhere on the bar does not change the level. If a controller has more channels, the third row says how many more there are in the web UI. |
| **Master** | Drag the knob to scale every channel. The new value is sent when you let go. |
| **Auto** | back to the schedule |
| **Manual** | starts Manual from the level the light is at. Like the knob, it goes back to Auto by itself after the controller's *Back to Auto after* time (web UI, Settings → Knob); each drag restarts that time. With 0 there, Manual stays until you tap Auto. |
| **Off** | lights off until you choose another mode |
| **30 min off** | lights off for 30 minutes, then back to Auto by itself |

**Several channels on one controller.** Tap a channel's name or level, above
its bar, to open that channel's screen:

| Button | What it does |
|---|---|
| **Switch off** / **Switch on** | this channel only; the others don't change. It stays off in every mode until you switch it on. |
| **Sync** / **Synced** | the channel shares one schedule and one level with the other synced channels: in Manual, dragging one moves them all |
| **Sync all channels** / **Unsync all channels** | the same for every channel of this controller |
| **Back** | to the dashboard |

The dashboard marks synced channels *(synced)* and shows *off* for one that is switched off. This needs
controller firmware 0.3.7 or later and more than one enabled channel; otherwise the rows don't react
to a tap. More about sync in [WEB_UI.md](WEB_UI.md#several-channels-sync-and-on--off).

Changes made elsewhere (web UI, the knob on the controller, the schedule) show on the
panel within about 2 seconds. If a command cannot be delivered (the controller does not
answer, or its settings could not be read for Manual), the panel shows a short message
saying so instead of silently going back. The message shows only while that controller is
on screen, not on another one you switched to.

The screen **dims after 1 minute** without a touch and **turns off after 5 minutes**. The
next touch only wakes it; it does not press anything.

## Settings

<img src="images/panel_settings.png" width="400" alt="Panel settings screen">

*The screenshots come from a special build that replaces the panel's IP address, its Wi-Fi
name, the controllers' IP addresses and the boards' IDs (`xxxx`) with examples.*

| Button | What it does |
|---|---|
| **Back** | to the dashboard |
| **Search again** | looks for controllers on the network again |
| **Calibrate touch** | runs the four-cross calibration again; if it fails, the old one stays |
| **Forget offline** | removes controllers that do not answer (e.g. one that was given away) |
| **Wi-Fi setup** | tap twice: starts the setup network to choose another Wi-Fi. *Cancel* on that screen (or 10 minutes without anyone connecting, 30 minutes at most) returns to the saved network. Holding the panel's BOOT button for 5 s does the same. |
| **Touch: Light** | touch pressure, how hard a touch must press to count: Extra light, Light, Medium, Firm, Extra firm. The label shows the level in use; each tap moves to the next one. |

The line above the buttons (*Last touch 320, needs 250*) shows the pressure of your last
touch and what the current level needs. Press as you normally would and pick the level just below that number. If
the panel ever reacts without being touched, choose a firmer level.

## Good to know

- The panel only controls what the dashboard shows. Schedules, effects, controller
  settings, backups and controller updates stay in the [web UI](WEB_UI.md).
- A controller that gets a new IP address from the router is followed by its MAC address,
  so two boards with the same hostname (for example a backup restored onto a second board)
  stay two entries. Until the panel has heard from a controller once (in a list saved by
  panel firmware before 0.3.9) it goes by hostname; distinct hostnames (Settings → Device in
  the web UI) also make the list easier to read.
- Updates over Wi-Fi need no password unless you set one (see *Optional update
  password* above). Without one, keep the panel on a trusted network.
- A resistive screen only senses a touch once its top film is pressed against the layer
  below, so even the lightest level needs a definite press. A fingernail or stylus works
  better than a fingertip.

## Troubleshooting

| What you see | What to do |
|---|---|
| "Looking for controllers" stays | The controllers must be on the same network as the panel. Check they answer in a browser, then *Search again*. |
| "Not answering" or "not answering" in red | The controller is off or changed network. It comes back by itself; *Forget offline* removes it for good. |
| The screen stays white | The panel firmware is older than 0.3.7 and the screen is an ILI9341: update it. If it is 0.3.7 or later, type `lcd` on the USB serial console (115200 baud) to see which chip was found, and `lcd st7789` or `lcd ili9341` to choose it yourself (`lcd auto` goes back). |
| Light and dark are swapped | Type `lcd invert` on the serial console. |
| Taps land in the wrong place | Settings → *Calibrate touch*. |
| Touch needs too hard a press, or reacts by itself | Settings → *Touch: …* button. |
| "Connecting" never ends | Wrong network or password: tap *Wi-Fi setup* twice and enter them again. |
