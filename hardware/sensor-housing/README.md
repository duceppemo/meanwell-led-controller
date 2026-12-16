# SHT31-D sensor housing

A two-part printed housing for the [Adafruit 2857](https://www.adafruit.com/product/2857)
SHT31-D breakout. It hangs at canopy height on the 4-wire TRRS cable (see
[HARDWARE.md](../../docs/HARDWARE.md#sht31-d-temperature-and-humidity-i2c)). It is sized for the
current STEMMA QT revision of the board (25.4 × 17.78 mm, four holes 2.54 mm in from the
corners). The pre-2021 board (17.78 × 12.7 mm) does not fit.

<img src="render_exploded.png" width="480" alt="Exploded view of the sensor housing: from bottom to top, the grey base with its four standoffs and locating lip, the blue Adafruit SHT31-D board with its two STEMMA QT sockets, the light grey cover with vent slots in the front and sides, and the four M2 screws that go through the cover and the board into the base">

| File | |
|---|---|
| `sht31_housing.step` | base and cover as two components (open in Fusion 360) |
| `sht31_housing_assembly.step` | assembly: base, cover, the SHT31-D board and the four M2 screws |
| `sht31_housing_base.step`, `sht31_housing_cover.step` | each part on its own |
| `sht31_housing_base.stl`, `sht31_housing_cover.stl` | ready to slice, already in print orientation |
| `render_exploded.png` | exploded view of the assembly (made by `gen_housing.py` when OpenSCAD is installed) |
| `gen_housing.py` | the parametric source (build123d): change a parameter and run it again |
| `adafruit_2857_sht31d.step` | Adafruit's 3D model of the board, from [Adafruit_CAD_Parts](https://github.com/adafruit/Adafruit_CAD_Parts), used in the assembly; MIT licence in `LICENSE-Adafruit_CAD_Parts.txt` |

Outside size 29.8 × 30.1 × 11.0 mm. It weighs about 5.5 g printed solid and less with
normal infill. The outside corners have 2 mm fillets, and the outside perimeters (front,
back and both sides of the split line) have 0.5 mm chamfers. The chamfers at the split
leave a small V-groove.

## How it goes together

Four M2 × 8 mm screws go in through the front of the cover, through pillars that press on
the board's corners, through the board's holes and into standoffs on the base. The same
four screws hold the board and close the housing, so the housing is only as large as the
board plus its walls.

- **Base (back plate):** four 2 mm standoffs whose 1.8 mm pilot holes take the screws'
  thread. The two at the header edge are notched round the VIN and ALR solder joints. A
  1.2 mm locating lip fits inside the cover. Two zip-tie slots for the cable's strain relief
  go through the plate, with a recess on the back for the tie.
- **Cover:** 1.6 mm walls with vent slots in the front, both sides and the end away from the
  cable. The front and side slots are louvres: they are cut at 45° and slope down as they
  go out, so drips running down the outside and light from the lamp above cannot go
  straight in. The slots in the bottom end are straight, since they are the main air inlet.
  The cable end stays solid, so it shades the sensor from the lamp. The cable enters
  through a 4 mm notch at the split line, flared 0.5 mm on both faces so its edges don't
  cut into the cable. The four pillars have recesses in the front for
  the screw heads. The two pillars at the header edge are open on the side where the VIN
  and ALR wires come up.

## Printing

- Print both parts flat with no supports: the base with its back face down, the cover with
  its front down. Use 0.2 mm layers; every height in the design is a multiple of 0.2 mm.
- PETG is the better choice: it is tougher than PLA and keeps its shape in a warm grow room.
- Use **white or light-coloured** filament. A dark housing under a grow light warms up and
  reads high: roughly 1 to 1.5 °C, which shows as about 4 to 6 % RH too low at 70 % RH.
- Each screw recess in the front has a 0.2 mm skin at its bottom (it prints as a clean
  bridge). Push the screw through it.

## Assembly

| Item | Hardware |
|---|---|
| Housing and board | 4 × M2 × 8 mm button-head screws (ISO 7380, head 3.5 mm or less), from the front |
| Strain relief | one 2.5 mm zip tie |

The M2 screws are ordinary machine screws: they cut their own thread in the standoffs, as
in the controller's enclosure. They engage 3 mm. Tighten until snug only, since the pillars
are small.

1. Solder the cut TRRS cable to VIN, GND, SCL and SDA, with the wires going in from the
   component side and rising straight up. Trim the pins under the board to 1.4 mm or
   less: the standoffs are 2 mm tall.
2. Lay the board on the standoffs, header edge toward the cable notch. Lay the cable on
   the base in line with the notch, leave a little slack in the wires, and zip-tie the
   cable through the two slots. Turn the tie's head to the side of the cable, not on top:
   there is no room for it above.
3. Put the cover on and drive the four screws through it into the standoffs.
4. For a damp grow room: seal the gap round the cable in the notch with hot glue, so water
   running down the cable doesn't reach the solder joints. Cover the unused STEMMA QT
   sockets with tape. If you coat the joints, let the coating cure fully before closing the
   housing: solvent vapour makes humidity sensors drift.

## Hanging it

- Hang it by the cable so it is plumb, with the cable end up. The louvres only work that
  way up: hung upside down, they would catch drips and light instead of shedding them.
  Tipped well front-up (past about 45°), some of the lamp's light reaches the chip through
  the front slots.
- The board's green power LED is always on and may show through the slots. A dot of
  opaque paint over it keeps it dark during the lights-off period.

## Changing it

The parameters are at the top of `gen_housing.py`. Running it again checks that the parts
are single valid solids, that the board clears the housing and that the screw length suits
the pillars and standoffs. It prints the size, the weight and the screw engagement. The
most likely ones to change:

- `CABLE_D` (4.0 mm): make it the cable's diameter plus 0.3 to 0.5 mm.
- `FIT` (0.25 mm per side): raise it if the cover is tight on the base's lip.
- `SCREW_L` (8 mm): the script stops if the length doesn't fit the screw recesses.
