# Contributing

Thanks for your interest. Bug reports, build reports from other boards and drivers, and
pull requests are all welcome.

## Reporting a problem

Open an [issue](https://github.com/duceppemo/meanwell-led-controller/issues/new/choose)
and include:

- the firmware version (System tab, or `fw` in `GET /api/status`) and the board (`env`);
- the Mean Well driver model and how the dimming stage is wired (option A, B or C in
  [HARDWARE.md](docs/HARDWARE.md));
- what you expected and what happened, plus the serial log if you have it
  (`pio device monitor`, 115200 baud).

Leave out your Wi-Fi name and password, public IP and anything else private: the issue
tracker is public. Security problems go through [SECURITY.md](SECURITY.md) instead.

## Changing the code

1. Fork the repository and create a branch from `main`.
2. Build every target you touched; the full compile check is in
   [docs/BUILD.md](docs/BUILD.md#tests), along with the web UI's Node.js tests.
3. Keep the style of the surrounding code: small modules in `src/`, settings in
   `Config`, every UI action also available in the JSON API.
4. If you change behaviour, update the matching page in `docs/` and add a line to
   [CHANGELOG.md](CHANGELOG.md) under *Unreleased*.
5. `docs/images/perfboard.svg` and `docs/images/pin_maps.svg` are generated: edit
   `gen_perfboard.py` or `gen_pinmaps.py` and rerun it rather than editing the SVG. The
   other drawings are edited by hand.
6. Open a pull request that explains what changed and how you tested it, on which board
   and driver.

The touch panel (`display/`) must keep working with the controller's existing API: it is
a client only, and the controller firmware is not changed for its sake.

## Licence

By contributing, you agree that your contribution is released under the project's
[MIT licence](LICENSE).
