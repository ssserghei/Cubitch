"""Run with freecad.exe, FreeCAD otherwise closed, from the enclosure folder: colours the cube
document, saves it with view data (a freecadcmd save drops it), writes pictures to renders/, quits.
"""
import os
import traceback

import FreeCAD as App
import FreeCADGui as Gui
import Part

HERE = os.environ.get("CUBE_DIR", os.getcwd())
TARGET = os.path.join(HERE, "cad", "cubitch_cube.FCStd")
RENDERS = os.path.join(HERE, "renders")
LOG = os.path.join(RENDERS, "gui.log")
V = App.Vector

STYLE = {
    "CubeBack": ((0.30, 0.50, 0.80), 0),
    "CubeFront": ((0.95, 0.55, 0.20), 0),
    "DisplayRetainer": ((0.95, 0.85, 0.30), 0),
    "Board": ((0.10, 0.45, 0.25), 0),
    "BoardParts": ((0.35, 0.35, 0.40), 0),
    "Display": ((0.08, 0.08, 0.12), 0),
    "GY521": ((0.15, 0.30, 0.70), 0),
    "Battery": ((0.30, 0.65, 0.35), 0),
    "Speaker": ((0.25, 0.25, 0.28), 0),
    "Amp": ((0.80, 0.30, 0.30), 0),
    "PowerBoard": ((0.13, 0.30, 0.55), 0),
    "Switch": ((0.92, 0.90, 0.82), 0),
    "Mic": ((0.30, 0.70, 0.70), 0),
    "SpeakerInsert": ((0.95, 0.85, 0.30), 0),
    "DisplayPlug": ((0.15, 0.15, 0.17), 0),
    "ButtonCap": ((0.85, 0.15, 0.20), 0),
    "ButtonBoard": ((0.10, 0.45, 0.25), 0),
}
PARTS = ("CubeBack", "CubeFront", "DisplayRetainer", "ButtonCap")


def look(view, direction, up=V(0, 0, 1)):
    back = V(*direction).normalize() * -1
    y = (up - back * up.dot(back)).normalize()
    x = y.cross(back)
    m = App.Matrix(x.x, y.x, back.x, 0, x.y, y.y, back.y, 0, x.z, y.z, back.z, 0, 0, 0, 0, 1)
    view.setCameraOrientation(App.Rotation(m).Q)
    Gui.updateGui()
    view.fitAll()
    for _ in range(3):
        Gui.updateGui()


def show_only(doc, labels):
    for obj in doc.Objects:
        vo = getattr(obj, "ViewObject", None)
        if vo is not None and obj.TypeId != "Spreadsheet::Sheet":
            vo.Visibility = obj.Label in labels


def snap(view, name, w=1400, h=1200):
    view.saveImage(os.path.join(RENDERS, name), w, h, "White")


os.makedirs(RENDERS, exist_ok=True)
PREFS = App.ParamGet("User parameter:BaseApp/Preferences/View")
ANIMATE = PREFS.GetBool("UseNavigationAnimations", True)
PREFS.SetBool("UseNavigationAnimations", False)
with open(LOG, "w", encoding="utf-8") as log:
    try:
        doc = App.openDocument(TARGET)
        for obj in doc.Objects:
            vo = getattr(obj, "ViewObject", None)
            style = STYLE.get(obj.Label)
            if vo is None or style is None:
                continue
            vo.ShapeColor = style[0]
            vo.Transparency = style[1]
            vo.DisplayMode = "Flat Lines" if obj.Label in PARTS else "Shaded"
        view = Gui.activeDocument().activeView()
        view.setCameraType("Orthographic")
        get = lambda n: doc.getObjectsByLabel(n)[0]
        iso = (-0.55, 0.7, -0.45)

        show_only(doc, PARTS + ("Display",))
        look(view, iso)
        snap(view, "cube_closed.png")
        look(view, (0.6, -0.55, -0.55))
        snap(view, "cube_closed_usb.png")
        look(view, (0.55, 0.6, 0.55))
        snap(view, "cube_closed_back.png")

        # Exploded: front half and retainer lifted.
        get("CubeFront").Placement.Base = V(0, 0, 45)
        get("Display").Placement.Base = V(0, 0, 45)
        get("DisplayRetainer").Placement.Base = V(0, 0, 25)
        show_only(doc, tuple(STYLE))
        look(view, (-0.55, 0.75, -0.35))
        snap(view, "cube_exploded.png", 1400, 1600)
        for n in ("CubeFront", "Display", "DisplayRetainer"):
            get(n).Placement.Base = V(0, 0, 0)

        # Back half with the board, from above.
        show_only(doc, ("CubeBack", "Board", "BoardParts", "Battery"))
        look(view, (-0.35, 0.45, -0.82))
        snap(view, "back_with_board.png")

        # Back half without the board: speaker, battery and the amplifier in its brackets.
        show_only(doc, ("CubeBack", "Speaker", "SpeakerInsert", "Battery", "Amp", "PowerBoard", "Switch"))
        look(view, (0.55, 0.45, -1.0))
        snap(view, "back_modules.png")

        # Front half from inside: tabs, GY-521 rails, screw bosses, display pocket.
        show_only(doc, ("CubeFront", "GY521", "DisplayRetainer", "Mic"))
        look(view, (-0.35, 0.45, 0.82), up=V(0, 1, 0))
        snap(view, "front_inside.png")

        # Button board under the edge between the display face and the +Y face.
        show_only(doc, ("CubeFront", "ButtonCap", "ButtonBoard", "DisplayRetainer"))
        look(view, (0.25, -0.75, -0.6), up=V(0, 1, 1))
        snap(view, "buttons_inside.png")
        show_only(doc, PARTS + ("Display",))
        look(view, (0.3, -0.7, -0.65))
        snap(view, "buttons_outside.png")

        # Speaker face with the sound holes.
        show_only(doc, PARTS + ("Display",))
        look(view, (-0.5, 0.45, 0.75))
        snap(view, "speaker_grille.png")

        # Sections through the USB-C (X = UsbX) and through the screw (X = ScrewX).
        temps = []
        for label, x in (("SecUSB", -14.3), ("SecScrew", 20.0), ("SecSidescrew", 34.9), ("SecButton", -5.3)):
            half = Part.makeBox(200, 200, 200, V(x, -100, -100))
            for n in ("CubeBack", "CubeFront", "DisplayRetainer", "Board", "BoardParts", "Display", "GY521",
                      "Battery", "Speaker", "SpeakerInsert", "Amp", "PowerBoard", "Switch", "Mic", "DisplayPlug", "ButtonCap", "ButtonBoard"):
                o = doc.addObject("Part::Feature", label + n)
                o.Shape = get(n).Shape.common(half)
                o.ViewObject.ShapeColor = STYLE[n][0]
                o.ViewObject.DisplayMode = "Shaded"
                temps.append(o)
            show_only(doc, tuple(o.Label for o in temps if o.Label.startswith(label)))
            look(view, (1, 0, 0), up=V(0, 0, 1))
            snap(view, "section_%s.png" % label[3:].lower(), 1400, 1400)
        # Section through the speaker, along X.
        half = Part.makeBox(200, 200, 200, V(-100, 0, -100))
        for n in ("CubeBack", "CubeFront", "DisplayRetainer", "Board", "BoardParts", "Display", "Speaker", "SpeakerInsert", "Battery"):
            o = doc.addObject("Part::Feature", "SecSpeaker" + n)
            o.Shape = get(n).Shape.common(half)
            o.ViewObject.ShapeColor = STYLE[n][0]
            o.ViewObject.DisplayMode = "Shaded"
            temps.append(o)
        show_only(doc, tuple(o.Label for o in temps if o.Label.startswith("SecSpeaker")))
        look(view, (0, 1, 0), up=V(0, 0, 1))
        snap(view, "section_speaker.png", 1400, 1400)
        for o in temps:
            doc.removeObject(o.Name)

        show_only(doc, PARTS + ("Display",))
        look(view, iso)
        doc.save()
        log.write("saved\n")
        App.closeDocument(doc.Name)
    except Exception:
        log.write(traceback.format_exc())
    finally:
        PREFS.SetBool("UseNavigationAnimations", ANIMATE)
        log.flush()
Gui.getMainWindow().close()
