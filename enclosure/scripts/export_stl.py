"""Export the printed parts to stl/, each turned to its print orientation (run with freecadcmd).

CubeBack: back face on the bed. CubeFront: display face on the bed. DisplayRetainer: flat, pad
pockets up. A mesh that is not a closed solid is refused and the old file stays.
"""
import json
import os

import FreeCAD as App
import Mesh
import MeshPart
import Part

try:
    HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
except NameError:
    HERE = os.getcwd()
HERE = os.environ.get("CUBE_DIR", HERE)
TARGET = os.path.join(HERE, "cad", "cubitch_cube.FCStd")
OUT = os.path.join(HERE, "stl")
V = App.Vector

ROTATE = {"CubeBack": None, "TestPiece": None, "CubeFront": App.Rotation(V(1, 0, 0), 180), "DisplayRetainer": None,
          "SpeakerInsert": None, "ButtonCap": App.Rotation(V(1, 0, 0), 45)}
FILES = {"TestPiece": "cubitch_test_piece.stl", "CubeBack": "cubitch_back.stl", "CubeFront": "cubitch_front.stl", "DisplayRetainer": "cubitch_display_retainer.stl",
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


def test_piece(doc):
    """Small eTPU test print: the switch seat cut out of the real back half, and two insert posts beside it.

    The posts repeat the case screw boss (thick wall, deep hole) and the power board post (thinnest wall).
    """
    sheet = doc.getObjectsByLabel("Parameters")[0]

    def p(name):
        got = sheet.get(name)
        return float(getattr(got, "Value", got))
    z0, z1 = p("SwZ") - 13.0, p("SwZ") + 10.0
    piece = doc.getObjectsByLabel("CubeBack")[0].Shape.common(Part.makeBox(26.0, 20.0, z1 - z0, V(p("SwX") - 13.0, 20.0, z0)))
    t = p("Wall")
    piece = piece.fuse(Part.makeBox(36.0, 36.5, t, V(p("SwX") - 18.0, 1.5, z0)))
    top = z0 + t + 13.0
    for x, d, depth, foot in ((-8.0, p("ScrewPostDiameter"), p("M3InsertDepth"), p("PostFillet")),
                              (10.0, p("PwrPostDiameter"), p("M3ShortDepth"), p("PwrPostFillet"))):
        x, y, r = x + p("SwX"), 11.0, d / 2.0
        plate = Part.makeBox(40.0, 40.0, t, V(x - 20.0, y - 20.0, z0))
        post = plate.fuse(Part.makeCylinder(r, top - z0, V(x, y, z0))).removeSplitter()
        ring = [e for e in post.Edges if abs(e.BoundBox.XLength - d) < 1e-3 and abs(e.BoundBox.ZMax - z0 - t) < 1e-3
                and e.BoundBox.ZLength < 1e-3]
        post = post.makeFillet(foot, ring).cut(plate)
        piece = piece.fuse(post).cut(Part.makeCylinder(p("M3InsertHole") / 2.0, depth + 1.0, V(x, y, top - depth)))
    piece = piece.removeSplitter()
    assert piece.isValid() and len(piece.Solids) == 1, "test piece"
    switch = doc.getObjectsByLabel("Switch")[0].Shape
    assert piece.common(switch).Volume < 1e-3, "switch in the test piece"
    return piece


os.makedirs(OUT, exist_ok=True)
doc = App.openDocument(TARGET)
report = {}
for label, rot in ROTATE.items():
    shape = test_piece(doc) if label == "TestPiece" else doc.getObjectsByLabel(label)[0].Shape.copy()
    if rot is not None:
        shape.rotate(V(0, 0, 0), rot.Axis, rot.Angle * 180.0 / 3.141592653589793)
    bb = shape.BoundBox
    shape.translate(V(-(bb.XMin + bb.XMax) / 2.0, -(bb.YMin + bb.YMax) / 2.0, -bb.ZMin))
    mesh, slivers = printable_mesh(shape)
    assert mesh is not None, (label, "mesh not closed")
    bb = mesh.BoundBox                                         # the box of the shape can be too large
    mesh.translate(-(bb.XMin + bb.XMax) / 2.0, -(bb.YMin + bb.YMax) / 2.0, -bb.ZMin)
    path = os.path.join(OUT, FILES[label])
    mesh.write(path)
    report[FILES[label]] = {"facets": mesh.CountFacets, "sliver_overlaps": slivers, "volume_cm3": round(mesh.Volume / 1000, 2),
                            "size": [round(mesh.BoundBox.XLength, 1), round(mesh.BoundBox.YLength, 1), round(mesh.BoundBox.ZLength, 1)]}
App.closeDocument(doc.Name)
print("EXPORT_STL=" + json.dumps(report))
