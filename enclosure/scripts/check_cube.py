"""Read-only geometry check of cad/cubitch_cube.FCStd (run with freecadcmd).

Passes only if the CUBE_CHECK= line prints. Geometry against envelope dummies, not a physical fit.
"""
import json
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
TOL = 1e-3

doc = App.openDocument(TARGET)
S = {o.Label: o.Shape for o in doc.Objects if hasattr(o, "Shape") and o.TypeId != "Spreadsheet::Sheet"}
sheet = doc.getObjectsByLabel("Parameters")[0]
P = {n: float(getattr(sheet.get(n), "Value", sheet.get(n))) for n in (
    "BoardTopZ", "ScrewPostEngage", "ScrewX", "ScrewY", "SideScrewX", "SideScrewY", "M3InsertHole")}
SCREWS = [(s * P["ScrewX"], P["ScrewY"]) for s in (-1, 1)] + [(s * P["SideScrewX"], P["SideScrewY"]) for s in (-1, 1)]
App.closeDocument(doc.Name)

printed = ["CubeBack", "CubeFront", "DisplayRetainer", "ButtonCap"]
dummy = ["Board", "BoardParts", "UsbPlug", "Display", "GY521", "BatteryReserve", "Speaker", "AmpReserve",
         "MicReserve", "ButtonBoard"]
report = {}
for name in printed:
    s = S[name]
    assert s.isValid() and len(s.Solids) == 1, name

pairs = [(a, b) for i, a in enumerate(printed) for b in printed[i + 1:]] + [(a, b) for a in printed for b in dummy]
for a, b in pairs:
    v = S[a].common(S[b]).Volume
    assert v < TOL, ("overlap", a, b, round(v, 4))

# Gaps that matter.
def gap(a, b):
    return round(S[a].distToShape(S[b])[0], 2)

report["board_to_back"] = gap("Board", "CubeBack")
report["parts_to_front"] = gap("BoardParts", "CubeFront")
report["parts_to_back"] = gap("BoardParts", "CubeBack")
report["display_to_retainer"] = gap("Display", "DisplayRetainer")
report["gy_to_front"] = gap("GY521", "CubeFront")
for r in ("BatteryReserve", "Speaker", "AmpReserve", "MicReserve"):
    report[r] = min(gap(r, "CubeBack"), gap(r, "CubeFront"))

# Sweeps: the front half lifts off (+Z); the GY-521 slides out
# towards the split; the board lifts out of the back half once the front is off.
def sweep_free(moving, fixed, step, n, ignore=0.0):
    m = S[moving].copy()
    worst = 0.0
    for _ in range(n):
        m.translate(step)
        for f in fixed:
            worst = max(worst, m.common(S[f]).Volume)
    return worst

board_all = S["Board"].fuse(S["BoardParts"])
S["BoardAll"] = board_all
report["board_lift_overlap"] = round(sweep_free("BoardAll", ["CubeBack"], V(0, 0, 1.0), 15), 4)
report["gy_slide_overlap"] = round(sweep_free("GY521", ["CubeFront"], V(0, 0, -1.0), 24), 4)
report["front_lift_overlap"] = round(sweep_free("CubeFront", ["CubeBack"], V(0, 0, 0.5), 20), 3)
assert report["board_lift_overlap"] < TOL
assert report["gy_slide_overlap"] < TOL
assert report["front_lift_overlap"] < TOL, report["front_lift_overlap"]
# Screws: M3 x 12 and its head must not touch the board, and every insert needs plastic around it.
def cyl(d, z0, z1, x, y):
    return Part.makeCylinder(d / 2.0, z1 - z0, V(x, y, z0))
for x, y in SCREWS:
    shank = cyl(3.0, P["BoardTopZ"] - P["ScrewPostEngage"], P["BoardTopZ"] - P["ScrewPostEngage"] + 12.0, x, y)
    head = cyl(5.5, -39.0, P["BoardTopZ"] - P["ScrewPostEngage"] - 0.01, x, y)
    for f in ("Board", "BoardParts", "GY521", "BatteryReserve", "Speaker", "AmpReserve", "MicReserve"):
        assert min(shank.distToShape(S[f])[0], head.distToShape(S[f])[0]) > 0.3, ("screw", x, y, f)
    for part, tool in (("CubeBack", shank), ("CubeBack", head)):
        assert tool.common(S[part]).Volume < TOL, ("screw hole", x, y, part)
    # A sleeve 1.2 mm thick around the insert hole is solid plastic over the insert length.
    z0 = P["BoardTopZ"]
    ring = cyl(P["M3InsertHole"] + 2.4, z0, z0 + 6.0, x, y).cut(cyl(P["M3InsertHole"], z0, z0 + 6.0, x, y))
    assert ring.cut(S["CubeFront"]).Volume < TOL, ("insert wall", x, y, ring.cut(S["CubeFront"]).Volume)
report["screws"] = len(SCREWS)
# M2.5 x 5 socket head screws (head 4.5 x 2.5) of the display ring and the button board.
def m25(point, axis, seat):
    """Head behind the seat plane, shank ahead of it."""
    base = point + axis * seat
    return (Part.makeCylinder(2.25, 2.49, base - axis * 2.5, axis), Part.makeCylinder(1.25, 5.0, base, axis))
edge = V(0, 1, 1).normalize()
small = [m25(V(x, y, 0), V(0, 0, 1), S["DisplayRetainer"].BoundBox.ZMin)
         for x, y in ((21.5 * a / 2 ** 0.5, 21.5 * b / 2 ** 0.5) for a in (-1, 1) for b in (-1, 1))]
board_back = min(v.Point.dot(edge) for v in S["ButtonBoard"].Vertexes)
small += [m25(V(x, 0, 0), edge, board_back) for x in (-12.5, 12.5)]
for head, shank in small:
    for f in ("CubeFront", "GY521", "Speaker", "AmpReserve", "MicReserve", "ButtonCap"):
        assert head.common(S[f]).Volume < TOL, ("M2.5 head", f)
        assert shank.common(S[f]).Volume < TOL, ("M2.5 shank", f)
report["small_screw_head_gap"] = round(min(h.distToShape(S["CubeFront"])[0] for h, _ in small), 2)
# The speaker snaps in from inside; only the soft lip may resist. It lifts off with the front half.
n_max = 0.0
sp = S["Speaker"].copy()
for _ in range(16):
    sp.translate(V(-0.5, 0, 0))
    n_max = max(n_max, sp.common(S["CubeFront"]).Volume)
report["speaker_lip_overlap"] = round(n_max, 1)
assert 5.0 < n_max < 60.0, n_max
report["speaker_lift_overlap"] = round(sweep_free("Speaker", ["CubeBack", "BoardAll"], V(0, 0, 1.0), 15), 4)
assert report["speaker_lift_overlap"] < TOL
fixed = [n for n in ("Board", "BoardParts", "GY521", "BatteryReserve", "AmpReserve", "MicReserve", "ButtonBoard", "Display")]
for n in fixed:
    assert S["Speaker"].common(S[n]).Volume < TOL, ("speaker", n)
report["speaker_to_board_parts"] = gap("Speaker", "BoardParts")
report["speaker_to_mic"] = gap("Speaker", "MicReserve")
# The button cap must travel 0.4 mm inwards without touching the wall, and the board must reach the
# actuators: cap flange to actuator top gap.
press = S["ButtonCap"].copy()
press.translate(V(0, -0.4, -0.4) * (1 / 2 ** 0.5))
report["cap_press_overlap"] = round(press.common(S["CubeFront"]).Volume, 4)
report["cap_to_switch"] = gap("ButtonCap", "ButtonBoard")
report["button_board_to_front"] = gap("ButtonBoard", "CubeFront")
assert report["cap_press_overlap"] < TOL
assert report["cap_to_switch"] < 0.05
print("CUBE_CHECK=" + json.dumps(report))
