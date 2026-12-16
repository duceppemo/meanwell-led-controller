# Security policy

## Supported versions

Only the latest release of the controller firmware and of the touch panel firmware gets
fixes. Update before reporting a problem.

## Security model

The controller and the panel are meant for a trusted home network. By design:

- the controller's web UI and API have **no login**: anyone on the same network can change
  the lights and settings, and update the firmware;
- updates over Wi-Fi (ArduinoOTA and the web upload) have no password on the controller; the
  panel's are optional (see [docs/DISPLAY.md](docs/DISPLAY.md));
- the fallback access point is open unless you set its password;
- in the optional `esp32dev-ble` build, Wi-Fi details can be sent over Bluetooth by anyone in
  range, but only while that access point is up.

A firmware update that does not come up properly (no Wi-Fi and no access point within about
a minute, or a crash) is rolled back to the previous version at the next restart.

The protections that do exist, and how to set the device up safely, are in the Security
section of [docs/WEB_UI.md](docs/WEB_UI.md#security). Never expose a controller to the
internet through port forwarding.

So "someone on my Wi-Fi can turn my lights off" is expected behaviour, not a
vulnerability. Examples of what is worth reporting:

- a web page on another site, or a device outside your network, that can drive the
  controller or read its settings;
- a way to read the Wi-Fi password without being on the network or the open access point;
- a crash or memory corruption triggered by a crafted request.

## Reporting a vulnerability

Please report it privately through GitHub: on the repository page, open the **Security**
tab and choose **Report a vulnerability**. Do not open a public issue for it.

Include the firmware version, the board, and the steps to reproduce. You should get a reply
within two weeks. Fixes are released as a new version, and the report is credited unless
you prefer otherwise.
