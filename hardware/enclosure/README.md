# Enclosure

A 3D-printable two-part enclosure for one controller on the
[60 × 40 mm perfboard](../../docs/HARDWARE.md#perfboard-prototype-xiao-one-driver).
`led_controller_enclosure_v9.step` holds both parts (designed in Fusion 360; open it in any
CAD program, or export the bodies to STL for slicing).

| Part | Size | |
|---|---|---|
| `base` | 76 × 56 × 8 mm | four M2 bosses for the board, four M3 screw holes with counterbores underneath, four 6.2 mm recesses for magnets |
| `cover` | 76 × 56 × 34 mm | four M3 heat-set insert holes, openings for the USB cable, the RJ12 jack and the encoder |

## What goes where

| Item | Where | Hardware |
|---|---|---|
| Perfboard | on the base's four bosses, 56 × 36 mm apart, centred | 4 × M2 × 4 mm button-head screws (1.8 mm pilot holes) |
| Base to cover | corners, from below | 4 × M3 × 6 mm button-head screws into 4 × M3 heat-set inserts in the cover (holes sized for 4.6 mm OD × 5.7 mm inserts) |
| Magnets | the four recesses under the base | 4 × 6 × 3 mm neodymium discs, glued |
| USB cable | back wall opening | the board sits with its lettered edge toward the back wall, and the XIAO in columns **L and R** (as printed) for its USB-C to line up |
| RJ12 jack (DIM+ / DIM− to the driver) | right wall, 15 × 20 mm opening | 6P6C keystone jack; pin 2 (DIM+) and pin 5 (DIM−) go to the board's screw terminal J2 |
| Rotary encoder | front wall, 7 mm hole, centred, 17 mm up | an encoder on a 5-pin breakout board, held by its threaded bushing and nut, cabled to J4 |
| Logo | left wall | (embossed, not an opening) |

Inside, the RJ12 keystone leaves only about 2 mm above the board's right-front corner, and the
encoder's body reaches the front edge of the board in the middle. The
[perfboard layout](../../docs/images/perfboard.svg) shades both areas, and nothing tall is
placed there. All the parts are in the [BOM](../../docs/BOM.md#enclosure-hardware).

Coordinates for checking a new version against the board: origin at the centre of the base,
board top surface at z ≈ 4.6 mm, board columns at x = 24.13 − 2.54 × (letter index from A),
rows at y = 16.51 − 2.54 × (row − 1), counting rows from the lettered (USB) edge.
