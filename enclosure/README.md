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
<p>
  <img src="renders/speaker_grille.png" width="32%" alt="Sound holes and grooves on the back face">
  <img src="renders/section_speaker.png" width="32%" alt="Section through the speaker">
  <img src="renders/back_modules.png" width="32%" alt="Speaker, battery and amplifier in the back half">
</p>

## Layout

Axes: origin at the centre, +Z is the display face, the USB-C is on the -Y face.

- **Board (Kvadrat 2.0, 66 × 51 mm).** Parallel to the display, top surface at Z = +0.8, components
  towards the display. The board decides the size: its USB edge must touch a wall, and its corners
  must stay inside the sphere. Corner clearance to the sphere is about 1.4 mm; a vertical pin header
  on J2 (11 mm tall) would leave 0.7 mm.
- **Back half (`CubeBack`)** carries the board on wall ledges, with lips that locate its edges and two
  stops beyond the antenna edge that hold it against the USB wall. The battery and the speaker sit
  below the board.
- **Front half (`CubeFront`)**: display window Ø33.4 with a 45° outer chamfer, pocket for the glass
  (Ø35.6 × 1.5) and its FPC tail towards the USB side. Four tabs press the board onto the ledges.
  **GY-521** slides into rails on the inside of the -X face, parallel to it, so the MPU6050 axes match
  the cube faces; its header edge points at the board and the plugged-in socket hangs free.
- **Microphone (INMP441, round Ø14)** snaps into a collar on the inside of the +X face behind a Ø3 hole,
  soldered pin ends towards the wall, sockets towards the middle.
- **Amplifier (MAX98357A with a screw terminal)** clicks into two brackets in the back half between the
  speaker and the +X face (on the right with the USB-C towards you and the display up): terminal down and
  towards the speaker, pin socket up. Its wires go straight up past the board edge to J4, about 30 mm.
- **Plug-in wiring.** Every module keeps its pin socket (8.5 mm) and 4.5 mm for the wires behind it. The
  12-pin connector of the display cable (31.5 × 26 × 5.2 mm with its heat-shrink) lies flat above the
  ESP32, clear of the antenna; it has no mount, fix it with foam tape. Module, socket and terminal sizes are
  typical ones compared with a photo of the wired modules, not measured.
- **Speaker.** A round collar in the middle of the back face, takes either of two
  speakers. The cube stands on a side with the display towards the user, so the sound leaves at the rear.
  - *Small one, 15.1 × 11.4 × 3.65 mm (measured):* glued with hot glue into a printed insert (Ø27.8), which
    snaps into the collar. The tray is open at one end for the wires; turn it towards the amplifier.
  - *FUET FS28DS0820-H9.4-R01* (LCSC C5156351, 8 Ω 2 W, Ø28 × 11 mm): snaps into the same collar without the
    insert. Its flange thickness (`SpkFlange`, 2.0 mm) was scaled from the datasheet drawing.

  Sound holes Ø3 open into four grooves (4.4 mm wide, 1.6 mm deep) that run out to the rounded edge, so
  the holes are not sealed when the cube lies display up.
- **Battery.** A 21350 vape cell, the one of the `gopro-box` in `xiao-wio-18650-tube-case` (up to
  Ø21.5 × 37 mm with tape and tabs), lies along Y beside the speaker, on the left with the USB-C towards
  you and the display up. Two soft clips on the floor reach 25° past its middle and hold it; about 6 mm stay
  free up to the board.
- **Power.** One round board, PCB_LED_G031J (Ø30 mm, two Ø3 holes 25.4 mm apart), carries the charger
  (MCP73812) and the 3.3 V buck-boost (RT6150B, up to 800 mA). It lies over the amplifier on two posts with
  M3 inserts, component side up, battery connector towards the cell. The posts stay outside the speaker
  collar and the amplifier brackets, so both still come out once the board is unscrewed. There is room for
  its programming header underneath. Its micro-USB is not used and has no opening: the cube charges through
  the USB-C of the Kvadrat board.
- **Power wiring.**

  | From | To |
  |---|---|
  | Kvadrat +5V (plus side of C6 or C7) | pad `+5V` |
  | pad `GND` | Kvadrat J2.4 |
  | pad `+3V3` | Kvadrat J2.1, with U4 (AMS1117) removed |
  | cell, through a protection board | XP1: `+Vbat`, `GND` |
  | switch, pin 1 | `+Vbat` at XP1 |
  | switch, pin 2 | plus side of C8 (input of the converter), with R7 (0 Ω) removed |
  | amplifier VIN | switch, pin 2 |

  The board has no over-discharge protection: the converter runs down to about 1.6 V. An unprotected cell
  needs a 1S protection board. R8 = 6.2 kΩ sets a charge current of about 160 mA (1000 V / R8), and the
  cube is fed from the battery side, so it may use that much itself while it charges; 3.3 kΩ gives about 300 mA.
- **Power switch.** A snap-in rocker switch (bezel 15.12 × 10.57 mm, body 13.18 × 8.41, 16.79 deep in all) sits
  in the +Y face, opposite the USB-C and below the button edge. Bezel and rocker lie in a pocket 0.6 mm below
  the face, because the cube may stand on it. A sleeve grips the body; the spring latches snap behind a 1.6 mm
  panel. In soft eTPU this hold is untested: add hot glue around the body from inside. The switch replaces
  R7, so it cuts the converter and the amplifier while the charger stays on the cell: the cube charges when off.
- **Joint.** The halves meet at the board's top surface with a 3 mm lap inside the 2.8 mm wall. Four
  M3 × 30 screws enter from behind (heads in Ø6.2 counterbores) into threaded inserts in the front
  half: two beyond the antenna edge, two in the 3.2 mm gaps beside the board near the USB side. At
  the side bosses the front half takes the full wall thickness and the lap is interrupted. There are
  no snap tongues any more: they would not hold in a soft material.
- **USB-C:** a plug-sized opening (12.8 × 6.9, r = 2) through the -Y wall; the plug reaches the receptacle.
- **Buttons.** A hand-wired perfboard, 15 × 4 holes at 2.54 mm (38.1 × 10.2 mm), with two 6 × 6 × 5 mm
  tact switches sits under the sphere zone on the edge between the display face and the +Y face (opposite
  the USB-C). The sphere zones never touch the table, so the cube can lie on any face without pressing
  anything. The user button (IO38) is in the middle of the edge under a printed cap (Ø7, flush with the
  surface, flange inside). Reset is 7.62 mm (3 steps) beside it under a Ø1.6 pin hole, pressed with a paper
  clip. The board hangs on two standoffs, two M3 × 6 screws from inside into M3 inserts (holes C2 and C14
  of the perfboard drilled to 3.2 mm; keep the holes next to them free, the heads cover them).

  Seen from the switch side with the display above, columns 1 to 15 from the left, rows A to D from the
  display: user button legs in columns 7 and 9, Reset in 4 and 6, both in rows A and D; screws in C2 and
  C14, drilled to Ø2.8. The board clears the case by 0.5 mm and the display ring by 0.44 mm.
- **Display retainer:** a ring that presses the display into its pocket, held by four M3 × 6
  screws into M3 inserts in pads on the front wall.

## Print

Both halves and the button cap in soft eTPU, 0.4 mm nozzle, 0.2 mm layers. Print the display retainer
in a rigid plastic (PETG): a soft ring would not press the display evenly. Use at least 4 perimeters,
so that the insert holes have solid walls. Files in `stl/` are already in print orientation; the export
checked that each mesh is a closed solid. Not sliced yet.

| File | Orientation | Supports |
|---|---|---|
| `cubitch_back.stl` | back face down | none expected: the sphere leaves the face at about 47° from vertical; ledges are chamfered 45°; the sound grooves are 4.4 mm bridges |
| `cubitch_front.stl` | display face down | none expected: same sphere angle, the window chamfer prints as a 45° overhang |
| `cubitch_display_retainer.stl` | flat | none |
| `cubitch_button_cap.stl` | flange down | none |
| `cubitch_speaker_insert.stl` | flat, only for the small speaker | none |
| `cubitch_test_piece.stl` | flat, print first: switch seat and two insert posts | none |

About 102 cm³ of plastic in total, so roughly 110–120 g with solid walls. Print the retainer first:
it shows whether the clearances suit the printer.

## Hardware

- 4 × M3 × 30 socket head screws (head Ø5.5) and 4 × M3 heat-set inserts (3 mm long, Ø4.2) for the halves.
- 8 × M3 × 6 socket head screws and 8 × the same inserts: four for the display retainer, two for the button board, two for the power board.
- To close the case with M3 × 20 instead, set `ScrewPostEngage` to 13 and rebuild.
- The screw posts have rounded feet (`PostFillet`, `SidePostFillet`, `PwrPostFillet`).
- Insert holes are Ø4.0, 8 mm deep at the split and 4 to 5 mm for the short screws: the same inserts and hole as in
  the `xiao-wio-18650-tube-case` boxes. For other inserts change `M3InsertHole`, `M3InsertDepth`,
  `M3ShortDepth` and `RetainerInsertDepth` in the `Parameters` sheet and rebuild.
- Button board: perfboard 15 × 4 holes, two tact switches 6 × 6 × 5 mm (actuator 5 mm above the board).

## Assembly

1. Melt ten inserts into the front half and two into the posts of the back half, flush with the plastic.
2. Glue the small speaker into its insert, diaphragm down over the window, a bead of hot glue around it.
   Push the insert (or the round speaker) into the collar until the lip snaps over it, wires through the
   notch towards the +X face. Screw them into the amplifier terminal, click the amplifier into its brackets
   and press the cell into its clips. Push the switch in from outside, wires first,
   and fix it with hot glue from inside. Then screw the power board onto its two posts, components up: it
   covers the amplifier and part of the speaker, so it goes in last.
3. Put the display into its pocket, tail towards the USB side, fold the FPC through the retainer slot
   and screw the retainer on.
4. Drop the button cap into its hole from inside and screw the button board on, switches outwards.
5. Snap the microphone into its collar. Plug the socket onto the GY-521 and slide it into its rails,
   socket towards the open end.
6. Lay the board into the back half, USB-C into its opening first.
7. Put the front half on and fit the four screws from the back.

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
the front half lifting off, and the four M3 screws clearing the board. It is not a physical fit.

## Open

- Measure the modules: GY-521 (`GyHeaderEdge`, `GyDepth`: 21.2 × 16.4 mm assumed), amplifier (`AmpWidth`,
  `AmpLength`: 17.8 × 19.4), its terminal (`AmpTerminal`: 10 mm tall), microphone (`MicDiameter`: 14).
- Check which side of the microphone board has the sound port: the mount puts the soldered side at the hole.
- The GY-521 is held by its rails only; a drop of glue may be needed.
- The button cap rattles about 0.3 mm when not pressed; a softer feel needs a test print.
- Measure the power board: thickness 1.6 mm (`PwrThickness`) is assumed, the height of its connectors is typical.
- Test the switch seat in a small test piece. The bezel thickness and rocker height (`SwBezelThickness`, `SwRockerHeight`)
  were scaled from a photo.
- Decide on cell protection and on R8 (see Power wiring).
- Measure the cell (`CellDiameter`, `CellLength`).
- How well heat-set inserts hold in eTPU is untested: try one in a test piece first.
- The two M3 screws at the antenna edge sit about 6 mm beside the ESP32 antenna keep-out; nylon screws are the safe choice.
