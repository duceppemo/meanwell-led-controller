"""Generate docs/images/perfboard.svg: a single-channel XIAO ESP32-C3 controller on a
60 x 40 mm perfboard (20 x 14 holes, 2.54 mm, M2 mounting holes 56 x 36 mm apart),
component side and solder side, with a netlist check.

Usage: python gen_perfboard.py docs/images/perfboard.svg

Holes are (column, row) from the top-left of the component side. Columns are lettered
as printed on the board, which reads from the solder side: T..A from left to right on the
component side, A..T on the solder side. Rows are numbered 1-14 from the USB edge. The
solder side is the same board flipped left to right, so it is drawn mirrored.
"""
import sys
from xml.sax.saxutils import escape

OUT = sys.argv[1]
COLS, ROWS = 20, 14
PITCH = 2.54
BOARD_W, BOARD_H = 60.0, 40.0                    # mm
MARGIN_X = (BOARD_W - (COLS - 1) * PITCH) / 2    # board edge to the first column, mm
MARGIN_Y = (BOARD_H - (ROWS - 1) * PITCH) / 2
MOUNT_INSET = 2.0                                # mounting hole centre from the edges, mm
MOUNT_D = 2.4                                    # drawn hole diameter (M2)

# ---------------------------------------------------------------- nets
NET_COLOUR = {
    'GND': '#1f2328', '3V3': '#cf222e', '5V': '#bc4c00', 'VIN': '#bc4c00', 'PWM': '#d4a017',
    'BASE': '#8c959f', 'DIM+': '#8250df', '1W': '#0969da',
    'KA': '#1a7f37', 'KB': '#1a7f37', 'KSW': '#1a7f37',
}
NET_NAME = [('GND', 'GND'), ('3V3', '3.3 V'), ('5V', '5 V'), ('PWM', 'PWM (D1)'),
            ('BASE', 'Q1 base'), ('DIM+', 'DIM+'), ('1W', '1-Wire (D6)'), ('KA', 'knob D2–D4')]

# wires on the solder side: polylines through hole centres, orthogonal segments only
TRACES = {
    'KA':   [[(2, 3), (0, 3)]],
    'KB':   [[(2, 4), (0, 4)]],
    'KSW':  [[(2, 5), (0, 5)]],
    'GND':  [[(0, 7), (0, 13), (19, 13), (19, 10)],          # J4, bus along the bottom, J2 DIM-
             [(8, 2), (9, 2), (9, 13)],                       # XIAO GND, J1 GND
             [(3, 12), (3, 13)],                              # J3 GND
             [(15, 6), (15, 10), (19, 10)]],                  # Q1 emitter to DIM-
    '5V':   [[(8, 1), (10, 1), (10, 10)]],                    # XIAO 5V down to D1's cathode
    'VIN':  [[(14, 10), (14, 12), (11, 12)]],                 # D1 anode to J1 +
    '3V3':  [[(8, 3), (7, 3), (7, 12), (5, 12)],              # under the XIAO, down to J3 VDD
             [(0, 6), (1, 6), (1, 9)], [(6, 9), (7, 9)],      # J4 + via W1
             [(6, 10), (7, 10)]],                             # R3
    '1W':   [[(2, 7), (2, 11), (4, 11), (4, 12)]],
    'PWM':  [[(2, 2), (3, 2), (3, 0), (11, 0), (11, 4)]],     # over the top of the XIAO to R1
    'BASE': [[(15, 4), (15, 5), (16, 5), (16, 6)],            # R1 to Q1 base
             [(11, 9), (11, 5), (15, 5)]],                    # R2 to the same node
    'DIM+': [[(17, 6), (17, 8), (19, 8)]],
}

# component pins: name -> list of (hole, net or None for not connected, pin label)
XL = ['D0', 'D1', 'D2', 'D3', 'D4', 'D5', 'D6']
XR = ['5V', 'GND', '3V3', 'D10', 'D9', 'D8', 'D7']
XL_NET = {'D1': 'PWM', 'D2': 'KA', 'D3': 'KB', 'D4': 'KSW', 'D6': '1W'}
XR_NET = {'5V': '5V', 'GND': 'GND', '3V3': '3V3'}
PARTS = {
    'U1': [((2, i + 1), XL_NET.get(n), n) for i, n in enumerate(XL)]
        + [((8, i + 1), XR_NET.get(n), n) for i, n in enumerate(XR)],
    'J4': [((0, 3), 'KA', 'CLK'), ((0, 4), 'KB', 'DT'), ((0, 5), 'KSW', 'SW'), ((0, 6), '3V3', '+'),
           ((0, 7), 'GND', 'GND')],
    # insulated wire on the component side, over the 1-Wire wire underneath
    'W1': [((1, 9), '3V3', ''), ((6, 9), '3V3', '')],
    'J3': [((3, 12), 'GND', 'GND'), ((4, 12), '1W', 'DQ'), ((5, 12), '3V3', 'VDD')],
    'R3': [((2, 10), '1W', ''), ((6, 10), '3V3', '')],
    'R2': [((7, 9), '3V3', ''), ((11, 9), 'BASE', '')],      # bridges the GND and 5V wires
    'R1': [((11, 4), 'PWM', ''), ((15, 4), 'BASE', '')],
    # TO-92 with its flat face toward the top edge: E B C left to right for a BC547
    'Q1': [((15, 6), 'GND', 'E'), ((16, 6), 'BASE', 'B'), ((17, 6), 'DIM+', 'C')],
    'J1': [((9, 12), 'GND', 'GND'), ((11, 12), 'VIN', '+5V')],
    'D1': [((14, 10), 'VIN', 'A'), ((10, 10), '5V', 'K')],   # band (cathode) toward the left
    'J2': [((19, 8), 'DIM+', 'DIM+'), ((19, 10), 'GND', 'DIM−')],   # wires to the RJ12 panel jack
}


# ---------------------------------------------------------------- netlist check
def expand(poly):
    holes = [poly[0]]
    for (c0, r0), (c1, r1) in zip(poly, poly[1:]):
        assert c0 == c1 or r0 == r1, f'diagonal segment {poly}'
        dc, dr = (c1 > c0) - (c1 < c0), (r1 > r0) - (r1 < r0)
        c, r = c0, r0
        while (c, r) != (c1, r1):
            c, r = c + dc, r + dr
            holes.append((c, r))
    return holes


def check():
    owner = {}          # hole -> net, from traces
    parent = {}

    def find(h):
        while parent.setdefault(h, h) != h:
            h = parent[h]
        return h

    for net, polys in TRACES.items():
        for poly in polys:
            hs = expand(poly)
            for h in hs:
                assert 0 <= h[0] < COLS and 0 <= h[1] < ROWS, f'{net} leaves the board at {h}'
                assert owner.setdefault(h, net) == net, f'short: {net} and {owner[h]} share hole {h}'
            for a, b in zip(hs, hs[1:]):
                parent[find(a)] = find(b)
    (a, _, _), (b, _, _) = PARTS['W1']           # the top-side wire joins its two holes
    parent[find(a)] = find(b)

    used = {}
    for part, pins in PARTS.items():
        for hole, net, label in pins:
            assert hole not in used, f'{part} and {used[hole]} use hole {hole}'
            used[hole] = part
            got = owner.get(hole)
            assert got == net, f'{part}.{label} at {hole}: expected {net}, trace says {got}'

    for net in TRACES:
        roots = {find(h) for part in PARTS.values() for h, n, _ in part if n == net}
        assert len(roots) == 1, f'net {net} is split into {len(roots)} pieces'
    print('netlist OK:', ', '.join(f'{n} {sum(1 for p in PARTS.values() for _, m, _ in p if m == n)} pins'
                                   for n in TRACES))


check()

# ---------------------------------------------------------------- drawing
P = 18                                   # px per 2.54 mm
MM = P / PITCH                           # px per mm
BW, BH = BOARD_W * MM, BOARD_H * MM      # board size in px
BX_TOP, BX_BOT, BY = 40, 40 + BW + 40, 104   # top-left corner of each board drawing
TOP = (BX_TOP + MARGIN_X * MM, BY + MARGIN_Y * MM)   # hole A1, component side
BOT = (BX_BOT + MARGIN_X * MM, BY + MARGIN_Y * MM)   # left-most hole column, solder side
out = []
w = out.append

# mounting hole centres in grid units (may be outside the hole grid)
MX = (MOUNT_INSET - MARGIN_X) / PITCH
MY = (MOUNT_INSET - MARGIN_Y) / PITCH
MOUNTS = [(MX, MY), (COLS - 1 - MX, MY), (MX, ROWS - 1 - MY), (COLS - 1 - MX, ROWS - 1 - MY)]


def letter(c):   # as printed on the board: A is the right-most column seen from the parts side
    return chr(65 + COLS - 1 - c)


def xy(view, c, r):
    ox, oy = TOP if view == 'top' else BOT
    cc = c if view == 'top' else COLS - 1 - c
    return ox + cc * P, oy + r * P


def board(view, title, sub):
    bx = BX_TOP if view == 'top' else BX_BOT
    w(f'<text class="t h" x="{bx}" y="{BY - 34}">{escape(title)}</text>')
    w(f'<text class="s" x="{bx}" y="{BY - 20}">{escape(sub)}</text>')
    w(f'<rect x="{bx}" y="{BY}" width="{BW:.1f}" height="{BH:.1f}" rx="4" fill="#e9d7a5" stroke="#b08d3c" stroke-width="1.2"/>')
    for c, r in MOUNTS:
        x, y = xy(view, c, r)
        w(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{MOUNT_D / 2 * MM:.1f}" fill="#f6f8fa" stroke="#8a6d2b" stroke-width="1.2"/>')
        w(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{2.4 * MM:.1f}" fill="none" stroke="#b08d3c" stroke-width="0.8" stroke-dasharray="2 2"/>')
    for c in range(COLS):
        x, y = xy(view, c, 0)
        w(f'<text class="g" x="{x}" y="{y - 0.72 * P:.1f}" text-anchor="middle">{letter(c)}</text>')
    for r in range(ROWS):
        x, y = xy(view, -0.75 if view == 'top' else COLS - 0.25, r)
        w(f'<text class="g" x="{x:.1f}" y="{y + 3}" text-anchor="middle">{r + 1}</text>')
    for c in range(COLS):
        for r in range(ROWS):
            x, y = xy(view, c, r)
            if view == 'top':
                w(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="2.4" fill="#8a6d2b"/>')
            else:
                w(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="5.4" fill="#d9a441" stroke="#b07d1e" stroke-width="0.8"/>'
                  f'<circle cx="{x:.1f}" cy="{y:.1f}" r="2" fill="#6b5420"/>')


def traces(view):
    for net, polys in TRACES.items():
        col = NET_COLOUR[net]
        for poly in polys:
            pts = ' '.join('%.1f,%.1f' % xy(view, c, r) for c, r in poly)
            if view == 'top':
                w(f'<polyline points="{pts}" fill="none" stroke="{col}" stroke-width="2" '
                  f'stroke-dasharray="4 3" stroke-linecap="round" stroke-linejoin="round" opacity="0.55"/>')
            else:
                w(f'<polyline points="{pts}" fill="none" stroke="{col}" stroke-width="5" '
                  f'stroke-linecap="round" stroke-linejoin="round"/>')


def joints():
    for part, pins in PARTS.items():
        for (c, r), net, _ in pins:
            x, y = xy('bot', c, r)
            if net is None:
                w(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="4.6" fill="#afb8c1" stroke="#6e7781" stroke-width="1"/>')
            else:
                w(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="5" fill="#d0d7de" stroke="#57606a" stroke-width="1.2"/>')


BANDS = {  # 4-band colour code, gold tolerance drawn separately
    '1 kΩ': ['#8b4513', '#1f2328', '#cf222e'],
    '10 kΩ': ['#8b4513', '#1f2328', '#e36209'],
    '4.7 kΩ': ['#d4a017', '#8250df', '#cf222e'],
}


def resistor(part, value, label_below=False):
    (a, _, _), (b, _, _) = PARTS[part]
    x1, y = xy('top', *a)
    x2, _ = xy('top', *b)
    w(f'<path d="M{x1},{y} L{x2},{y}" stroke="#8c959f" stroke-width="2"/>')
    bx, bl = (x1 + x2) / 2 - 22, 44
    w(f'<rect x="{bx}" y="{y - 6}" width="{bl}" height="12" rx="5" fill="#e6c98f" stroke="#8a6d2b" stroke-width="1"/>')
    for i, colour in enumerate(BANDS[value]):
        w(f'<rect x="{bx + 8 + i * 6}" y="{y - 6}" width="3.5" height="12" fill="{colour}"/>')
    w(f'<rect x="{bx + bl - 11}" y="{y - 6}" width="3.5" height="12" fill="#c69026"/>')
    for c in (x1, x2):
        w(f'<circle cx="{c}" cy="{y}" r="3" fill="#afb8c1" stroke="#57606a"/>')
    ly = y + 17 if label_below else y - 9
    w(f'<text class="lbl" x="{(x1 + x2) / 2}" y="{ly}" text-anchor="middle">{part} {escape(value)}</text>')


def header(part):
    pins = PARTS[part]
    xs = [xy('top', *h)[0] for h, _, _ in pins]
    ys = [xy('top', *h)[1] for h, _, _ in pins]
    x0, x1, y0, y1 = min(xs) - 8, max(xs) + 8, min(ys) - 8, max(ys) + 8
    w(f'<rect x="{x0}" y="{y0}" width="{x1 - x0}" height="{y1 - y0}" rx="2" fill="#24292f"/>')
    for x, y in zip(xs, ys):
        w(f'<rect x="{x - 2.5}" y="{y - 2.5}" width="5" height="5" fill="#d4a72c"/>')
    return x0, x1, y0, y1


def terminal(part, label):
    """2-way 5.08 mm screw terminal. Horizontal pins: wires enter from the bottom edge;
    vertical pins: from the right edge."""
    (a, _, la), (b, _, lb) = PARTS[part]
    xa, ya = xy('top', *a)
    xb, yb = xy('top', *b)
    if ya == yb:   # along the bottom edge
        x0, x1, y0, y1 = xa - 0.95 * P, xb + 0.95 * P, ya - 1.1 * P, ya + 1.75 * P
        w(f'<rect x="{x0}" y="{y0}" width="{x1 - x0}" height="{y1 - y0}" rx="3" fill="#3fa266" stroke="#1a7f37" stroke-width="1.2"/>')
        for x, l in ((xa, la), (xb, lb)):
            w(f'<circle cx="{x}" cy="{ya - 0.25 * P}" r="6.5" fill="#d0d7de" stroke="#57606a"/>'
              f'<path d="M{x - 4},{ya - 0.25 * P - 4} L{x + 4},{ya - 0.25 * P + 4}" stroke="#57606a" stroke-width="1.5"/>')
            w(f'<rect x="{x - 5.5}" y="{y1 - 8}" width="11" height="6" rx="1" fill="#1a5c37"/>')
            w(f'<text class="tiny" x="{x}" y="{ya + 0.72 * P}" text-anchor="middle" fill="#ffffff">{escape(l)}</text>')
        w(f'<text class="lbl" x="{(xa + xb) / 2}" y="{y0 - 4}" text-anchor="middle">{escape(label)}</text>')
    else:          # along the right edge
        x0, x1, y0, y1 = xa - 1.1 * P, xa + 1.75 * P, ya - 0.95 * P, yb + 0.95 * P
        w(f'<rect x="{x0}" y="{y0}" width="{x1 - x0}" height="{y1 - y0}" rx="3" fill="#3fa266" stroke="#1a7f37" stroke-width="1.2"/>')
        for y, l in ((ya, la), (yb, lb)):
            w(f'<circle cx="{xa + 0.25 * P}" cy="{y}" r="6.5" fill="#d0d7de" stroke="#57606a"/>'
              f'<path d="M{xa + 0.25 * P - 4},{y - 4} L{xa + 0.25 * P + 4},{y + 4}" stroke="#57606a" stroke-width="1.5"/>')
            w(f'<rect x="{x1 - 8}" y="{y - 5.5}" width="6" height="11" rx="1" fill="#1a5c37"/>')
            w(f'<text class="tiny" x="{xa - 0.7 * P}" y="{y + 3}" text-anchor="middle" fill="#ffffff">{escape(l[:4])}</text>')
        w(f'<text class="lbl" x="{x1 - 4}" y="{y0 - 5}" text-anchor="end">{escape(label)}</text>')


def component_side():
    board('top', 'Component side', 'parts on top · dashed lines are the wires underneath')
    traces('top')
    # XIAO on female headers
    xl, yt = xy('top', 2, 1)
    xr, yb = xy('top', 8, 7)
    mx0, mx1 = xl - 0.5 * P, xr + 0.5 * P
    my0, my1 = yt - 1.13 * P, yb + 1.13 * P
    for x in (xl, xr):
        w(f'<rect x="{x - 8}" y="{yt - 9}" width="16" height="{yb - yt + 18}" fill="#57606a"/>')
    w(f'<rect x="{mx0}" y="{my0}" width="{mx1 - mx0}" height="{my1 - my0}" rx="5" fill="#24292f" fill-opacity="0.9"/>')
    w(f'<rect x="{(mx0 + mx1) / 2 - 16}" y="{my0 - 5}" width="32" height="14" rx="5" fill="#afb8c1" stroke="#6e7781"/>')
    w(f'<rect x="{(mx0 + mx1) / 2 - 27}" y="{my0 + 20}" width="54" height="40" rx="2" fill="#57606a" fill-opacity="0.8"/>')
    w(f'<text x="{(mx0 + mx1) / 2}" y="{my0 + 37}" text-anchor="middle" font-size="9" font-weight="600" fill="#ffffff">XIAO</text>')
    w(f'<text x="{(mx0 + mx1) / 2}" y="{my0 + 49}" text-anchor="middle" font-size="9" fill="#ffffff">ESP32-C3</text>')
    w(f'<text x="{(mx0 + mx1) / 2}" y="{my1 - 6}" text-anchor="middle" font-size="8" fill="#afb8c1">U1 · USB-C up</text>')
    for (c, r), net, label in PARTS['U1']:
        x, y = xy('top', c, r)
        w(f'<circle cx="{x}" cy="{y}" r="2.8" fill="#d4a72c"/>')
        dx, anchor = (7, 'start') if c == 2 else (-7, 'end')
        fill = '#ffffff' if net else '#8c959f'
        w(f'<text class="tiny" x="{x + dx}" y="{y + 3}" text-anchor="{anchor}" fill="{fill}">{label}</text>')
    # J4 knob header, right-angle, pointing off the left edge
    x0, x1, y0, y1 = header('J4')
    for h, _, _ in PARTS['J4']:
        x, y = xy('top', *h)
        w(f'<path d="M{x - 8},{y} L{x - 20},{y}" stroke="#d4a72c" stroke-width="3"/>')
    w(f'<text class="lbl" x="{x0 - 14}" y="{y0 - 5}">J4 knob</text>')
    # J3 sensor header
    x0, x1, y0, y1 = header('J3')
    w(f'<text class="lbl" x="{(x0 + x1) / 2}" y="{y1 + 10}" text-anchor="middle">J3 DS18B20</text>')
    # W1: insulated wire on top, arching over the 1-Wire wire below
    xa, y = xy('top', 1, 9)
    xb, _ = xy('top', 6, 9)
    w(f'<path d="M{xa},{y} C{xa + 10},{y - 14} {xb - 10},{y - 14} {xb},{y}" fill="none" stroke="#cf222e" '
      f'stroke-width="3.5" stroke-linecap="round"/>')
    for x in (xa, xb):
        w(f'<circle cx="{x}" cy="{y}" r="3" fill="#afb8c1" stroke="#57606a"/>')
    w(f'<text class="lbl" x="{(xa + xb) / 2}" y="{y - 13}" text-anchor="middle">W1</text>')
    resistor('R1', '1 kΩ')
    resistor('R2', '10 kΩ')
    resistor('R3', '4.7 kΩ', label_below=True)
    # Q1 TO-92, flat face toward the top edge: E B C left to right (BC547)
    xe, y = xy('top', 15, 6)
    xc, _ = xy('top', 17, 6)
    xm = (xe + xc) / 2
    w(f'<path d="M{xm - 24},{y - 5} L{xm + 24},{y - 5} A25,25 0 0 1 {xm - 24},{y - 5} Z" fill="#24292f"/>')
    for (c, r), _, label in PARTS['Q1']:
        x, _ = xy('top', c, r)
        w(f'<circle cx="{x}" cy="{y}" r="2.4" fill="#afb8c1"/>')
        w(f'<text class="tiny" x="{x}" y="{y - 8}" text-anchor="middle">{label}</text>')
    w(f'<text class="lbl" x="{xm}" y="{y + 30}" text-anchor="middle">Q1 BC547</text>')
    w(f'<text class="tiny" x="{xm}" y="{y + 12}" text-anchor="middle" fill="#afb8c1">flat ↑</text>')
    # D1 axial Schottky lying along row 11, band (cathode) toward the left
    xk, y = xy('top', 10, 10)
    xa, _ = xy('top', 14, 10)
    w(f'<path d="M{xk},{y} L{xa},{y}" stroke="#8c959f" stroke-width="2"/>')
    w(f'<rect x="{(xk + xa) / 2 - 20}" y="{y - 6}" width="40" height="12" rx="5" fill="#24292f"/>')
    w(f'<rect x="{(xk + xa) / 2 - 20}" y="{y - 6}" width="6" height="12" fill="#d0d7de"/>')
    for x in (xk, xa):
        w(f'<circle cx="{x}" cy="{y}" r="3" fill="#afb8c1" stroke="#57606a"/>')
    w(f'<text class="lbl" x="{(xk + xa) / 2}" y="{y - 9}" text-anchor="middle">D1</text>')
    terminal('J1', 'J1 5 V in (optional)')
    # J2: two holes for the wires from the RJ12 panel jack in the enclosure's right wall
    for (c, r), _, l in PARTS['J2']:
        x, y = xy('top', c, r)
        w(f'<path d="M{x},{y} C{x + 14},{y} {x + 18},{y + 6} {x + 34},{y + 6}" fill="none" '
          f'stroke="{"#8250df" if l == "DIM+" else "#1f2328"}" stroke-width="3" stroke-linecap="round"/>')
        w(f'<circle cx="{x}" cy="{y}" r="3.4" fill="#afb8c1" stroke="#57606a"/>')
        w(f'<text class="tiny" x="{x - 6}" y="{y + 3}" text-anchor="end">{escape(l)}</text>')
    x, y = xy('top', 19, 8)
    w(f'<text class="lbl" x="{x + 4}" y="{y - 10}" text-anchor="middle">J2 to RJ12</text>')


def solder_side():
    board('bot', 'Solder side (board flipped left to right)', 'wires and solder joints · build from this view')
    xl, yt = xy('bot', 2, 1)
    xr, yb = xy('bot', 8, 7)
    w(f'<rect x="{min(xl, xr) - 0.5 * P}" y="{yt - 1.13 * P}" width="{abs(xr - xl) + P}" height="{yb - yt + 2.26 * P}" '
      f'rx="5" fill="none" stroke="#57606a" stroke-width="1.2" stroke-dasharray="5 4"/>')
    xm, _ = xy('bot', 5, 0)
    w(f'<text class="tiny" x="{xm}" y="{yt + 3.15 * P}" text-anchor="middle" fill="#57606a">XIAO</text>')
    w(f'<text class="tiny" x="{xm}" y="{yt + 3.65 * P}" text-anchor="middle" fill="#57606a">above</text>')
    traces('bot')
    joints()

    def tag(c, r, text, side, dy=3.5):
        x, y = xy('bot', c, r)
        dx, anchor = {'r': (8, 'start'), 'l': (-8, 'end')}[side]
        w(f'<text class="tiny" x="{x + dx}" y="{y + dy}" text-anchor="{anchor}">{escape(text)}</text>')
    for (c, r), net, label in PARTS['U1']:
        if net:
            tag(c, r, label, 'r' if c == 2 else 'l', dy=-5)
    for (c, r), _, label in PARTS['J4']:
        tag(c, r, label, 'l')
    for name, (c, r) in (('J4', (0, 2)), ('J3', (4, 13.65)), ('J1', (10, 13.65)), ('J2', (18.3, 9))):
        x, y = xy('bot', c, r)
        w(f'<text class="lbl" x="{x}" y="{y + 4}" text-anchor="middle">{name}</text>')
    for name, (c, r) in (('R1', (13, 3.55)), ('R2', (9, 8.55)), ('R3', (4, 9.55)), ('D1', (12, 10.5)),
                         ('Q1', (16, 7.55)), ('W1', (3.5, 8.55))):
        x, y = xy('bot', c, r)
        w(f'<text class="lbl" x="{x}" y="{y + 4}" text-anchor="middle" fill="#57606a">{name}</text>')


W = int(BX_BOT + BW + 40)
CARD_Y = int(BY + BH + 70)
CARD_H = 378
H = CARD_Y + CARD_H + 30
CARD_W = (W - 80 - 20) / 2
w(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" '
  f'font-family="system-ui, -apple-system, Segoe UI, Roboto, sans-serif" font-size="13">')
w('<title>Perfboard layout, one XIAO ESP32-C3 channel</title>')
w('<desc>A XIAO ESP32-C3 controller for one Mean Well driver on a 60 by 40 mm perfboard with 20 by 14 holes '
  '(A to T, 1 to 14) and four M2 mounting holes 56 by 36 mm apart. Component side: XIAO on female headers at the '
  'top left with USB-C at the top edge, knob header J4 on the left edge, DS18B20 header J3 and 5 V input terminal '
  'J1 (optional) along the bottom edge, two holes J2 for the RJ12 jack wires on the right edge, R1 1 kOhm, R2 10 kOhm, R3 4.7 kOhm, Q1 BC547 '
  'with its flat face toward the top edge, a Schottky diode D1 after J1 and one insulated wire W1. Solder side: the '
  'same board flipped left to right with every wire coloured by net.</desc>')
w('''<defs><style>
  .box{fill:#ffffff;stroke:#8c959f;stroke-width:1.2}
  .t{fill:#1f2328}
  .h{font-weight:600;font-size:14px}
  .s{fill:#57606a;font-size:11px}
  .g{fill:#8c959f;font-size:7.5px;font-family:ui-monospace, Consolas, monospace}
  .lbl{fill:#1f2328;font-size:9.5px;font-weight:600}
  .tiny{fill:#1f2328;font-size:7.5px;font-family:ui-monospace, Consolas, monospace}
</style></defs>''')
w(f'<rect width="{W}" height="{H}" fill="#f6f8fa" rx="12"/>')
w('<text class="t" x="40" y="30" font-weight="600" font-size="16">Perfboard prototype: one XIAO ESP32-C3, one driver</text>')
w('<text class="s" x="40" y="48">60 × 40 mm board, 20 × 14 holes, M2 mounting holes 56 × 36 mm apart (dashed circle: '
  'keep clear for the screw head). Letters as printed on the board, which read from the solder side.</text>')

component_side()
solder_side()

# legend
lx, ly = 40, int(BY + BH + 26)
w(f'<text class="s" x="{lx}" y="{ly}">Wires:</text>')
x = lx + 44
for net, name in NET_NAME:
    w(f'<path d="M{x},{ly - 4} L{x + 18},{ly - 4}" stroke="{NET_COLOUR[net]}" stroke-width="5" stroke-linecap="round"/>')
    w(f'<text class="s" x="{x + 24}" y="{ly}">{escape(name)}</text>')
    x += 24 + 7 * len(name) + 18
w(f'<text class="s" x="{lx}" y="{ly + 18}">Grey joints on the XIAO are unused pins: solder the header pin but run no wire to it. '
  'Resistor and diode bodies and the XIAO bridge over the wires below them.</text>')

# parts card
cy = CARD_Y
w(f'<rect class="box" x="40" y="{cy}" width="{CARD_W}" height="{CARD_H}" rx="8"/>')
w(f'<text class="t h" x="56" y="{cy + 24}">Parts</text>')
rows = [
    ('U1', 'Seeed XIAO ESP32-C3, on 2 × 1×7 female headers'),
    ('Q1', 'BC547 NPN, flat face toward the top edge'),
    ('', 'or 2N3904 / 2N7000: same holes, flat face toward'),
    ('', 'the bottom edge; with a 2N7000, R1 becomes 100 Ω'),
    ('R1', '1 kΩ ¼ W, PWM to base'),
    ('R2', '10 kΩ ¼ W, base to 3.3 V (light off at boot)'),
    ('R3', '4.7 kΩ ¼ W, 1-Wire pull-up'),
    ('J2', 'two holes: wires from the RJ12 panel jack (DIM+ / DIM−)'),
    ('J1', 'optional: 5.08 mm terminal, only to wire 5 V in'),
    ('D1', 'optional with J1: 1N5819, band toward the left'),
    ('J3', '1×3 pin header, DS18B20 (GND · DQ · VDD)'),
    ('J4', '1×5 right-angle header, knob (CLK · DT · SW · + · GND)'),
    ('W1', 'insulated wire on top, 3.3 V to J4 +'),
    ('', '60 × 40 mm perfboard, 20 × 14 holes; tinned wire'),
    ('', 'XIAO in columns L and R (USB lines up with the enclosure)'),
    ('', '4 × M2 × 4 mm screws to the enclosure base'),
]
y = cy + 46
for ref, text in rows:
    if ref:
        w(f'<text class="t" x="56" y="{y}" font-size="12" font-weight="600">{ref}</text>')
    w(f'<text class="t" x="92" y="{y}" font-size="12">{escape(text)}</text>')
    y += 21

# build card
bx = 40 + CARD_W + 20
w(f'<rect class="box" x="{bx}" y="{cy}" width="{CARD_W}" height="{CARD_H}" rx="8"/>')
w(f'<text class="t h" x="{bx + 16}" y="{cy + 24}">Build and check</text>')
steps = [
    ('1', 'Solder the two female headers first and plug the XIAO'),
    ('', 'in last, so it can come out for flashing or replacement.'),
    ('2', 'Lay the wires on the solder side as drawn. That view is'),
    ('', 'mirrored, so J4 is on the right when the board is flipped.'),
    ('', 'Keep the dashed circles round the mounting holes clear.'),
    ('3', 'Fit W1, R1–R3, Q1, the headers (and J1 + D1 if wanted).'),
    ('4', 'Before plugging in the XIAO, check with a meter:'),
    ('', 'no short between 5 V, 3.3 V and GND, and none between'),
    ('', 'neighbouring wires. J2 DIM+ to DIM− should read open.'),
    ('5', 'Power: 5 V USB supply into the XIAO through the back wall.'),
    ('6', 'J2: RJ12 wires. Phone cables are often reversed, so check'),
    ('', 'with a meter which far-end pin is DIM+. Never the LED output.'),
    ('7', 'Settings → Channels: tick Invert, Min % 8 (XLG) or 6 (HLG).'),
    ('', 'J4 + feeds a KY-040 module; a bare encoder leaves it free.'),
    ('', 'Relay: D7 is free; wire a module to it by hand if needed.'),
]
y = cy + 46
for n, text in steps:
    if n:
        w(f'<text class="t" x="{bx + 16}" y="{y}" font-size="12" font-weight="600">{n}</text>')
    w(f'<text class="t" x="{bx + 34}" y="{y}" font-size="12">{escape(text)}</text>')
    y += 21

w('</svg>')
with open(OUT, 'w', encoding='utf-8', newline='\n') as f:
    f.write('\n'.join(out) + '\n')
print('wrote', OUT, f'{W}x{H}')
