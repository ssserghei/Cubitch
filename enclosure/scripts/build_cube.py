"""Build or rebuild the Cubitch enclosure (run with freecadcmd).

Shape: a cube intersected with a sphere. Every face is a flat circle, the edges and corners are
the sphere ("rounded cube" / dice-sphere).

Coordinates: origin at the cube centre. +Z is the display face. The Kvadrat 2.0 board lies
parallel to the display face, close to the centre plane, components up (+Z). Its USB-C edge
touches the -Y wall. Case X = KiCad x - 51.5; case Y = BoardEdgeY + (51 - KiCad y).

Parts (the halves are printed in soft eTPU, 0.4 nozzle, 0.2 layers; the ring in a rigid plastic):
- CubeBack: back half, from the back face up to the board's top surface (SplitZ). Carries the
  ledges the board rests on, the inner lap of the joint and four posts for M3 screws that enter
  from behind: two beyond the antenna edge, two in the gaps beside the board near the USB side.
- CubeFront: front half with the display window. Tabs press the board onto the ledges, rails
  hold the GY-521 parallel to the -X face, four bosses carry M3 threaded inserts.
- DisplayRetainer: ring that holds the round display in its pocket, four M3 x 6 screws into inserts.

Creates enclosure/cad/cubitch_cube.FCStd on the first run. Later runs read the `Parameters`
sheet in that document and rebuild every shape.
"""
import json
import math
import os

import FreeCAD as App
import Part

try:
    HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
except NameError:
    HERE = os.getcwd()
HERE = os.environ.get("CUBE_DIR", HERE)
TARGET = os.path.join(HERE, "cad", "cubitch_cube.FCStd")

V = App.Vector

DEFAULTS = [
    ("Shape", None),
    ("CubeSize", 78.0), ("SphereDiameter", 106.0), ("Wall", 2.8),
    ("LapHeight", 3.0), ("LapClearance", 0.15),
    ("Board (Kvadrat 2.0, from the .kicad_pcb)", None),
    ("BoardWidth", 66.0), ("BoardDepth", 51.0), ("BoardThickness", 1.6), ("BoardTopZ", 0.8),
    ("BoardUsbGap", 0.3), ("BoardSideClearance", 0.2), ("BoardPress", 3.0),
    ("UsbX", -14.3), ("UsbAboveBoard", 1.63), ("UsbMouthInset", 0.5),
    ("UsbPlugWidth", 12.4), ("UsbPlugHeight", 6.5), ("UsbPlugClearance", 0.2), ("UsbCornerRadius", 2.0),
    ("Display (1.28in GC9A01, 12 pin)", None),
    ("DisplayDiameter", 35.6), ("DisplayThickness", 1.5), ("DisplayClearance", 0.2),
    ("DisplayWindow", 33.4), ("DisplaySkin", 1.2), ("DisplayTailWidth", 14.0), ("DisplayTailLength", 4.0),
    ("RetainerDiameter", 50.0), ("RetainerHole", 30.0), ("RetainerThickness", 4.4),
    ("RetainerPadRadius", 21.5), ("RetainerPadDiameter", 7.0), ("RetainerPadHeight", 2.0),
    ("RetainerInsertDepth", 4.0),
    ("Joint", None),
    ("ScrewX", 21.0), ("ScrewY", 24.0), ("ScrewPostDiameter", 10.0), ("ScrewHeadHole", 6.2),
    ("ScrewClearance", 3.4), ("ScrewPostEngage", 23.0), ("SideScrewX", 34.9), ("SideScrewY", -25.0),
    ("SideBossWidth", 9.5), ("SideBossReach", 5.2), ("SideBossHeight", 9.0),
    # Inserts on hand (thread x length x outside diameter): M3 x 3 x 4.2. Screws on hand: M3 x 6, 20 and 30.
    ("M3InsertHole", 4.0), ("M3InsertDepth", 8.0), ("M3ShortDepth", 5.0), ("PostFillet", 4.0), ("SidePostFillet", 2.5),
    ("FfcRecessWidth", 17.0), ("FfcRecessDepth", 1.0), ("FfcRecessHeight", 12.0),
    ("GY-521 (MPU6050) - measure yours", None),
    ("GyHeaderEdge", 21.2), ("GyDepth", 16.4), ("GyThickness", 1.6), ("GyClearance", 0.3),
    ("GyCenterY", -8.0), ("GyBottomAboveBoard", 14.5), ("GyBackGap", 2.0), ("GyRailStart", 2.0),
    ("Plug-in wiring, sizes read from a photo - measure yours", None),
    ("PinSocket", 8.5), ("PinSocketThickness", 2.54), ("PinSpacer", 2.5), ("WireBend", 4.5), ("PinStub", 2.0),
    ("DisplayPlugLength", 31.5), ("DisplayPlugWidth", 26.0), ("DisplayPlugThickness", 5.2),
    ("MAX98357A with a screw terminal, +X side of the battery", None),
    ("AmpWidth", 17.8), ("AmpLength", 19.4), ("AmpThickness", 1.6), ("AmpClearance", 0.2), ("AmpX0", 16.4), ("AmpY", 1.6),
    ("AmpBottomZ", -24.5), ("AmpTerminal", 10.0), ("AmpTerminalWidth", 8.0), ("AmpTerminalDepth", 8.0),
    ("INMP441 round board, +X face", None),
    ("MicDiameter", 14.0), ("MicThickness", 1.2), ("MicClearance", 0.2), ("MicY", 0.0), ("MicZ", 19.0),
    ("MicSeat", 2.4), ("MicHole", 3.0), ("MicLip", 0.4),
    ("Speaker mount on the back face, for FUET FS28DS0820-H9.4-R01 (LCSC C5156351)", None),
    ("SpkDiameter", 28.0), ("SpkFlange", 2.0), ("SpkDepth", 9.4), ("SpkSurround", 1.6),
    ("SpkSurroundDiameter", 25.6), ("SpkBasketDiameter", 26.2), ("SpkMagnetDiameter", 21.5), ("SpkMagnetHeight", 2.8),
    ("SpkSeat", 2.4), ("SpkSeatDiameter", 26.0), ("SpkPocketClearance", 0.2),
    ("SpkCollarWall", 2.0), ("SpkLipDiameter", 27.0), ("SpkLipLength", 1.2), ("SpkNotch", 8.0),
    ("SpkHole", 3.0), ("SpkHolePitch", 4.2), ("SpkGrilleRadius", 11.5),
    ("SpkGrooveWidth", 4.4), ("SpkGroovePitch", 6.0), ("SpkGrooveDepth", 1.6),
    ("Small speaker, glued into an insert that snaps into the same mount", None),
    ("MiniLength", 15.13), ("MiniWidth", 11.39), ("MiniHeight", 3.65), ("MiniClearance", 0.3),
    ("MiniWindowLength", 11.7), ("MiniWindowWidth", 8.0), ("MiniFloor", 1.0), ("MiniFrameWall", 1.6), ("MiniFrameHeight", 2.4),
    ("InsertClearance", 0.1),
    ("Battery: 21350 vape cell with tape and tabs, as in the gopro-box of xiao-wio-18650-tube-case", None),
    ("CellDiameter", 21.5), ("CellLength", 37.0), ("CellClearance", 0.4), ("CellX", -20.2), ("CellY", -2.0), ("CellZ", -17.4),
    ("CellClipWall", 2.4), ("CellClipAngle", 25.0),
    ("Charger and 3.3 V buck-boost board PCB_LED_G031J, on two posts over the amplifier", None),
    ("PwrDiameter", 30.0), ("PwrThickness", 1.6), ("PwrHolePitch", 25.4), ("PwrX", 15.4), ("PwrBottomZ", -12.0),
    ("PwrPostDiameter", 7.2), ("PwrPostFillet", 3.0), ("PwrHeader", 8.6),
    ("Rocker power switch in the +Y face, 15.12 x 10.57 mm bezel", None),
    ("SwX", 0.0), ("SwZ", -15.0), ("SwBezelLength", 15.12), ("SwBezelWidth", 10.57), ("SwBezelThickness", 1.6),
    ("SwBodyLength", 13.18), ("SwBodyWidth", 8.41), ("SwBodyDepth", 7.9), ("SwPinDepth", 13.4), ("SwRockerHeight", 3.4),
    ("SwRecess", 4.0), ("SwClearance", 0.1), ("SwPanel", 1.6), ("SwLatchRoom", 1.8), ("SwWall", 2.0),
    ("Button board (perfboard, 2 x tact 6x6x5)", None),
    ("BtnBoardLength", 38.1), ("BtnBoardWidth", 10.16), ("BtnBoardThickness", 1.6), ("BtnSpacing", 7.62),
    ("BtnSwitchHeight", 5.0), ("BtnScrewSpacing", 30.48), ("BtnScrewRow", 1.27), ("BtnStandoff", 7.0),
    ("BtnCapDiameter", 7.0), ("BtnCapClearance", 0.25), ("BtnFlangeDiameter", 9.0), ("BtnFlangeThickness", 1.0),
    ("BtnFlangeGap", 0.3), ("BtnCapRecess", 0.0), ("BtnPinHole", 1.6),
]

# Top-side courtyards from Kvadrat_2.0.kicad_pcb (KiCad x0, x1, y0, y1) and an assumed height.
# The ESP32 module uses its 18 x 25.5 body, not the antenna keep-out.
TOP_PARTS = [
    ("U1_ESP32", 41.0, 59.0, 1.4, 26.9, 3.2), ("U2_eMMC", 18.8, 32.3, 12.25, 27.25, 1.2),
    ("P1_USB", 31.88, 42.52, 41.58, 51.0, 3.3), ("J1_FPC", 43.53, 59.47, 44.2, 49.8, 2.2),
    ("J2_header", 19.16, 30.36, 47.1, 50.7, 11.0), ("J4_FTSH", 72.18, 79.55, 19.36, 29.27, 5.0),
    ("J11_FTSH", 72.18, 79.55, 8.37, 15.66, 5.0), ("SW1", 73.65, 80.35, 35.05, 44.15, 6.0),
    ("SW2", 21.65, 28.35, 35.05, 44.15, 6.0), ("U4_LDO", 65.34, 72.34, 34.62, 45.73, 2.5),
    ("U3", 35.6, 39.0, 35.1, 39.2, 1.3), ("Q1", 46.6, 50.0, 35.48, 39.32, 1.3),
    ("D1", 79.17, 80.63, 0.43, 3.39, 1.0), ("D2", 80.86, 82.33, 0.43, 3.39, 1.0), ("D3", 82.56, 84.03, 0.43, 3.39, 1.0),
    ("R26", 79.17, 80.63, 6.45, 9.4, 1.0), ("R27", 80.87, 82.33, 6.45, 9.4, 1.0), ("R28", 82.57, 84.03, 6.45, 9.4, 1.0),
    ("C6", 70.42, 73.38, 47.57, 49.03, 1.0), ("C7", 70.42, 73.38, 45.92, 47.38, 1.0),
    ("R1", 30.17, 31.63, 43.12, 46.08, 1.0), ("C12", 30.17, 31.63, 39.92, 42.88, 1.0),
    ("R13", 55.77, 57.23, 30.12, 33.08, 1.0), ("R6", 57.47, 58.93, 30.12, 33.08, 1.0),
    ("R23", 24.72, 27.68, 31.77, 33.23, 1.0), ("C8", 66.07, 69.03, 32.57, 34.03, 1.0),
    ("R12", 41.98, 44.94, 27.77, 29.23, 1.0), ("R3", 32.47, 33.93, 32.22, 35.18, 1.0),
    ("R2", 30.77, 32.23, 32.22, 35.18, 1.0), ("R11", 69.57, 71.03, 15.02, 17.98, 1.0),
    ("R7", 80.17, 81.63, 15.02, 17.98, 1.0), ("C22", 81.97, 83.43, 15.02, 17.98, 1.0),
    ("C1", 36.17, 37.63, 7.9, 10.87, 1.0), ("C2", 38.07, 39.53, 7.9, 10.87, 1.0),
    ("R10", 44.47, 45.93, 36.03, 38.99, 1.0),
]
BOTTOM_PARTS = [  # caps under the eMMC
    ("C3", 25.64, 28.61, 21.77, 23.23), ("C5", 26.09, 29.05, 13.87, 15.33), ("C10", 27.77, 29.23, 18.25, 21.21),
    ("C9", 21.97, 23.43, 16.75, 19.71), ("C11", 27.92, 30.88, 15.47, 16.93), ("C4", 22.54, 25.5, 21.77, 23.23),
]


def sheet_values(doc):
    found = doc.getObjectsByLabel("Parameters")
    if found:
        sheet = found[0]
    else:
        sheet = doc.addObject("Spreadsheet::Sheet", "Parameters")
        sheet.Label = "Parameters"
    row = 1
    while sheet.getContents("A%d" % row):
        row += 1
    for name, value in DEFAULTS:
        if value is None:
            if not any(sheet.getContents("A%d" % r) == name for r in range(1, row)):
                sheet.set("A%d" % row, name)
                row += 1
        elif not sheet.getCellFromAlias(name):
            sheet.set("A%d" % row, name)
            sheet.set("B%d" % row, str(value))
            sheet.setAlias("B%d" % row, name)
            row += 1
    doc.recompute()
    # Rows of parameters that no longer exist would only mislead.
    known = {name for name, _ in DEFAULTS}
    for r in range(1, row):
        if sheet.getContents("A%d" % r).lstrip("'") not in known:
            sheet.setAlias("B%d" % r, "")
            sheet.clear("A%d" % r)
            sheet.clear("B%d" % r)
            sheet.set("A%d" % r, "-")
    doc.recompute()
    values = {}
    for name, value in DEFAULTS:
        if value is not None:
            got = sheet.get(name)
            values[name] = float(getattr(got, "Value", got))
    return values


def box(x0, x1, y0, y1, z0, z1):
    x0, x1 = sorted((x0, x1))
    y0, y1 = sorted((y0, y1))
    z0, z1 = sorted((z0, z1))
    return Part.makeBox(x1 - x0, y1 - y0, z1 - z0, V(x0, y0, z0))


def cyl(r, z0, z1, x=0.0, y=0.0):
    return Part.makeCylinder(r, z1 - z0, V(x, y, z0), V(0, 0, 1))


def rounded_cube(half, radius):
    return Part.makeBox(2 * half, 2 * half, 2 * half, V(-half, -half, -half)).common(Part.makeSphere(radius))


class Geo:
    def __init__(self, p):
        self.p = p
        a = p["CubeSize"] / 2.0
        t = p["Wall"]
        rs = p["SphereDiameter"] / 2.0
        self.a, self.t, self.rs = a, t, rs
        self.q = a - t                      # inner wall plane
        self.zs = p["BoardTopZ"]            # split plane = board top surface
        self.zb = self.zs - p["BoardThickness"]
        self.edge_y = -(self.q - p["BoardUsbGap"])
        self.gap_x = self.q - p["BoardWidth"] / 2.0
        self.face_r = math.sqrt(rs * rs - a * a)
        self.inner_face_r = math.sqrt((rs - t) ** 2 - self.q ** 2)
        self.outer = rounded_cube(a, rs)
        self.inner = rounded_cube(self.q, rs - t)

    def kx(self, x):
        return x - 51.5

    def ky(self, y):
        return self.edge_y + (self.p["BoardDepth"] - y)

    # Wall features: n = distance inward from the inner wall plane, s = along the wall.
    def to3(self, side, n, s, z):
        q = self.q
        return {"-X": V(-q + n, s, z), "+X": V(q - n, s, z), "-Y": V(s, -q + n, z), "+Y": V(s, q - n, z)}[side]

    def wall_prism(self, side, prof, s0, s1):
        pts = [self.to3(side, n, s0, z) for n, z in prof]
        face = Part.Face(Part.makePolygon(pts + [pts[0]]))
        axis = V(0, 1, 0) if "X" in side else V(1, 0, 0)
        return face.extrude(axis * (s1 - s0))


PAD_ANGLES = (45, 135, 225, 315)      # retainer screws, clear of the display tail


def screw_xys(g):
    """Axes of the four M3 screws that close the case."""
    p = g.p
    return [(sx * p["ScrewX"], p["ScrewY"]) for sx in (-1, 1)] + side_screw_xys(g)


def side_screw_xys(g):
    return [(sx * g.p["SideScrewX"], g.p["SideScrewY"]) for sx in (-1, 1)]


def rooted_post(g, shell, x, y, r, z0, z1, radius):
    """An upright post (axis x, y) with a rounded foot where it grows out of the clean shell.

    Returns the post and its foot without the shell, to be fused into the half."""
    part = shell.fuse(cyl(r, z0, z1, x, y).common(g.outer))

    def on_post(e):
        a, b = e.FirstParameter, e.LastParameter
        for k in range(1, 8):
            v = e.valueAt(a + (b - a) * k / 8.0)
            if abs(math.hypot(v.x - x, v.y - y) - r) > 1e-3:
                return False
            if max(abs(v.x), abs(v.y), abs(v.z)) > g.q + 1e-3 or v.Length > g.rs - g.t + 1e-3:
                return False                                   # a seam on the outside
        flat_top = e.BoundBox.ZLength < 1e-3 and abs(e.BoundBox.ZMin) < g.q - 1.0
        line = e.BoundBox.XLength + e.BoundBox.YLength < 1e-3
        wall = min(abs(abs(v.x) - g.q), abs(abs(v.y) - g.q), abs(abs(v.z) - g.q), abs(v.Length - (g.rs - g.t)))
        return not flat_top and (not line or wall < 1e-3)
    out = part.removeSplitter()
    out = out.makeFillet(radius, [e for e in out.Edges if on_post(e)])
    assert out.isValid() and len(out.Solids) == 1 and out.Volume > part.Volume, ("post fillet", x, y)
    return out.cut(shell)


def mirrored(shape):
    return shape.mirror(V(0, 0, 0), V(1, 0, 0))


def shells(g):
    p = g.p
    c, h = p["LapClearance"], p["LapHeight"]
    big = 4 * g.a
    below = box(-big, big, -big, big, -big, g.zs)
    above = box(-big, big, -big, big, g.zs, big)
    lap_slab = box(-big, big, -big, big, g.zs, g.zs + h)
    shell = g.outer.cut(g.inner)
    mid = rounded_cube(g.a - g.t / 2.0, g.rs - g.t / 2.0)
    mid_c = rounded_cube(g.a - g.t / 2.0 - c, g.rs - g.t / 2.0 - c)
    back = shell.common(below).fuse(mid_c.cut(g.inner).common(lap_slab))
    front = shell.common(above).cut(mid.common(lap_slab))
    return back, front


def back_features(g, back):
    """Ledges under the board, edge stops, screw posts."""
    p = g.p
    zs, zb = g.zs, g.zb - 0.02
    gx, gy = g.gap_x, p["BoardUsbGap"]
    sc = p["BoardSideClearance"]
    adds = []
    # Ledges on the X walls: a lip beside the board edge and a shelf under it, 45 deg below.
    for side in ("-X", "+X"):
        lip = gx - sc
        shelf = gx + 2.0
        prof = [(-1.5, zs - 0.2), (lip, zs - 0.2), (lip, zb), (shelf, zb), (shelf, zb - 1.2),
                (-1.5, zb - 1.2 - (shelf + 1.5))]
        # On +X the ledges leave a gap for the amplifier, which drops in from above, and for its wires.
        for y in ((3.0, 24.0, 44.0) if side == "-X" else (0.8, 27.2, 44.0)):
            s = g.ky(y)
            adds.append(g.wall_prism(side, prof, s - 3.0, s + 3.0))
        # Stop beyond the antenna edge (KiCad y = 0): keeps the board against the USB wall.
        s0 = g.ky(0.0) + sc
        prof_stop = [(-1.5, zs - 0.2), (gx + 3.5, zs - 0.2), (gx + 3.5, zb - 1.2), (-1.5, zb - 1.2 - (gx + 5.0))]
        adds.append(g.wall_prism(side, prof_stop, s0, s0 + 2.5))
    # Ledges on the USB wall.
    shelf = gy + 2.0
    prof = [(-1.5, zb), (shelf, zb), (shelf, zb - 1.2), (-1.5, zb - 1.2 - (shelf + 1.5))]
    for x in (65.0, 22.0, 80.0):
        s = g.kx(x)
        adds.append(g.wall_prism("-Y", prof, s - 3.0, s + 3.0))
    # Screw posts from the back face; counterbore for the head from outside.
    r = p["ScrewPostDiameter"] / 2.0
    shell = back
    post = rooted_post(g, shell, p["ScrewX"], p["ScrewY"], r, -g.q - 1.0, zs, p["PostFillet"])
    adds += [post, mirrored(post)]
    # Side posts: the screw passes the gap between the board edge and the wall. Under the board the
    # post is full width and carries it; beside the board only the wall side of it remains.
    cuts = []
    # 0.5 mm further back than the lips, so the screw hole opens clearly towards the board edge.
    half = p["BoardWidth"] / 2.0 + sc + 0.5
    over = box(-half, half, -g.a, g.a, zb, g.a)
    post = rooted_post(g, shell, p["SideScrewX"], p["SideScrewY"], r, -g.a, zs, p["SidePostFillet"]).cut(over)
    adds += [post, mirrored(post)]
    for x, y in side_screw_xys(g):
        # The front boss takes the full wall here, so the inner lap is interrupted.
        w = p["SideBossWidth"] / 2.0 + p["LapClearance"]
        cuts.append(box(math.copysign(g.a, x), math.copysign(g.q - 1.0, x), y - w, y + w, zs, zs + p["LapHeight"] + 1))
    h, r = p["PwrHolePitch"] / 2.0, p["PwrPostDiameter"] / 2.0
    for y in (p["AmpY"] - h, p["AmpY"] + h):
        adds.append(rooted_post(g, shell, p["PwrX"], y, r, -g.q - 1.0, p["PwrBottomZ"], p["PwrPostFillet"]))
    for extra in (speaker_features(g), cell_features(g), amp_features(g), power_features(g), switch_features(g)):
        adds += extra[0]
        cuts += extra[1]
    for f in adds:
        back = back.fuse(f.common(g.outer))
    for f in cuts:
        back = back.cut(f)
    for x, y in screw_xys(g):
        back = back.cut(cyl(p["ScrewHeadHole"] / 2.0, -g.a - 1, zs - p["ScrewPostEngage"], x, y))
        back = back.cut(cyl(p["ScrewClearance"] / 2.0, -g.a - 1, zs + 1, x, y))
    return back


def front_features(g, front):
    p = g.p
    zs = g.zs
    c, h = p["LapClearance"], p["LapHeight"]
    mid = -g.t / 2.0 + 0.01
    adds, cuts = [], []
    # Tabs that press the board onto the ledges; 45 deg chamfer at the top end (prints face down).
    def tab(side, s, width, reach, height=8.0):
        prof = [(c, zs), (reach, zs), (reach, zs + height), (mid, zs + height + reach - mid),
                (mid, zs + h), (c, zs + h)]
        adds.append(g.wall_prism(side, prof, s - width / 2.0, s + width / 2.0))
    gx, gy, press = g.gap_x, p["BoardUsbGap"], p["BoardPress"]
    tab("-X", g.ky(8.0), 8.0, gx + press)
    tab("+X", g.ky(5.0), 2.6, gx + press)
    tab("-Y", g.kx(65.0), 8.0, gy + press)
    # GY-521 rails on the -X wall: the module stands parallel to the -X face and slides in from the split,
    # header edge last. The rails start above the header, so its socket hangs free towards the board.
    gl, gw, gt, gc = p["GyDepth"], p["GyHeaderEdge"], p["GyThickness"], p["GyClearance"]
    yc = p["GyCenterY"]
    z0 = zs + p["GyBottomAboveBoard"]
    z_top = z0 + gl + gc
    n0 = p["GyBackGap"]
    n1 = n0 + gt + gc
    depth = n1 + 1.5
    zr = z0 + p["GyRailStart"]
    rail = [(-1.5, zr), (depth, zr), (depth, z_top + 2.0), (-1.5, z_top + 2.0 + depth + 1.5)]
    half_in = gw / 2.0 - 1.0
    half_out = gw / 2.0 + gc / 2.0 + 2.5
    within = rounded_cube(g.a - 1.0, g.rs - 1.0)              # never reaches the outer surface
    adds.append(g.wall_prism("-X", rail, yc - half_out, yc - half_in).common(within))
    adds.append(g.wall_prism("-X", rail, yc + half_in, yc + half_out).common(within))
    cuts.append(g.wall_prism("-X", [(n0, z0 - 1), (n1, z0 - 1), (n1, z_top), (n0, z_top)],
                             yc - gw / 2.0 - gc / 2.0, yc + gw / 2.0 + gc / 2.0))
    # Screw bosses: columns from the front face down to the split, pilot hole for M3.
    post = rooted_post(g, front, p["ScrewX"], p["ScrewY"], p["ScrewPostDiameter"] / 2.0, zs, g.q + 1.0, p["PostFillet"])
    # The foot makes room for the display ring.
    post = post.cut(cyl(p["RetainerDiameter"] / 2.0 + 0.4, g.q - p["RetainerThickness"] - 1.0, g.q))
    adds += [post, mirrored(post)]
    # Side bosses over the board edge: full wall thickness, 45 deg taper at the top end.
    reach, hb = p["SideBossReach"], p["SideBossHeight"]
    prof = [(-g.t, zs), (reach, zs), (reach, zs + hb), (-1.0, zs + hb + reach + 1.0), (-g.t, zs + hb + reach + 1.0)]
    for x, y in side_screw_xys(g):
        w = p["SideBossWidth"] / 2.0
        adds.append(g.wall_prism("+X" if x > 0 else "-X", prof, y - w, y + w))
    # Holes for M3 heat-set inserts, open at the split.
    for x, y in screw_xys(g):
        cuts.append(cyl(p["M3InsertHole"] / 2.0, zs - 1, zs + p["M3InsertDepth"], x, y))
    # Display: window with a 45 deg chamfer outside, pocket for the glass and its FPC tail.
    win = p["DisplayWindow"] / 2.0
    skin = p["DisplaySkin"]
    cuts.append(cyl(win, g.a - skin - 1, g.a + 1))
    cuts.append(Part.makeCone(win, win + skin + 0.5, skin + 0.5, V(0, 0, g.a - skin), V(0, 0, 1)))
    rp = p["DisplayDiameter"] / 2.0 + p["DisplayClearance"]
    z_face = g.a - skin
    cuts.append(cyl(rp, g.q - 1.0, z_face))
    tw = p["DisplayTailWidth"] / 2.0
    cuts.append(box(-tw, tw, 0, -(rp + p["DisplayTailLength"]), g.q - 1.0, z_face))
    # Pads for the retainer screws.
    for ang in PAD_ANGLES:
        x = p["RetainerPadRadius"] * math.cos(math.radians(ang))
        y = p["RetainerPadRadius"] * math.sin(math.radians(ang))
        adds.append(cyl(p["RetainerPadDiameter"] / 2.0, g.q - p["RetainerPadHeight"], g.q + 0.5, x, y))
        cuts.append(cyl(p["M3InsertHole"] / 2.0, g.q - p["RetainerPadHeight"] - 1,
                        g.q - p["RetainerPadHeight"] + p["RetainerInsertDepth"], x, y))
    for extra in (button_features(g), mic_features(g)):
        adds += extra[0]
        cuts += extra[1]
    for f in adds:
        front = front.fuse(f.common(g.outer))
    for f in cuts:
        front = front.cut(f)
    return front


def speaker_features(g):
    """Snap-in collar for the speaker on the back face, holes, and sound grooves.

    The flange rests on a seat that leaves room for the surround; a lip in the soft plastic snaps over
    the flange. When the cube lies on this face the sound leaves through grooves that run out to the
    rounded edge. n = distance inward from the inner wall plane.
    """
    p = g.p
    seat = p["SpkSeat"]

    def disc(d, n0, n1, d1=None):
        if d1 is None:
            return cyl(d / 2.0, -g.q + n0, -g.q + n1)
        return Part.makeCone(d / 2.0, d1 / 2.0, n1 - n0, V(0, 0, -g.q + n0), V(0, 0, 1))

    groove = seat + p["SpkFlange"] + p["SpkPocketClearance"]
    tip = groove + p["SpkLipLength"]
    pocket = p["SpkDiameter"] + 2 * p["SpkPocketClearance"]
    adds = [disc(pocket + 2 * p["SpkCollarWall"], -1.0, tip)]
    cuts = [disc(p["SpkSeatDiameter"], 0.0, seat + 0.1), disc(pocket, seat, groove),
            disc(p["SpkLipDiameter"], groove - 0.1, tip + 1.0), disc(p["SpkLipDiameter"], tip - 0.8, tip + 0.01, pocket + 0.4)]
    # Solder tags and wires leave towards the amplifier.
    h = p["SpkNotch"] / 2.0
    cuts.append(box(11.0, 20.0, -h, h, -g.q + seat, -g.q + tip + 1.0))
    w, rg = p["SpkGrooveWidth"] / 2.0, p["SpkGrilleRadius"]
    for k in (-1.5, -0.5, 0.5, 1.5):
        y = k * p["SpkGroovePitch"]
        cuts.append(box(-g.a, g.a, y - w, y + w, -g.a - 1, -g.a + p["SpkGrooveDepth"]))
        for i in range(-4, 5):
            x = i * p["SpkHolePitch"]
            if math.hypot(x, y) <= rg:
                cuts.append(cyl(p["SpkHole"] / 2.0, -g.a - 1, -g.q + 0.5, x, y))
    return adds, cuts


def cell(g, extra=0.0, d0=0.0, d1=0.0):
    """The cell lies along Y beside the speaker; extra widens it, d0 and d1 lengthen its ends."""
    p = g.p
    y0 = p["CellY"] - p["CellLength"] / 2.0
    return Part.makeCylinder(p["CellDiameter"] / 2.0 + extra, p["CellLength"] + d0 + d1,
                             V(p["CellX"], y0 - d0, p["CellZ"]), V(0, 1, 0))


def cell_features(g):
    """Two soft clips on the floor that reach past the middle of the cell, and a stop at each end."""
    p = g.p
    c = p["CellClearance"]
    x, z = p["CellX"], p["CellZ"]
    r = p["CellDiameter"] / 2.0 + c
    ro = r + p["CellClipWall"]
    top = z + r * math.sin(math.radians(p["CellClipAngle"]))
    y0, y1 = p["CellY"] - p["CellLength"] / 2.0, p["CellY"] + p["CellLength"] / 2.0
    adds = []
    # Clear of the round speaker's collar bore.
    for ya, yb in ((-17.5, -13.0), (13.0, y1)):
        clip = Part.makeCylinder(ro, yb - ya, V(x, ya, z), V(0, 1, 0)).fuse(box(x - ro, x + ro, ya, yb, -g.q - 1.0, z))
        adds.append(clip.cut(cell(g, c, 5.0, 5.0)).cut(box(-g.a, g.a, ya - 1, yb + 1, top, g.a)))
    for ya, yb in ((y0 - 2.4, y0 - 0.4), (y1 + 0.4, y1 + 2.4)):
        adds.append(box(x - 5.0, x + 5.0, ya, yb, -g.q - 1.0, z - 4.0))
    return adds, []


def to_amp_side(p, shape):
    """Turn a shape drawn towards +Y to the +X wall, where the amplifier sits next to its wires (J4)."""
    shape = shape.copy()
    shape.rotate(V(0, 0, 0), V(0, 0, 1), -90)
    shape.translate(V(0, p["AmpY"], 0))
    return shape


def amp_features(g):
    """Two side brackets for the amplifier between the battery and the +X wall.

    The board lies flat, screw terminal down and towards the speaker, pin socket up. It rests on side
    ledges and clicks under two small lips.
    """
    p = g.p
    c, zb = p["AmpClearance"], p["AmpBottomZ"]
    hw, y0, y1 = p["AmpWidth"] / 2.0, p["AmpX0"], p["AmpX0"] + p["AmpLength"]
    zt = zb + p["AmpThickness"]
    ym = (y0 + y1) / 2.0
    adds, cuts = [], []
    for s in (-1, 1):
        # Drawn towards +Y. Open towards the wall; the pins at that end keep clear of the ledge.
        b = box(s * (hw - 1.5), s * (hw + c + 2.0), y0 - c - 2.0, y1 - 5.0, -g.q - 1.0, zt + 3.0)
        b = b.cut(box(-hw - c, hw + c, y0 - c, y1 + 5.0, zb, zt + 10.0))
        prof = [(s * (hw + c + 0.1), zt + 0.2), (s * (hw - 0.5), zt + 0.8), (s * (hw - 0.5), zt + 1.2), (s * (hw + c + 0.1), zt + 2.4)]
        pts = [V(x, ym - 3.0, z) for x, z in prof]
        b = b.fuse(Part.Face(Part.makePolygon(pts + [pts[0]])).extrude(V(0, 6.0, 0)))
        adds.append(to_amp_side(p, b))
    return adds, cuts


def power_features(g):
    """Two posts with inserts for the round charger and buck-boost board.

    They stand right outside the amplifier brackets and outside the collar of the round speaker, so both
    still go in and out from above once this board is unscrewed.
    """
    p = g.p
    x, zb = p["PwrX"], p["PwrBottomZ"]
    h = p["PwrHolePitch"] / 2.0
    y0, y1 = p["AmpY"] - h, p["AmpY"] + h
    adds = []                                                  # the posts themselves: back_features
    # Ribs against wobble in the soft plastic: one to the screw post of the case, one along the floor.
    sx, sy = 21.0, 24.0
    n = math.hypot(sx - x, sy - y1)
    ux, uy = (sx - x) / n, (sy - y1) / n
    pts = [V(x - uy, y1 + ux, -g.q - 1.0), V(x + uy, y1 - ux, -g.q - 1.0),
           V(sx + uy, sy - ux, -g.q - 1.0), V(sx - uy, sy + ux, -g.q - 1.0)]
    adds.append(Part.Face(Part.makePolygon(pts + [pts[0]])).extrude(V(0, 0, zb - 3.0 + g.q + 1.0)))
    pts = [V(x - 1.0, y0, -g.q - 1.0), V(x - 1.0, y0 - 9.0, -g.q - 1.0), V(x - 1.0, y0 - 9.0, -g.q + 1.0), V(x - 1.0, y0, zb - 3.0)]
    adds.append(Part.Face(Part.makePolygon(pts + [pts[0]])).extrude(V(2.0, 0, 0)))
    cuts = [cyl(p["M3InsertHole"] / 2.0, zb - p["M3ShortDepth"], zb + 1.0, x, y) for y in (y0, y1)]
    return adds, cuts


def switch_box(g, hx, hz, d0, d1):
    """Box centred on the power switch, d = depth from the outer +Y face."""
    p = g.p
    return box(p["SwX"] - hx, p["SwX"] + hx, g.a - d1, g.a - d0, p["SwZ"] - hz, p["SwZ"] + hz)


def switch_features(g):
    """Recessed seat for a snap-in rocker switch in the +Y face, opposite the USB-C side.

    The rocker stays below the face, so the cube can lie on it. Soft plastic alone holds spring latches
    badly: a sleeve grips the long sides of the body over its whole depth, and the latches at the short
    ends snap behind a thin panel.
    """
    p = g.p
    c, w, seat = p["SwClearance"], p["SwWall"], p["SwRecess"]
    bx, bz = p["SwBezelLength"] / 2.0 + 0.2, p["SwBezelWidth"] / 2.0 + 0.2
    hx, hz = p["SwBodyLength"] / 2.0 + c, p["SwBodyWidth"] / 2.0 + c
    end = seat + p["SwBodyDepth"]
    ox, oz = max(bx, hx + p["SwLatchRoom"]) + w, bz + w
    block = switch_box(g, ox, oz, g.t - 1.0, end)
    # The half prints on its back face: a 45 deg gusset carries the block.
    z0, y0, y1 = p["SwZ"] - oz, g.a - end, g.q + 1.0
    pts = [V(p["SwX"] - ox, y0, z0), V(p["SwX"] - ox, y1, z0), V(p["SwX"] - ox, y1, z0 - (y1 - y0))]
    block = block.fuse(Part.Face(Part.makePolygon(pts + [pts[0]])).extrude(V(2 * ox, 0, 0)))
    block = block.common(rounded_cube(g.a - 1.0, g.rs - 1.0))
    # Finger room: the pocket flares at 45 deg from the top of the bezel to the face.
    d = seat - p["SwBezelThickness"]
    def rect(e, depth):
        y = g.a - depth
        q = [V(p["SwX"] + s * (bx + e), y, p["SwZ"] + t * (bz + e)) for s, t in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
        return Part.makePolygon(q + [q[0]])
    flare = Part.makeLoft([rect(0.0, d), rect(d + 1.0, -1.0)], True, True)
    cuts = [switch_box(g, bx, bz, d - 0.01, seat), flare, switch_box(g, hx, hz, seat - 0.1, end + 1.0),
            switch_box(g, hx + p["SwLatchRoom"], 3.5, seat + p["SwPanel"], end + 1.0)]
    return [block], cuts


def mic_features(g):
    """Snap-in collar for the round microphone board on the +X wall, solder side to the wall."""
    p = g.p
    yc, zc, seat = p["MicY"], p["MicZ"], p["MicSeat"]

    def disc(d, n0, n1, d1=None):
        base, axis = V(g.q - n0, yc, zc), V(-1, 0, 0)
        if d1 is None:
            return Part.makeCylinder(d / 2.0, n1 - n0, base, axis)
        return Part.makeCone(d / 2.0, d1 / 2.0, n1 - n0, base, axis)

    pocket = p["MicDiameter"] + 2 * p["MicClearance"]
    lip = p["MicDiameter"] - 2 * p["MicLip"]
    groove = seat + p["MicThickness"] + 0.2
    tip = groove + 1.6
    outer = pocket + 4.0
    collar = disc(outer, -1.0, tip)
    # The front half prints display face down: a 45 deg gusset carries the collar.
    end = Part.Face(Part.Wire(Part.makeCircle(outer / 2.0, V(g.q - tip, yc, zc), V(1, 0, 0))))
    collar = collar.fuse(end.extrude(V(tip + 1.0, 0, tip + 1.0)))
    collar = collar.common(rounded_cube(g.a - 1.0, g.rs - 1.0))
    for c in (disc(pocket, 0.0, groove), disc(lip, groove - 0.1, tip + 30.0),
              disc(lip, tip - 0.8, tip + 0.01, pocket),
              # The square pin sockets reach past the round board.
              box(0, g.q - seat - 0.5, yc - 7.0, yc + 7.0, zc - 4.3, zc + 4.3)):
        collar = collar.cut(c)
    # The board rests on two arcs of its rim: the pin rows need room for their solder.
    ring = disc(pocket + 1.0, -1.0, seat).cut(disc(p["MicDiameter"] - 3.0, -2.0, seat + 1.0))
    collar = collar.fuse(ring.cut(box(0, 2 * g.a, yc - 20, yc + 20, zc - 4.0, zc + 4.0)))
    hole = Part.makeCylinder(p["MicHole"] / 2.0, g.t + 2.0, V(g.q - 0.5, yc, zc), V(1, 0, 0))
    return [collar], [hole]


def speaker_dummy(g):
    """The round speaker that the mount also takes."""
    p = g.p
    def disc(d, n0, n1):
        return cyl(d / 2.0, -g.q + n0, -g.q + n1)
    n = p["SpkSeat"] + 0.02
    back = n + p["SpkDepth"]
    s = disc(p["SpkSurroundDiameter"], n - p["SpkSurround"], n).fuse(disc(p["SpkDiameter"], n, n + p["SpkFlange"]))
    s = s.fuse(disc(p["SpkBasketDiameter"], n + p["SpkFlange"], back - p["SpkMagnetHeight"]))
    return s.fuse(disc(p["SpkMagnetDiameter"], back - p["SpkMagnetHeight"], back)).removeSplitter()


def speaker_insert(g):
    """Disc with the flange of the round speaker: it snaps into the same collar and carries the small one.

    The small speaker lies in a shallow tray, diaphragm to the holes, and is fixed with hot glue. The end
    of the tray towards the amplifier (+X) is open for its wires.
    """
    p = g.p
    c = p["InsertClearance"]
    z0 = -g.q + p["SpkSeat"] + 0.02
    zs = z0 + p["MiniFloor"]
    hx, hy = p["MiniWidth"] / 2.0 + p["MiniClearance"], p["MiniLength"] / 2.0 + p["MiniClearance"]
    w = p["MiniFrameWall"]
    top = zs + p["MiniFrameHeight"]
    part = cyl(p["SpkDiameter"] / 2.0 - c, z0, z0 + p["SpkFlange"]).fuse(box(-hx - w, hx + w, -hy - w, hy + w, z0, top))
    part = part.cut(box(-hx, hx, -hy, hy, zs, 0)).cut(box(-hx + 1.0, hx - 1.0, 0, hy + w + 1.0, zs, 0))
    wx, wy = p["MiniWindowWidth"] / 2.0, p["MiniWindowLength"] / 2.0
    part = part.cut(box(-wx, wx, -wy, wy, z0 - 1, zs + 1)).removeSplitter()
    part.rotate(V(0, 0, 0), V(0, 0, 1), -90)
    return part


def mini_speaker_dummy(g):
    p = g.p
    z = -g.q + p["SpkSeat"] + p["MiniFloor"] + 0.04
    x, y = p["MiniWidth"] / 2.0, p["MiniLength"] / 2.0
    return box(-y, y, -x, x, z, z + p["MiniHeight"])


def common_cuts(g, part):
    """Openings through both halves: USB-C, FFC recess."""
    p = g.p
    cl = p["UsbPlugClearance"]
    w = p["UsbPlugWidth"] + 2 * cl
    hgt = p["UsbPlugHeight"] + 2 * cl
    zc = g.zs + p["UsbAboveBoard"]
    hole = Part.makeBox(w, 12.0, hgt, V(p["UsbX"] - w / 2.0, -g.a - 6.0, zc - hgt / 2.0))
    r = min(p["UsbCornerRadius"], hgt / 2.0 - 0.01)
    hole = hole.makeFillet(r, [e for e in hole.Edges if abs(e.tangentAt(e.FirstParameter).y) > 0.99])
    part = part.cut(hole)
    fw = p["FfcRecessWidth"] / 2.0
    xc = g.kx(51.5)
    part = part.cut(g.wall_prism("-Y", [(-p["FfcRecessDepth"], g.zs - 0.5), (0.5, g.zs - 0.5),
                                        (0.5, g.zs + p["FfcRecessHeight"]),
                                        (-p["FfcRecessDepth"], g.zs + p["FfcRecessHeight"])], xc - fw, xc + fw))
    return part


def retainer(g):
    p = g.p
    z1 = g.q
    z0 = z1 - p["RetainerThickness"]
    ring = cyl(p["RetainerDiameter"] / 2.0, z0, z1).cut(cyl(p["RetainerHole"] / 2.0, z0 - 1, z1 + 1))
    tw = p["DisplayTailWidth"] / 2.0 + 0.5
    ring = ring.cut(box(-tw, tw, 0, -p["RetainerDiameter"], z0 - 1, z1 + 1))
    for ang in PAD_ANGLES:
        x = p["RetainerPadRadius"] * math.cos(math.radians(ang))
        y = p["RetainerPadRadius"] * math.sin(math.radians(ang))
        ring = ring.cut(cyl(p["RetainerPadDiameter"] / 2.0 + 0.3, z1 - p["RetainerPadHeight"] - 0.2, z1 + 1, x, y))
        ring = ring.cut(cyl(p["ScrewClearance"] / 2.0, z0 - 1, z1 + 1, x, y))
    # Room for the end of the button board.
    hl, hw, bt = p["BtnBoardLength"] / 2.0 + 0.5, p["BtnBoardWidth"] / 2.0 + 0.5, button_levels(g)[3]
    ring = ring.cut(placed(box(-hl, hl, -hw, hw, bt - 14.0, bt + 0.6)))
    return ring.removeSplitter()


def dummies(g):
    p = g.p
    d = {}
    hw = p["BoardWidth"] / 2.0
    d["Speaker"] = mini_speaker_dummy(g)
    d["SpeakerRound"] = speaker_dummy(g)
    d["Board"] = box(-hw, hw, g.edge_y, g.edge_y + p["BoardDepth"], g.zb, g.zs)
    comps = None
    for name, x0, x1, y0, y1, hgt in TOP_PARTS:
        b = box(g.kx(x0), g.kx(x1), g.ky(y0), g.ky(y1), g.zs, g.zs + hgt)
        comps = b if comps is None else comps.fuse(b)
    for name, x0, x1, y0, y1 in BOTTOM_PARTS:
        comps = comps.fuse(box(g.kx(x0), g.kx(x1), g.ky(y0), g.ky(y1), g.zb - 0.9, g.zb))
    d["BoardParts"] = comps
    # USB-C plug path from the receptacle mouth out through the wall.
    zc = g.zs + p["UsbAboveBoard"]
    mouth = g.ky(p["BoardDepth"] - p["UsbMouthInset"])
    # Overmold outside the board edge, with rounded corners like a real plug.
    pw, ph = p["UsbPlugWidth"] / 2.0, p["UsbPlugHeight"] / 2.0
    plug = box(p["UsbX"] - pw, p["UsbX"] + pw, g.edge_y - 0.05, -g.a - 20, zc - ph, zc + ph)
    plug = plug.makeFillet(p["UsbCornerRadius"] - p["UsbPlugClearance"],
                           [e for e in plug.Edges if abs(e.tangentAt(e.FirstParameter).y) > 0.99])
    d["UsbPlug"] = plug.fuse(box(p["UsbX"] - 4.2, p["UsbX"] + 4.2, mouth, g.edge_y, zc - 1.3, zc + 1.3))
    # Display glass with its tail.
    rd = p["DisplayDiameter"] / 2.0
    z_face = g.a - p["DisplaySkin"]
    d["Display"] = cyl(rd, z_face - p["DisplayThickness"], z_face).fuse(
        box(-5, 5, -rd + 1, -rd - 2.5, z_face - p["DisplayThickness"], z_face))
    # GY-521 in its rails.
    n0 = p["GyBackGap"] + p["GyClearance"] / 2.0
    z0 = g.zs + p["GyBottomAboveBoard"] + 0.1
    yc = p["GyCenterY"]
    ps, pt, wb = p["PinSocket"], p["PinSocketThickness"], p["WireBend"]
    hy = p["GyHeaderEdge"] / 2.0
    n1 = n0 + p["GyThickness"]
    d["GY521"] = box(-g.q + n0, -g.q + n1, yc - hy, yc + hy, z0, z0 + p["GyDepth"]).fuse(
        box(-g.q + n1, -g.q + n1 + 1.2, yc - 8, yc + 8, z0 + 4, z0 + p["GyDepth"] - 2)).fuse(
        box(-g.q + n1, -g.q + n1 + pt, yc - 8 * 1.27, yc + 8 * 1.27, z0 - ps, z0 + 1.0))
    d["GY521Wires"] = box(-g.q + n1, -g.q + n1 + pt, yc - 8 * 1.27, yc + 8 * 1.27, z0 - ps - wb, z0 - ps)
    d["Battery"] = cell(g)
    # Charger and buck-boost board, component side up: battery plug towards the cell, header (if fitted) down.
    x, y, zb = p["PwrX"], p["AmpY"], p["PwrBottomZ"] + 0.02
    zt = zb + p["PwrThickness"]
    pwr = cyl(p["PwrDiameter"] / 2.0, zb, zt, x, y)
    for s in (-1, 1):
        pwr = pwr.cut(cyl(1.5, zb - 1, zt + 1, x, y + s * p["PwrHolePitch"] / 2.0))

    def turned(shape, angle, px, py):
        shape.rotate(V(0, 0, 0), V(0, 0, 1), angle)
        shape.translate(V(x + px, y + py, 0))
        return shape
    # Micro-USB (not used in the cube) and the 1.25 mm battery connector, both over the rim.
    pwr = pwr.fuse(turned(box(-2.5, 3.3, -4.0, 4.0, zt, zt + 2.8), -30, 11.55, -6.67))
    pwr = pwr.fuse(turned(box(-2.6, 3.0, -2.1, 2.1, zt, zt + 3.5), 210, -10.6, -6.1))
    pwr = pwr.fuse(box(x - 5.0, x + 11.5, y - 9.5, y + 9.9, zt, zt + 1.5))
    pwr = pwr.fuse(box(x - 8.3, x - 5.7, y - 6.4, y + 6.4, zb - p["PwrHeader"], zb))
    pwr = pwr.fuse(box(x - 3.2, x + 11.5, y - 6.0, y + 6.0, zb - 1.8, zb))
    d["PowerBoard"] = pwr
    d["PowerWires"] = turned(box(3.05, 9.0, -2.1, 2.1, zt + 0.2, zt + 3.5), 210, -10.6, -6.1)
    # Rocker switch: bezel and rocker, body, two pins with their wires.
    seat = p["SwRecess"] - 0.02
    d["Switch"] = switch_box(g, p["SwBezelLength"] / 2.0, p["SwBezelWidth"] / 2.0, seat - p["SwBezelThickness"], seat).fuse(
        switch_box(g, 5.0, 3.0, seat - p["SwRockerHeight"], seat)).fuse(
        switch_box(g, p["SwBodyLength"] / 2.0, p["SwBodyWidth"] / 2.0, seat, seat + p["SwBodyDepth"])).fuse(
        switch_box(g, 4.0, 2.0, seat, seat + p["SwPinDepth"]))
    d["SwitchWires"] = switch_box(g, 5.0, 2.0, seat + p["SwPinDepth"], seat + p["SwPinDepth"] + 3.0)
    # MAX98357A: terminal down at the speaker end, 7-pin socket up at the wall end.
    hw, y0, y1 = p["AmpWidth"] / 2.0, p["AmpX0"], p["AmpX0"] + p["AmpLength"]
    zb = p["AmpBottomZ"] + 0.02
    zt = zb + p["AmpThickness"]
    tw = p["AmpTerminalWidth"] / 2.0
    d["Amp"] = box(-hw, hw, y0, y1, zb, zt).fuse(
        box(-tw, tw, y0, y0 + p["AmpTerminalDepth"], zb - p["AmpTerminal"], zb)).fuse(
        box(-8.6, 8.6, y1 - 3.0, y1 - 0.5, zb - p["PinStub"], zb)).fuse(
        box(-8.89, 8.89, y1 - 3.0, y1 - 3.0 + pt, zt, zt + p["PinSpacer"] + ps))
    top = zt + p["PinSpacer"] + ps
    d["AmpWires"] = box(-8.89, 8.89, y1 - 3.0, y1 - 3.0 + pt, top, top + wb)
    for n in ("Amp", "AmpWires"):
        d[n] = to_amp_side(p, d[n])
    # INMP441: two 3-pin sockets towards the middle of the cube.
    yc, zc = p["MicY"], p["MicZ"]
    x = g.q - p["MicSeat"] - 0.02
    x1 = x - p["MicThickness"]
    mic = Part.makeCylinder(p["MicDiameter"] / 2.0, p["MicThickness"], V(x, yc, zc), V(-1, 0, 0))
    wires = None
    for s in (-1, 1):
        ya, yb = yc + s * 3.8, yc + s * 6.35
        mic = mic.fuse(box(x, x + p["PinStub"], yc + s * 4.4, yc + s * 5.8, zc - 3.4, zc + 3.4))
        mic = mic.fuse(box(x1, x1 - p["PinSpacer"] - ps, ya, yb, zc - 3.81, zc + 3.81))
        w = box(x1 - p["PinSpacer"] - ps, x1 - p["PinSpacer"] - ps - wb, ya, yb, zc - 3.81, zc + 3.81)
        wires = w if wires is None else wires.fuse(w)
    d["Mic"], d["MicWires"] = mic, wires
    # Pin connector of the display cable, lying above the ESP32, clear of its antenna.
    l, w = p["DisplayPlugLength"] / 2.0, p["DisplayPlugWidth"]
    d["DisplayPlug"] = box(-l, l, -21.0, -21.0 + w, 9.0, 9.0 + p["DisplayPlugThickness"])
    return d


# Button board: a hand-wired perfboard with two 6 x 6 tact switches, under the sphere zone on the
# edge between the display face (+Z) and the +Y face. The sphere zones never touch the table, so
# the cube can lie on any face without pressing a button. User button (IO38) under a printed cap,
# Reset under a pin hole. Everything sits on the 2.54 mm grid of the perfboard: 15 x 4 holes, switch
# centres 3 steps apart, screws 6 steps either side of the user button, one half step off the middle.
# Local frame: X along the edge, Y across it, Z out along (0, 1, 1).
def button_frame():
    s = 1.0 / math.sqrt(2.0)
    m = App.Matrix(1, 0, 0, 0, 0, s, s, 0, 0, -s, s, 0, 0, 0, 0, 1)
    return App.Placement(m)


def button_levels(g):
    p = g.p
    x_cap = 0.0                                               # the user button is in the middle of the edge
    r_in = math.sqrt((g.rs - g.t) ** 2 - x_cap ** 2)          # inner sphere over the cap axis
    # Flat flange under a curved wall: its outer edge is the tightest point.
    # Near the edge the inner wall is also bounded by the two inner face planes (a V along the edge).
    rf = p["BtnFlangeDiameter"] / 2.0
    r_edge = math.sqrt((g.rs - g.t) ** 2 - (abs(x_cap) + rf) ** 2)
    r_planes = math.sqrt(2.0) * g.q - rf
    flange_top = min(r_in, r_edge, r_planes) - p["BtnFlangeGap"]
    act_top = flange_top - p["BtnFlangeThickness"]
    board_top = act_top - p["BtnSwitchHeight"]
    return x_cap, flange_top, act_top, board_top


def placed(shape):
    s = shape.copy()
    s.Placement = button_frame().multiply(s.Placement)
    return s


def button_features(g):
    """Additions and cuts for the front half."""
    p = g.p
    x_cap, flange_top, act_top, board_top = button_levels(g)
    adds, cuts = [], []
    hs = p["BtnScrewSpacing"] / 2.0
    # Standoffs end 0.8 mm into the wall at their outer edge, so they never show outside.
    ys = p["BtnScrewRow"]
    r_out = p["BtnStandoff"] / 2.0
    so_top = math.sqrt((g.rs - g.t) ** 2 - (hs + r_out) ** 2 - (ys + r_out) ** 2) + 0.8
    for sx in (-1, 1):
        adds.append(placed(cyl(p["BtnStandoff"] / 2.0, board_top, so_top, sx * hs, ys)))
        cuts.append(placed(cyl(p["M3InsertHole"] / 2.0, board_top - 1, board_top + p["M3ShortDepth"], sx * hs, ys)))
    # The board comes in from the middle of the cube: a notch in the screw bosses lets its ends pass.
    hl, hw = p["BtnBoardLength"] / 2.0 + 0.5, p["BtnBoardWidth"] / 2.0 + 0.5
    cuts.append(placed(box(-hl, hl, -hw, hw, board_top - 14.0, board_top)))
    slab = box(-hl, hl, -hw, hw, board_top - 0.1, board_top + 0.6)      # and only the standoffs touch it
    for sx in (-1, 1):
        slab = slab.cut(cyl(r_out, board_top - 1, board_top + 1, sx * hs, ys))
    cuts.append(placed(slab))
    cuts.append(placed(cyl(p["BtnCapDiameter"] / 2.0 + p["BtnCapClearance"], board_top + 2, g.rs + 2, x_cap, 0)))
    cuts.append(placed(cyl(p["BtnPinHole"] / 2.0, board_top + 2, g.rs + 2, x_cap + p["BtnSpacing"], 0)))
    return adds, cuts


def button_cap(g):
    p = g.p
    x_cap, flange_top, act_top, board_top = button_levels(g)
    cap = cyl(p["BtnCapDiameter"] / 2.0, act_top, g.rs + 1, x_cap, 0).fuse(
        cyl(p["BtnFlangeDiameter"] / 2.0, act_top, flange_top, x_cap, 0))
    rec = p["BtnCapRecess"]
    cap = placed(cap).common(rounded_cube(g.a - rec, g.rs - rec))
    return cap.removeSplitter()


def button_dummies(g):
    p = g.p
    x_cap, flange_top, act_top, board_top = button_levels(g)
    l, w, t = p["BtnBoardLength"] / 2.0, p["BtnBoardWidth"] / 2.0, p["BtnBoardThickness"]
    board = box(-l, l, -w, w, board_top - t, board_top)
    for x in (x_cap, x_cap + p["BtnSpacing"]):
        board = board.fuse(box(x - 3.0, x + 3.0, -3.0, 3.0, board_top, board_top + 3.5))
        board = board.fuse(cyl(1.75, board_top + 3.5, act_top, x, 0))
    return placed(board)


def main():
    if os.path.exists(TARGET):
        doc = App.openDocument(TARGET)
    else:
        os.makedirs(os.path.dirname(TARGET), exist_ok=True)
        doc = App.newDocument("cubitch_cube")
    p = sheet_values(doc)
    g = Geo(p)
    back, front = shells(g)
    back = common_cuts(g, back_features(g, back)).removeSplitter()
    front = common_cuts(g, front_features(g, front)).removeSplitter()
    shapes = {"CubeBack": back, "CubeFront": front, "DisplayRetainer": retainer(g), "ButtonCap": button_cap(g),
              "SpeakerInsert": speaker_insert(g)}
    shapes.update(dummies(g))
    shapes["ButtonBoard"] = button_dummies(g)
    for obj in list(doc.Objects):
        if obj.TypeId == "Part::Feature" and obj.Label not in shapes:
            doc.removeObject(obj.Name)
    for label, shape in shapes.items():
        found = doc.getObjectsByLabel(label)
        obj = found[0] if found else doc.addObject("Part::Feature", label)
        obj.Label = label
        obj.Shape = shape
    doc.recompute()
    for label in ("CubeBack", "CubeFront", "DisplayRetainer", "ButtonCap", "SpeakerInsert"):
        part = doc.getObjectsByLabel(label)[0].Shape
        assert part.isValid() and len(part.Solids) == 1, (label, part.isValid(), len(part.Solids))
    if doc.FileName:
        doc.save()
    else:
        doc.saveAs(TARGET)
    App.closeDocument(doc.Name)
    info = {"cube": p["CubeSize"], "sphere": p["SphereDiameter"], "face_circle": round(2 * g.face_r, 1),
            "inner_face_circle": round(2 * g.inner_face_r, 1), "board_edge_y": round(g.edge_y, 2),
            "board_side_gap": round(g.gap_x, 2), "volumes_cm3": {k: round(shapes[k].Volume / 1000, 1)
                                                                  for k in ("CubeBack", "CubeFront", "DisplayRetainer")}}
    print("BUILD_CUBE=" + json.dumps(info))


main()
