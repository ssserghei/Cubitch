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



def printable_mesh(shape):
    """A closed manifold mesh and the number of overlaps left in it.

    Where a fillet runs out tangentially the mesher can leave facets that overlap by microns. The repair may
    open the mesh; then the unrepaired one is kept, provided that every overlap involves a sliver under 0.05 mm.
    """
    def closed(m):
        return m.isSolid() and not m.hasNonManifolds()

    def sliver(facet):
        a, b, c = (V(*q) for q in facet.Points)
        longest = max((b - a).Length, (c - b).Length, (a - c).Length)
        return longest < 1e-9 or 2 * facet.Area / longest < 0.05
    for linear, angular in ((0.03, 0.2), (0.02, 0.15)):
        mesh = MeshPart.meshFromShape(Shape=shape, LinearDeflection=linear, AngularDeflection=angular, Relative=False)
        mesh.harmonizeNormals()
        pairs = mesh.getSelfIntersections()
        if closed(mesh) and not pairs:
            return mesh, 0
        fixed = mesh.copy()
        fixed.fixSelfIntersections()
        fixed.removeNonManifolds()
        if closed(fixed) and not fixed.hasSelfIntersections():
            return fixed, 0
        if closed(mesh) and all(sliver(mesh.Facets[q[0]]) or sliver(mesh.Facets[q[1]]) for q in pairs):
            return mesh, len(pairs)
    return None, 0


os.makedirs(OUT, exist_ok=True)
doc = App.openDocument(TARGET)
report = {}
for label, rot in ROTATE.items():
    shape = doc.getObjectsByLabel(label)[0].Shape.copy()
    if rot is not None:
        shape.rotate(V(0, 0, 0), rot.Axis, rot.Angle * 180.0 / 3.141592653589793)
    bb = shape.BoundBox
    shape.translate(V(-(bb.XMin + bb.XMax) / 2.0, -(bb.YMin + bb.YMax) / 2.0, -bb.ZMin))
    mesh, slivers = printable_mesh(shape)
    assert mesh is not None, (label, "mesh not closed")
    path = os.path.join(OUT, FILES[label])
    mesh.write(path)
    report[FILES[label]] = {"facets": mesh.CountFacets, "sliver_overlaps": slivers, "volume_cm3": round(mesh.Volume / 1000, 2),
                            "size": [round(mesh.BoundBox.XLength, 1), round(mesh.BoundBox.YLength, 1), round(mesh.BoundBox.ZLength, 1)]}
App.closeDocument(doc.Name)
print("EXPORT_STL=" + json.dumps(report))
