# Cubitch enclosure

A 78 mm cube cut by a 106 mm sphere: every face is a flat circle (Ø71.8), the edges and corners
are the sphere. The round 1.28" display sits in the centre of one face. Parametric FreeCAD model,
built by script. Status: first model, checked against envelope dummies only. **Not printed.**

<p>
  <img src="renders/cube_closed.png" width="32%" alt="Closed, display face up">
  <img src="renders/cube_closed_usb.png" width="32%" alt="USB-C side">
  <img src="renders/cube_exploded.png" width="30%" alt="Exploded">
</p>
<p>
  <img src="renders/back_with_board.png" width="32%" alt="Back half with the board">
  <img src="renders/front_inside.png" width="32%" alt="Front half from inside">
  <img src="renders/section_screw.png" width="30%" alt="Section through a screw">
</p>
<p>
  <img src="renders/buttons_outside.png" width="32%" alt="Button cap and reset hole on the edge">
  <img src="renders/buttons_inside.png" width="32%" alt="Button board from inside">
  <img src="renders/section_button.png" width="30%" alt="Section through the button">
</p>

## Layout

Axes: origin at the centre, +Z is the display face, the USB-C is on the -Y face.

- **Board (Kvadrat 2.0, 66 × 51 mm).** Parallel to the display, top surface at Z = +0.8, components
  towards the display. The board decides the size: its USB edge must touch a wall, and its corners
  must stay inside the sphere. Corner clearance to the sphere is about 1.4 mm; a vertical pin header
  on J2 (11 mm tall) would leave 0.7 mm.
- **Back half (`CubeBack`)** carries the board on wall ledges, with lips that locate its edges and two
  stops beyond the antenna edge that hold it against the USB wall. Below the board is free space:
  the reserve shown is a 103450 LiPo (50 × 34 × 10).
- **Front half (`CubeFront`)**: display window Ø33.4 with a 45° outer chamfer, pocket for the glass
  (Ø35.6 × 1.5) and its FPC tail towards the USB side. Four tabs press the board onto the ledges.
  **GY-521** slides into rails on the inside of the -X face, parallel to it, so the MPU6050 axes match
  the cube faces. Reserves for a 20 mm speaker, the MAX98357A and the INMP441 are drawn as dummies;
  they have no openings or mounts yet.
- **Joint.** The halves meet at the board's top surface with a 3 mm lap inside the 2.8 mm wall. Two
  M3 screws enter from the back face (heads in Ø6.2 counterbores) through posts into bosses of the
  front half. On the USB side two sprung tongues with 0.5 mm barbs snap into the front half.
- **USB-C:** a plug-sized opening (12.8 × 6.9, r = 2) through the -Y wall; the plug reaches the receptacle.
- **Buttons.** A hand-wired perfboard, 30 × 10 mm, with two 6 × 6 × 5 mm tact switches 10 mm apart,
  sits under the sphere zone on the edge between the display face and the +Y face (opposite the
  USB-C). The sphere zones never touch the table, so the cube can lie on any face without pressing
  anything. The user button (IO38) is under a printed cap (Ø7, flush with the surface, flange
  inside). Reset is under a Ø1.6 pin hole, pressed with a paper clip. The board hangs on two
  standoffs 25 mm apart (two M2 × 5 self-tapping screws from inside); the switches face outwards.
- **Display retainer:** a ring that presses the display into its pocket, held by three M2 × 5
  self-tapping screws into pads on the front wall.

## Print

PETG, 0.4 mm nozzle, 0.2 mm layers, as the XIAO/Wio cases. Files in `stl/` are already in print
orientation and were checked `manifold = yes` with `prusa-slicer-console --info`. Not sliced yet.

| File | Orientation | Supports |
|---|---|---|
| `cubitch_back.stl` | back face down | none expected: the sphere leaves the face at about 47° from vertical; ledges are chamfered 45° |
| `cubitch_front.stl` | display face down | none expected: same sphere angle, the window chamfer prints as a 45° overhang |
| `cubitch_display_retainer.stl` | flat | none |
| `cubitch_button_cap.stl` | flange down | none |

About 96 cm³ of plastic in total, so roughly 110–120 g with solid walls. Print the retainer first:
it shows whether the clearances suit the printer.

## Hardware

- 2 × M3 × 12 screws (machine or self-tapping) for the halves.
- 5 × M2 × 5 self-tapping screws: three for the display retainer, two for the button board.
- Button board: perfboard 30 × 10 mm, two tact switches 6 × 6 × 5 mm (actuator 5 mm above the
  board), centres 10 mm apart, M2 holes 25 mm apart on the board's centre line.

## Assembly

1. Put the display into its pocket, tail towards the USB side, fold the FPC through the retainer slot
   and screw the retainer on.
2. Drop the button cap into its hole from inside and screw the button board on, switches outwards.
3. Slide the GY-521 into its rails, header edge towards the open end, and wire it to J2.
4. Lay the board into the back half, USB-C into its opening first.
5. Put the front half on, USB side first so the tongues click in, then fit the two screws from the back.

## Rebuild and check

```powershell
cd D:\GitHub\SSSoft_Projects\Cubitch\enclosure
& "D:\Program Files\FreeCAD 1.1\bin\freecadcmd.exe" scripts\build_cube.py | Select-String 'BUILD_CUBE='
& "D:\Program Files\FreeCAD 1.1\bin\freecadcmd.exe" scripts\check_cube.py | Select-String 'CUBE_CHECK='
& "D:\Program Files\FreeCAD 1.1\bin\freecadcmd.exe" scripts\export_stl.py | Select-String 'EXPORT_STL='
Start-Process "D:\Program Files\FreeCAD 1.1\bin\freecad.exe" -ArgumentList "$PWD\scripts\render_cube.py" -WorkingDirectory $PWD -Wait
```

All dimensions are in the `Parameters` sheet of `cad/cubitch_cube.FCStd`; the build reads them and
rebuilds every shape. A script has passed only if its marker line prints. The check covers overlaps
between the printed parts and with the dummies (board and component envelopes from the KiCad
courtyards, display, GY-521, USB plug, reserves), the board lifting out, the GY-521 sliding out and
the front half lifting off (only the snap barbs may interfere). It is not a physical fit.

## Open

- Measure the GY-521 (`GyLength`, `GyWidth`): 21.2 × 16.4 mm is assumed. It is held by its rails
  only; a drop of glue may be needed.
- The button cap rattles about 0.3 mm when not pressed; a softer feel needs a test print.
- Openings for the speaker and the microphone, and mounts for the amplifier, mic and battery.
- The snap tongues (1.1 mm, 0.5 mm barb) are untested.
- The two M3 screws sit about 6 mm beside the ESP32 antenna keep-out; nylon screws are the safe choice.
