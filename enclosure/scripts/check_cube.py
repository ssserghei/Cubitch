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
    "BoardTopZ", "ScrewPostEngage", "ScrewX", "ScrewY", "SideScrewX", "SideScrewY", "M3InsertHole",
    "M3ShortDepth", "BtnStandoff", "RetainerThickness", "AmpY", "PwrX", "PwrBottomZ", "PwrHolePitch", "PwrThickness")}
SCREWS = [(s * P["ScrewX"], P["ScrewY"]) for s in (-1, 1)] + [(s * P["SideScrewX"], P["SideScrewY"]) for s in (-1, 1)]
App.closeDocument(doc.Name)

printed = ["CubeBack", "CubeFront", "DisplayRetainer", "ButtonCap", "SpeakerInsert"]
dummy = ["Board", "BoardParts", "UsbPlug", "Display", "GY521", "Battery", "PowerBoard", "PowerWires", "Switch", "SwitchWires", "Speaker", "Amp", "AmpWires",
         "Mic", "MicWires", "GY521Wires", "DisplayPlug", "ButtonBoard"]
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
for r in ("Battery", "Speaker", "Amp", "Mic"):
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
# Screws: M3 x 30 and its head must not touch the board, and every insert needs plastic around it.
def cyl(d, z0, z1, x, y):
    return Part.makeCylinder(d / 2.0, z1 - z0, V(x, y, z0))
for x, y in SCREWS:
    shank = cyl(3.0, P["BoardTopZ"] - P["ScrewPostEngage"], P["BoardTopZ"] - P["ScrewPostEngage"] + 30.0, x, y)
    head = cyl(5.5, -39.0, P["BoardTopZ"] - P["ScrewPostEngage"] - 0.01, x, y)
    for f in ("Board", "BoardParts", "GY521", "Battery", "Speaker", "Amp", "Mic"):
        assert min(shank.distToShape(S[f])[0], head.distToShape(S[f])[0]) > 0.3, ("screw", x, y, f)
    for part, tool in (("CubeBack", shank), ("CubeBack", head)):
        assert tool.common(S[part]).Volume < TOL, ("screw hole", x, y, part)
    # A sleeve 1.2 mm thick around the insert hole is solid plastic over the insert length.
    z0 = P["BoardTopZ"]
    ring = cyl(P["M3InsertHole"] + 2.4, z0, z0 + 6.0, x, y).cut(cyl(P["M3InsertHole"], z0, z0 + 6.0, x, y))
    assert ring.cut(S["CubeFront"]).Volume < TOL, ("insert wall", x, y, ring.cut(S["CubeFront"]).Volume)
report["screws"] = len(SCREWS)
# M3 x 6 socket head screws (head 5.5 x 3) of the display ring and the button board.
def m3x6(point, axis, seat):
    """Head behind the seat plane, shank ahead of it."""
    base = point + axis * seat
    return (Part.makeCylinder(2.75, 2.99, base - axis * 3.0, axis), Part.makeCylinder(1.5, 6.0, base, axis))
edge = V(0, 1, 1).normalize()
small = [m3x6(V(x, y, 0), V(0, 0, 1), S["DisplayRetainer"].BoundBox.ZMin)
         for x, y in ((21.5 * a / 2 ** 0.5, 21.5 * b / 2 ** 0.5) for a in (-1, 1) for b in (-1, 1))]
board_back = min(v.Point.dot(edge) for v in S["ButtonBoard"].Vertexes)
row = V(0, 1, -1).normalize() * 1.27
small += [m3x6(V(x, 0, 0) + row, edge, board_back) for x in (-15.24, 15.24)]
pwr = [m3x6(V(P["PwrX"], P["AmpY"] + k * P["PwrHolePitch"] / 2, 0), V(0, 0, -1), -P["PwrBottomZ"] - P["PwrThickness"] - 0.02) for k in (-1, 1)]
for head, shank in pwr:
    for f in ("CubeBack", "PowerBoard", "Board", "BoardParts", "Amp", "AmpWires", "Battery"):
        assert head.common(S[f]).Volume < TOL and shank.common(S[f]).Volume < TOL, ("power board screw", f)
for k in (-1, 1):
    x, y, z = P["PwrX"], P["AmpY"] + k * P["PwrHolePitch"] / 2, P["PwrBottomZ"]
    wall = cyl(P["M3InsertHole"] + 2.4, z - 4.0, z, x, y).cut(cyl(P["M3InsertHole"], z - 4.0, z, x, y))
    assert wall.cut(S["CubeBack"]).Volume < TOL, "power board insert wall"
report["power_board_lift_overlap"] = round(sweep_free("PowerBoard", ["CubeBack", "Battery", "Amp", "AmpWires"], V(0, 0, 1.0), 15), 4)
assert report["power_board_lift_overlap"] < TOL
report["power_board_to_amp"] = gap("PowerBoard", "Amp")
report["power_board_to_round_speaker"] = gap("PowerBoard", "SpeakerRound")
report["power_board_to_board"] = min(gap("PowerBoard", "Board"), gap("PowerBoard", "BoardParts"))
for head, shank in small:
    for f in ("CubeFront", "GY521", "Speaker", "Amp", "Mic", "ButtonCap"):
        assert head.common(S[f]).Volume < TOL, ("M3 head", f)
        assert shank.common(S[f]).Volume < TOL, ("M3 shank", f)
report["small_screw_tips_to_outside"] = []
hull = Part.makeBox(78, 78, 78, V(-39, -39, -39)).common(Part.makeSphere(53.0))
for head, shank in small + pwr:
    assert head.common(S["CubeFront"].fuse(S["CubeBack"])).Volume < TOL, "M3 head in the case"
    assert shank.common(S["CubeFront"].fuse(S["CubeBack"])).Volume < TOL, "hole too short for M3 x 6"
    report["small_screw_tips_to_outside"].append(round(shank.distToShape(hull.Shells[0])[0], 2))
heads = [h for h, _ in small]
for h in heads:
    assert all(h.common(S[n]).Volume < TOL for n in ("ButtonBoard", "DisplayRetainer", "Display", "DisplayPlug")), "M3 head on a part"
report["small_screw_head_gap"] = round(min(h.distToShape(S["CubeFront"])[0] for h, _ in small), 2)
# The insert with the small speaker and the round speaker use the same collar: each snaps in past the lip.
for n in ("CubeBack", "Battery", "PowerBoard", "PowerWires", "Amp", "Board", "BoardParts"):
    assert S["SpeakerRound"].common(S[n]).Volume < TOL, ("round speaker", n)
for n in ("SpeakerInsert", "SpeakerRound"):
    m, worst = S[n].copy(), 0.0
    for _ in range(16):
        m.translate(V(0, 0, 0.5))
        worst = max(worst, m.common(S["CubeBack"]).Volume)
    report[n + "_lip_overlap"] = round(worst, 1)
    assert 5.0 < worst < 60.0, (n, worst)
report["speaker_lift_overlap"] = round(sweep_free("Speaker", ["CubeBack", "SpeakerInsert"], V(0, 0, 0.5), 16), 4)
assert report["speaker_lift_overlap"] < TOL
report["round_speaker_to_battery"] = gap("SpeakerRound", "Battery")
# The cell snaps past the clip lips and leaves upwards, leaning away from the board ledges.
report["battery_clip_overlap"] = round(sweep_free("Battery", ["CubeBack"], V(0.25, 0, 1.0), 25), 1)
assert 5.0 < report["battery_clip_overlap"] < 250.0, report["battery_clip_overlap"]
m = S["Battery"].copy()
m.translate(V(3.0, 0, 12.0))
for _ in range(20):
    m.translate(V(0, 0, 1.0))
    assert m.common(S["CubeBack"]).Volume < TOL, "battery path"
for n in ("Speaker", "Battery"):
    for m in ("Board", "BoardParts", "Speaker", "Battery"):
        assert n == m or S[n].common(S[m]).Volume < TOL, (n, m)
# Nothing inside may share space with anything else, plugs and wire bends included.
report["module_gaps"] = {}
for i, n in enumerate(dummy):
    for m in dummy[i + 1:]:
        if {n, m} in ({"Board", "BoardParts"}, {"Board", "UsbPlug"}, {"BoardParts", "UsbPlug"}):
            continue
        v = S[n].common(S[m]).Volume
        assert v < TOL, ("modules", n, m, round(v, 3))
        d = gap(n, m)
        if 0 < d < 2.0 and m != n + "Wires":
            report["module_gaps"][n + "-" + m] = d
# Plugged-in modules leave their mounts; only soft lips may resist.
for n, part, step, limit in (("Amp", "CubeBack", V(0, 0, 0.5), 20.0), ("Mic", "CubeFront", V(-0.5, 0, 0), 40.0)):
    m, worst = S[n].copy(), 0.0
    for _ in range(24):
        m.translate(step)
        worst = max(worst, m.common(S[part]).Volume)
    report[n + "_lip_overlap"] = round(worst, 1)
    assert 0.5 < worst < limit, (n, worst)
# The switch goes in from outside and stays below the face the cube may lie on.
report["switch_below_face"] = round(39.0 - S["Switch"].BoundBox.YMax, 2)
assert report["switch_below_face"] > 0.3
assert sweep_free("Switch", ["CubeBack"], V(0, 1.0, 0), 20) < TOL, "switch path"
report["switch_to_case"] = gap("Switch", "CubeBack")
report["switch_wires_gaps"] = {n: gap("SwitchWires", n) for n in dummy if n != "Switch" and gap("SwitchWires", n) < 8.0}
report["speaker_to_battery"] = gap("Speaker", "Battery")
report["battery_to_board_parts"] = gap("Battery", "BoardParts")
report["battery_to_board"] = gap("Battery", "Board")
report["battery_to_amp"] = gap("Battery", "Amp")
report["plastic_in_front_of_speaker"] = gap("SpeakerRound", "CubeBack")
# The button cap must travel 0.4 mm inwards without touching the wall, and the board must reach the
# actuators: cap flange to actuator top gap.
press = S["ButtonCap"].copy()
press.translate(V(0, -0.4, -0.4) * (1 / 2 ** 0.5))
report["cap_press_overlap"] = round(press.common(S["CubeFront"]).Volume, 4)
report["cap_to_switch"] = gap("ButtonCap", "ButtonBoard")
report["button_board_to_front"] = gap("ButtonBoard", "CubeFront")
# Clearance around the button board: to every other part, and to the case beyond its two standoffs.
report["button_board_gaps"] = {n: gap("ButtonBoard", n) for n in printed + dummy
                               if n not in ("CubeFront", "ButtonCap", "ButtonBoard") and gap("ButtonBoard", n) < 8.0}
pads = [Part.makeCylinder(P["BtnStandoff"] / 2 + 0.5, 30.0, V(x, 0, 0) + row + edge * (board_back + 1.0), edge) for x in (-15.24, 15.24)]
free = S["CubeFront"].cut(pads[0]).cut(pads[1])
report["button_board_to_case"] = round(S["ButtonBoard"].distToShape(free)[0], 2)
assert report["button_board_to_case"] > 0.3
slide = S["ButtonBoard"].copy()
worst = 0.0
for _ in range(12):
    slide.translate(edge * -1.0)
    worst = max(worst, slide.common(S["CubeFront"]).Volume, slide.common(S["DisplayRetainer"]).Volume)
report["button_board_slide_overlap"] = round(worst, 4)
assert worst < TOL
assert report["cap_press_overlap"] < TOL
assert report["cap_to_switch"] < 0.05
print("CUBE_CHECK=" + json.dumps(report))
