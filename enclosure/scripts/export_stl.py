"""Export the printed parts to stl/, each turned to its print orientation (run with freecadcmd).

CubeBack: back face on the bed. CubeFront: display face on the bed. DisplayRetainer: flat, pad
pockets up. A mesh that is not a closed solid is refused and the old file stays.
"""
import json
import os

import FreeCAD as App
import Mesh
import MeshPart

try:
    HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
except NameError:
    HERE = os.getcwd()
HERE = os.environ.get("CUBE_DIR", HERE)
TARGET = os.path.join(HERE, "cad", "cubitch_cube.FCStd")
OUT = os.path.join(HERE, "stl")
V = App.Vector

ROTATE = {"CubeBack": None, "CubeFront": App.Rotation(V(1, 0, 0), 180), "DisplayRetainer": None,
          "SpeakerInsert": None, "ButtonCap": App.Rotation(V(1, 0, 0), 45)}
FILES = {"CubeBack": "cubitch_back.stl", "CubeFront": "cubitch_front.stl", "DisplayRetainer": "cubitch_display_retainer.stl",
         "ButtonCap": "cubitch_button_cap.stl", "SpeakerInsert": "cubitch_speaker_insert.stl"}

os.makedirs(OUT, exist_ok=True)
doc = App.openDocument(TARGET)
report = {}
for label, rot in ROTATE.items():
    shape = doc.getObjectsByLabel(label)[0].Shape.copy()
    if rot is not None:
        shape.rotate(V(0, 0, 0), rot.Axis, rot.Angle * 180.0 / 3.141592653589793)
    bb = shape.BoundBox
    shape.translate(V(-(bb.XMin + bb.XMax) / 2.0, -(bb.YMin + bb.YMax) / 2.0, -bb.ZMin))
    mesh = MeshPart.meshFromShape(Shape=shape, LinearDeflection=0.02, AngularDeflection=0.15, Relative=False)
    mesh.harmonizeNormals()
    if not mesh.isSolid() or mesh.hasNonManifolds() or mesh.hasSelfIntersections():
        mesh.fixSelfIntersections()
        mesh.removeNonManifolds()
    ok = mesh.isSolid() and not mesh.hasNonManifolds()
    assert ok, (label, "mesh not closed")
    path = os.path.join(OUT, FILES[label])
    mesh.write(path)
    report[FILES[label]] = {"facets": mesh.CountFacets, "volume_cm3": round(mesh.Volume / 1000, 2),
                            "size": [round(mesh.BoundBox.XLength, 1), round(mesh.BoundBox.YLength, 1), round(mesh.BoundBox.ZLength, 1)]}
App.closeDocument(doc.Name)
print("EXPORT_STL=" + json.dumps(report))
