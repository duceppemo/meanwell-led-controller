"""Hanging housing for the Adafruit 2857 SHT31-D breakout (STEMMA QT revision, 25.4 x 17.78 mm).

Generates STEP (for Fusion 360 or any CAD program) and STL files next to this script, and
render_exploded.png if OpenSCAD is installed.
Needs build123d (made with 0.14):  python -m pip install build123d   then   python gen_housing.py
Reads adafruit_2857_sht31d.step (Adafruit's board model) from this folder for the assembly.

Four M2 screws go in through the front of the cover, through pillars that press the board
down, through the board's holes and into threaded standoffs on the base. They hold the board
and close the housing at once, so the housing is only as large as the board plus its walls.

Coordinates: x across the housing, y along it (+y = cable end, which hangs up),
z out of the back plate (z = 0 is the back face of the base). Millimetres.
Heights are multiples of 0.2 mm so they land on whole layers.
"""
import copy
import math
import shutil
import subprocess
import tempfile
from pathlib import Path
from build123d import (Align, Axis, Box, Circle, Color, Compound, Cylinder, Plane, Pos, Rectangle, Rot,
                       SlotOverall, chamfer, export_step, export_stl, extrude, fillet, import_step)

OUT = Path(__file__).resolve().parent
MIN3 = (Align.CENTER, Align.CENTER, Align.MIN)
STAMP = "2026-12-15T00:00:00"   # fixed STEP timestamp, so an unchanged design gives unchanged files

# --- parameters -----------------------------------------------------------------------------
WALL = 1.6            # side / end walls: four 0.4 mm perimeters
TOP = 1.6             # front wall
BASE_T = 2.0          # back plate
GAP = 0.6             # board edge to the inside of the walls
WIRE_ZONE = 8.5       # board's header edge to the inside of the cable-end wall
CORNER_R = 2.0        # outside vertical corners
EDGE_C = 0.5          # chamfer on the outside perimeters (front, back, and both sides of the split)
FIT = 0.25            # clearance between the base's lip and the cover walls
CABLE_D = 4.0         # cable notch: cable diameter + 0.3 to 0.5 (4.0 suits a 3.5 mm TRRS cable)
NOTCH_C = 0.5         # 45-degree flare on the notch's outer and inner edges

BOARD_W, BOARD_L, BOARD_T = 25.4, 17.78, 1.57
HOLE_IN = 2.54        # mounting holes inset from the board edges
PITCH = 2.54          # header pitch: the outer header pins are one pitch inboard of the holes
STANDOFF_H = 2.0      # board underside above the back plate: room for trimmed solder joints
STANDOFF_R = 2.5
PIN_RELIEF_R = 1.1    # notch in the header-side standoffs, round the VIN / ALR solder joints
SOCKET_H = 2.96       # STEMMA QT sockets, the tallest parts on the board
HEADROOM = 0.8        # sockets to the inside of the front wall

SCREW_L = 8.0         # M2 x 8 button head (ISO 7380, head 3.5 x 1.1 mm)
PILOT_D = 1.8         # in the standoffs: the screw cuts its own thread
PILOT_FLOOR = 0.6     # plate left under each pilot hole
TIP_GAP = 0.4         # screw tip to the bottom of its pilot hole
CLEAR_D = 2.2         # in the cover's pillars
CBORE_D = 4.0         # recess for the screw head in the front
BRIDGE = 0.2          # one sacrificial layer at the bottom of each recess: push the screw through it
PILLAR_R = 1.9        # pillar pressing on the board (clears the LED by about 0.4 mm)
COLLAR_R = 2.8        # wider top of the pillar, round the head recess
COLLAR_H = 1.0        # collar below the front wall

LIP_T, LIP_H, LIP_C = 1.0, 1.2, 0.3     # locating lip; LIP_C = lead-in chamfer on its outer top edge
TIE_W, TIE_L, TIE_DEPTH = 1.6, 3.4, 1.0  # zip-tie slots (2.5 mm ties) and the recess on the back
SLOT_W = 1.6          # straight vents in the far end (the bottom, when it hangs)
VENT_W = 1.2          # angled vents in the front and sides, measured across the slot
VENT_PITCH = 3.0

IN_W = BOARD_W + 2 * GAP
IN_L = GAP + BOARD_L + WIRE_ZONE
IN_H = math.ceil((STANDOFF_H + BOARD_T + SOCKET_H + HEADROOM) / 0.2 - 1e-6) * 0.2   # whole layers
OUT_W, OUT_L = IN_W + 2 * WALL, IN_L + 2 * WALL
COVER_H = IN_H + TOP
Z_SPLIT = BASE_T
Z_TOP = BASE_T + COVER_H
BOARD_Y0 = GAP                     # board's far edge (away from the cable)
BOARD_Y1 = GAP + BOARD_L           # board's header edge
BOARD_YC = (BOARD_Y0 + BOARD_Y1) / 2
board_z = BASE_T + STANDOFF_H
board_top = board_z + BOARD_T
TIE_Y = IN_L - FIT - LIP_T - 0.6 - TIE_L / 2   # just inside the end lip

tip_z = PILOT_FLOOR + TIP_GAP
seat_z = tip_z + SCREW_L                         # underside of the screw head
cbore_depth = Z_TOP - seat_z
holes = [(sx * (BOARD_W / 2 - HOLE_IN), y)
         for sx in (-1, 1) for y in (BOARD_Y0 + HOLE_IN, BOARD_Y1 - HOLE_IN)]


def rounded_block(height, z0):
    """Outer block: vertical corner fillets, chamfers on both perimeters. Edges are picked
    before any cut, while the block is still plain."""
    b = Pos(0, IN_L / 2, z0) * Box(OUT_W, OUT_L, height, align=MIN3)
    b = fillet(b.edges().filter_by(Axis.Z), CORNER_R)
    edges = b.edges().group_by(Axis.Z)
    return chamfer(edges[0] + edges[-1], EDGE_C)


CAVITY = Pos(0, IN_L / 2, Z_SPLIT) * Box(IN_W, IN_L, IN_H, align=MIN3)
R2 = 1 / math.sqrt(2)


def vent(origin, long_dir, normal, length, width):
    """Rounded slot cutter centred on origin, long axis along long_dir, cut along normal (which may
    be tilted). Clipped to outside the cavity, so it only cuts the wall and never the pillars."""
    pl = Plane(origin=origin, x_dir=long_dir, z_dir=normal)
    return extrude(pl * SlotOverall(length, width), amount=4, both=True) - CAVITY


def centred(n, pitch, centre):
    return [centre + pitch * (i - (n - 1) / 2) for i in range(n)]


def header_side(y):
    return y > BOARD_YC


def inboard(x):
    """Unit step from a hole toward the middle of the board (toward the VIN / ALR pin)."""
    return -1 if x > 0 else 1


# --- cover ----------------------------------------------------------------------------------
cover = rounded_block(COVER_H, Z_SPLIT)
cover -= CAVITY

front_in = Z_SPLIT + IN_H
for x, y in holes:   # pillars from the front wall down onto the board
    pillar = Pos(x, y, board_top) * Cylinder(PILLAR_R, front_in - board_top, align=MIN3)
    pillar += Pos(x, y, front_in - COLLAR_H) * Cylinder(COLLAR_R, COLLAR_H, align=MIN3)
    if header_side(y):   # open the pillar's side toward the VIN / ALR pin, where its wire rises
        cut_x = x + inboard(x) * (CLEAR_D / 2 + 1.0)
        pillar -= Pos(cut_x, y, board_top) * Box(2.0, 2 * PILLAR_R + 1, front_in - COLLAR_H - board_top,
                                                 align=MIN3)
    cover += pillar
    cover -= Pos(x, y, board_top) * Cylinder(CLEAR_D / 2, seat_z - BRIDGE - board_top, align=MIN3)
    cover -= Pos(x, y, seat_z) * Cylinder(CBORE_D / 2, Z_TOP - seat_z, align=MIN3)

# Front and side vents are louvres: cut at 45 degrees so each slot runs down (toward -y, away from
# the cable end) as it goes out. Hanging, drips running down the outside and light from the lamp
# above cannot go straight in. The tilt costs nothing to print: in the sides it lies in the layer
# plane, and in the front it is a 45-degree overhang.
# Front vents run across the housing, centred on the board (the chip is under the middle ones),
# short enough to stay clear of the screw recesses.
z_front = Z_TOP - TOP / 2
for y in centred(6, VENT_PITCH, BOARD_YC):
    cover -= vent((0, y, z_front), (1, 0, 0), (0, -R2, R2), 2 * (holes[-1][0] - COLLAR_R - 0.8), VENT_W)

# side and far-end vents: upright slots from above the lip to 0.8 mm under the front wall
side_len = IN_H - LIP_H - 1.6
z_mid = Z_SPLIT + LIP_H + 0.8 + side_len / 2
for sx in (-1, 1):
    for y in centred(5, VENT_PITCH, BOARD_YC):
        cover -= vent((sx * (IN_W / 2 + WALL / 2), y, z_mid), (0, 0, 1), (sx * R2, -R2, 0), side_len, VENT_W)
# the far end faces down when it hangs: straight slots there, the main inlet for air
for x in centred(5, 3.0, 0):
    cover -= vent((x, -WALL / 2, z_mid), (0, 0, 1), (0, -1, 0), side_len, SLOT_W)

# cable notch in the top end wall, open to the split line; the cable lies on the back plate
cable_r = CABLE_D / 2
cover -= Pos(0, IN_L + WALL / 2, Z_SPLIT) * Box(CABLE_D, WALL + 2, cable_r, align=MIN3)
cover -= Pos(0, IN_L + WALL / 2, Z_SPLIT + cable_r) * Rot(90, 0, 0) * Cylinder(cable_r, WALL + 2)
# 45-degree flare on both edges of the notch: the notch's outline grown by NOTCH_C, tapered back
# to the notch over NOTCH_C. It starts below the split line, so the flare runs out at the bottom.
flare = (Pos(0, Z_SPLIT + (cable_r - 2) / 2) * Rectangle(CABLE_D + 2 * NOTCH_C, cable_r + 2)
         + Pos(0, Z_SPLIT + cable_r) * Circle(cable_r + NOTCH_C))
for face_y, into in ((IN_L + WALL, -1), (IN_L, 1)):    # outer face, inner face
    pl = Plane(origin=(0, face_y, 0), x_dir=(-into, 0, 0), z_dir=(0, into, 0))   # local y = world z
    cover -= extrude(pl * flare, amount=NOTCH_C, taper=45)
cover.label = "cover"

# --- base -----------------------------------------------------------------------------------
base = rounded_block(BASE_T, 0)

lip = Pos(0, IN_L / 2, BASE_T) * Box(IN_W - 2 * FIT, IN_L - 2 * FIT, LIP_H, align=MIN3)
lip = chamfer(lip.edges().group_by(Axis.Z)[-1], LIP_C)     # lead-in for the cover
lip -= Pos(0, IN_L / 2, BASE_T) * Box(IN_W - 2 * FIT - 2 * LIP_T, IN_L - 2 * FIT - 2 * LIP_T, LIP_H,
                                      align=MIN3)
lip -= Pos(0, IN_L - FIT - LIP_T / 2, BASE_T) * Box(CABLE_D + 1.2, LIP_T + 2, LIP_H, align=MIN3)
base += lip

for x, y in holes:
    post = Pos(x, y, BASE_T) * Cylinder(STANDOFF_R, STANDOFF_H, align=MIN3)
    if header_side(y):   # notch round the solder joint one pitch inboard (VIN / ALR)
        post -= Pos(x + inboard(x) * PITCH, y, BASE_T + 0.6) * Cylinder(PIN_RELIEF_R, STANDOFF_H, align=MIN3)
    base += post
    base -= Pos(x, y, PILOT_FLOOR) * Cylinder(PILOT_D / 2, BASE_T + STANDOFF_H, align=MIN3)

tie_x = cable_r + 1.2 + TIE_W / 2
for sx in (-1, 1):         # zip tie goes down one slot, under the plate, up the other
    base -= Pos(sx * tie_x, TIE_Y, 0) * Box(TIE_W, TIE_L, BASE_T, align=MIN3)
base -= Pos(0, TIE_Y, 0) * Box(2 * tie_x + TIE_W, TIE_L, TIE_DEPTH, align=MIN3)
base.label = "base"

base.color = Color(0.25, 0.45, 0.7)
cover.color = Color(0.7, 0.78, 0.88)

# --- reference parts for the assembly (not for printing) ------------------------------------
# Adafruit's own model (Adafruit_CAD_Parts, MIT): origin at the board corner, PCB bottom at z = 0,
# header along the edge at y = 2.54. Kept as Adafruit's named tree; only placed and the PCB recoloured.
BOARD_LOC = Pos(BOARD_W / 2, BOARD_Y1, board_z) * Rot(0, 0, 180)   # header toward the cable
board = import_step(OUT / "adafruit_2857_sht31d.step")
board.label = "SHT31-D board (Adafruit 2857)"
board.location = BOARD_LOC
for part in board.children:
    if part.label == "Board":
        part.color = Color(0.05, 0.2, 0.45)


def m2_button(length):
    """M2 button-head screw (ISO 7380, head 3.5 x 1.1 mm), underside of the head at the origin,
    head toward +z, shank toward -z."""
    head = Cylinder(1.75, 1.1, align=MIN3)
    head = fillet(head.edges().group_by(Axis.Z)[-1], 0.6)
    head -= Pos(0, 0, 0.4) * Cylinder(0.65, 0.7, align=MIN3)     # hex socket, simplified
    s = head + Pos(0, 0, -length) * Cylinder(1.0, length, align=MIN3)
    s.color = Color(0.7, 0.7, 0.72)
    return s


screw = m2_button(SCREW_L)
screws = []
for x, y in holes:
    s = Pos(x, y, seat_z) * screw
    s.label, s.color = f"M2x{SCREW_L:g} button-head screw", screw.color
    screws.append(s)

# --- checks ---------------------------------------------------------------------------------
def overlap(a, b):
    r = a & b
    return r.volume if r else 0.0


for p in (cover, base):
    assert p.is_valid and len(p.solids()) == 1, p.label
assert overlap(base, cover) < 1e-6, "base and cover overlap"
for s in board.solids():
    assert overlap(s, base) < 1e-6 and overlap(s, cover) < 1e-6, "board hits the housing"
assert STANDOFF_H > LIP_H, "board would sit on the lip"
assert TOP + BRIDGE <= cbore_depth <= TOP + COLLAR_H - 0.4, "screw length does not suit the pillars"
assert seat_z - SCREW_L - PILOT_FLOOR >= TIP_GAP - 1e-6, "screw would bottom out"
assert TIE_Y - TIE_L / 2 > BOARD_Y1 + 2.0, "no room for the wires between the board and the zip tie"
assert VENT_PITCH * R2 - VENT_W >= 0.8, "ribs between the angled vents too thin"
assert WALL - 2 * NOTCH_C >= 0.4, "notch flares meet"
grams = (base.volume + cover.volume) / 1000 * 1.27     # solid PETG; PLA is about 1.24
print(f"outside {OUT_W:.1f} x {OUT_L:.1f} x {Z_TOP:.1f} mm, base {base.volume:.0f} mm3, "
      f"cover {cover.volume:.0f} mm3, about {grams:.1f} g solid; screw engagement "
      f"{board_z - tip_z:.1f} mm")

# --- export ---------------------------------------------------------------------------------
export_step(Compound(label="sht31_housing", children=[copy.copy(base), copy.copy(cover)]),
            OUT / "sht31_housing.step", timestamp=STAMP)
export_step(Compound(label="sht31_housing_assembly",
                     children=[base, cover, board, Compound(label="screws", children=screws)]),
            OUT / "sht31_housing_assembly.step", timestamp=STAMP)
export_step(base, OUT / "sht31_housing_base.step", timestamp=STAMP)
export_step(cover, OUT / "sht31_housing_cover.step", timestamp=STAMP)
# STL in print orientation: base back-face down, cover front-face down
export_stl(base, OUT / "sht31_housing_base.stl")
export_stl(Pos(0, 0, Z_TOP) * Rot(180, 0, 0) * cover, OUT / "sht31_housing_cover.stl")
print("written to", OUT)


# --- render ---------------------------------------------------------------------------------
# Exploded assembly through OpenSCAD, if it is installed: base, board, cover and screws pulled
# apart along the screws' axis, in the order they go together.
OPENSCAD = shutil.which("openscad") or next((p for p in (r"C:/Program Files/OpenSCAD/openscad.exe",
                                                          "/Applications/OpenSCAD.app/Contents/MacOS/OpenSCAD")
                                             if Path(p).exists()), None)
EXPLODE = {"board": 14.0, "cover": 32.0, "screws": 50.0}    # lift of each part above its place
BOARD_COLOURS = [("Board", "#1d4f91"), ("JST", "#ece6d6"), ("SHT3X", "#c0c4c8"), ("LED", "#f4f4f4")]


def render():
    if not OPENSCAD:
        print("render skipped: OpenSCAD not found")
        return
    with tempfile.TemporaryDirectory() as tmp:
        t = Path(tmp)
        scad = []

        def add(shape, name, colour):
            export_stl(shape, t / f"{name}.stl")
            scad.append(f'color("{colour}") import("{name}.stl");')

        add(base, "base", "#8c959f")
        add(Pos(0, 0, EXPLODE["cover"]) * cover, "cover", "#d0d7de")
        for i, c in enumerate(import_step(OUT / "adafruit_2857_sht31d.step").children):
            colour = next((col for key, col in BOARD_COLOURS if key in (c.label or "")), "#3a3f45")
            add(Pos(0, 0, EXPLODE["board"]) * BOARD_LOC * c, f"board{i}", colour)
        for i, s in enumerate(screws):
            add(Pos(0, 0, EXPLODE["screws"]) * s, f"screw{i}", "#b8bcc2")
        (t / "v.scad").write_text("\n".join(scad), encoding="utf-8")
        subprocess.run([OPENSCAD, "-o", str(OUT / "render_exploded.png"), "--imgsize=1200,1600",
                        "--camera=0,13,30,62,0,32,190", "--projection=perspective",
                        "--colorscheme=Tomorrow", str(t / "v.scad")], check=True, capture_output=True)
    print("rendered render_exploded.png")


render()
