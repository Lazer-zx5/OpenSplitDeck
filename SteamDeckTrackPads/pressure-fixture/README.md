# Pressure test fixture, right pad (Steam Deck LCD, F7A)

Holds the spring frame, its orange ground plate and the sensing PCB in line, with an adjustable gap.
First draft, 2026-12-26. Only the test plate has been printed. On the real parts all eight holes line up and the M1.6 screws fit. The base is not printed yet.

![Preview](preview.png)

3D model, private to the owner's account: https://claude.ai/artifact/EqkD6QCFGmtezJrtGgc7EK
Blue and yellow parts are printed. The dark, orange and steel parts are simple stand-ins for the original parts.

## How it works

The base copies how the Deck's front shell holds these parts. It stands on four legs with the pad facing up.
Pressing the pad moves the plate down towards the PCB, and the springs bring it back.
The PCB is underneath, snake side facing the plate. Its connector side faces the table, about 11 mm above it.

## Print on a Bambu Lab P2S, 0.4 mm nozzle

| Order | File in `bambu-p2s/` | What it is |
|---|---|---|
| 1 | `1-test-plate.3mf` | hole check and screw check, print this first |
| 2 | `2-base-shims-washers-v2.3mf` | the base, all 16 shims and 6 small optional PCB washers |

1. In Bambu Studio choose the P2S with the 0.4 mm nozzle and your real plate type.
2. File > Import > Import Configs, pick `fixture-p2s-0.4.json`. Then select the process "Pressure fixture 0.20mm P2S".
3. Open the 3MF and choose your filament. PETG HF or PETG Basic is my first choice, PLA Basic also works. No filament with carbon or metal in it, because it can disturb the measurement.
4. Check that supports and brim are off, slice, and look at the preview: the narrow PCB posts must be solid all the way round the screw hole.

The profile starts from Bambu's "0.20mm Standard @BBL P2S" and changes only this:

| Setting | Value | Why |
|---|---|---|
| Wall generator | Arachne | two PCB posts have a 0.6 mm wall on one side. The default, Classic, may leave a gap there |
| Wall loops | 4 | stiff posts and solid plastic for the screws |
| Infill | 40 %, gyroid | stiff base |
| Outer wall speed | 100 mm/s | cleaner small posts and holes |
| Brim | none | nothing to trim off the shims |

Keep 0.2 mm layers and a 0.2 mm first layer. All heights in the design are multiples of 0.2 mm, and the thinnest shim is one single layer. The 3MF files also set walls and infill for each part (shims are solid).
Let the plate cool before you take the 0.2 mm shims off. Measure the shims with calipers and use the real thickness in the gap formula.

For another slicer use `stl/`: 1 test plate, 1 base, 1 of each shim set, 4 of `pcb-washer.stl`. Base flat side down, legs up, no supports. `step/` has the same parts for CAD, and `full-assembly.step` with everything in place.

Shim marks: 1 dot is 0.2 mm, 2 dots 0.4, 3 dots 0.8, 4 dots 1.6.

Screws, M1.6 pan head:

- Spring tabs: 4 pieces **M1.6 x 6**. Do not use x 8 here, it would stick out 1.5 mm on the pad side.
- PCB: 4 pieces **M1.6 x 8**. The heads hold without a washer. The printed washers are optional, use them if a head sinks into a PCB hole.

The holes are drawn 1.7 mm. In the user's test print M1.6 held well in that hole. M2 in the 1.8 mm hole broke the thin wall, so do not use M2.

## Check the holes first

1. Lay the spring frame on the test plate, orange plate up, orange cable at the end marked TAIL. All four large tab holes should line up with the outer holes.
2. Lay the PCB on it, connector side up, connector at the end away from TAIL. All four large holes should line up with the inner holes.
3. If a hole is off by more than 0.3 mm, do not print the base. Change the numbers first (see Measure).

Then check the screws. Turn an M1.6 into the small post with 2 dots (1.7 mm). It should grip without splitting the post. The 1.6 and 1.8 mm posts are only for comparison.
If it does not suit your filament, change `pilot` before you print the base.

## Assemble

1. Solder the wires to the PCB first. The two gold dots and the connector stay free. A washer covers the middle of each gold ring, so solder at the ring's outer edge.
2. Turn the base legs up. Put the frame in, pad side down through the opening, orange cable towards TAIL. If the pad is fitted, its cable leaves over the low part of the left wall.
3. Put in the four M1.6 x 6 loosely. They have about 0.3 mm of play in the tab holes, so centre the pad in its opening, then tighten gently. Do not bend the springs.
4. Push the frame up and down with a finger. It must move freely. The tightest place is beside the PCB post to the right of the word TAIL: only 0.3 mm in the model. If it rubs, loosen the tabs, move the frame away from the post and tighten again. If that is not enough, file the post.
5. Lead the orange cable out over the TAIL wall, so that it is not between the plate and the PCB.
6. Put shims on the PCB posts, the same on all four. Put the PCB on, snake side down, and fix it with M1.6 x 8 (washers optional). The holes have about 0.5 mm of play, so centre the PCB over the plate before you tighten. Stop as soon as the PCB is held: the walls are thin.
7. Stand it on its legs and press the pad.

To change the gap later, loosen the four PCB screws and slide shims in or out from the side.

## Gap

**gap = 2.6 mm + shims - plate height**

Plate height is from the underside of a metal tab to the top of the orange plate. Measured 3 mm on the real part. With 3 mm:

| Shims on each post | Gap |
|---|---|
| 0.8 | 0.4 mm |
| 0.8 + 0.2 | 0.6 mm |
| 0.8 + 0.4 + 0.2 | 1.0 mm, start here |
| 1.6 + 0.2 | 1.4 mm |

The original gap is unknown: no CAD file or guide found gives it. Try 0.4 to 1.5 mm. A smaller gap should give a stronger signal but less travel.
Check the real gap from the side with a feeler gauge or stacked paper (a sheet of printer paper is about 0.1 mm).

## Measure

With calipers, most important first:

| # | What | In the model | Name in the model |
|---|---|---|---|
| 1 | Tab underside to top of orange plate | 3.0 | `plate_h` |
| 2 | PCB, centre to centre: the two holes at the connector end | 18.3 | `h1x h1y h2x h2y` |
| 3 | PCB, centre to centre: the two large holes at the other end | 17.5 | `h3x h3y h4x h4y` |
| 4 | PCB, centre to centre: lone hole beside the connector to the large hole at the slanted corner | 41.7 | same |
| 5 | PCB, centre to centre: the other two large holes, along the right side | 38.2 | same |
| 6 | Spring tabs, centre to centre of the large holes, short and long way | 34.0 and 41.75 | `tab_x tab_y` |
| 7 | Large tab hole and large PCB hole, diameter | 2.2 and 2.6 | drawn only |
| 8 | PCB thickness | 1.0 | `thick` |
| 9 | Tab underside to the front of the black frame, without the pad | measured 4 to 5, drawn 5.0, must be under 5.4 | `depth` |
| 10 | Pad front, the part that goes through the opening | 32.6, must be under 33.4 | `opening` |

For centre to centre, measure the far edges of both holes and subtract one hole diameter.

## Where the numbers come from

**From CAD in this repo**, not yet measured on your parts:

- Tab screw spacing 34.0 x 41.75 mm: `Trackpad Spring` and `Case Top Right` in `CAD/STEP/OpenSplitDeckRawFiles.step`. The proportions match iFixit's photo of an LCD Deck within 1 %.
- Tab posts 4.5 mm (4.6 here, to suit 0.2 mm layers) and pad opening 33.1 mm (33.4 here): `Case Top Right`.

The user's frame and PCB both line up with the printed test plate, so the hole positions are good enough. They were compared by eye, not measured.

**Estimated from photos:**

- PCB holes and outline, about 0.3 mm. From two iFixit photos, scaled by the tab screws. The user's own PCB photo agrees on hole layout within about 0.2 mm.
- Black frame, orange plate and spring outlines, about 0.5 mm.
- Narrow PCB posts, 2.9 mm, as in iFixit's photo. Posts 2 and 3 (right side) keep this toward the frame. Posts 1 and 4 have more room and are 4.3 mm.

**Measured by the user:** plate height 3 mm, frame depth 4 to 5 mm (the springs move while measuring). The base has a 0.8 mm deep pocket under the frame, so there is room for up to 5.4 mm.

**Guesses:** PCB thickness, connector height.

## Checked and not checked

Checked in the model: no collisions over 0.95 mm of press travel with a 1.0 mm gap, frame to base at least 0.3 mm, springs to PCB 1.0 mm, plate parallel to the PCB, shims to springs at least 0.5 mm, base and test plate print without supports.

Checked in Bambu Studio: the profile imports, and the test plate slices with solid walls round all three screw holes (one line, 0.55 to 0.65 mm wide, on the thin side).

Not checked: any real print, slicing the base and shims, real spring force and travel, tilt when pressing a corner, the exact frame depth, screw grip in plastic, the left pad. The four PCB screws sit where the Deck has its own. No other metal is added near the electrodes.
The tabs' small locating holes are not used. M1.6 screws do not centre the frame or the PCB, so this is done by eye during assembly.

## Sources

| Source | Used for | Licence |
|---|---|---|
| CAD files in this repo (OpenSplitDeck) | tab spacing, posts, opening | MIT |
| [iFixit, Steam Deck Right Touchpad Replacement](https://www.ifixit.com/Guide/Steam+Deck+Right+Touchpad+Replacement/148981), text and 8 photos, 9.4 MB, not copied here | how the parts stack, PCB holes | not checked; check before reusing the photos |
| [Valve, Steam Deck CAD](https://gitlab.steamos.cloud/SteamHardware/SteamDeck) (STEP, STL, PDF, dated 2022-02-02, so the LCD model) | not used | reported as Creative Commons, non-commercial; licence file not read |

Valve's download page has a check against automated downloads, so the files were not fetched. News reports describe them as the outer shell only, so they probably do not contain the spring, plate or PCB.
No iFixit 3D files of these parts were found, and no community model of them.
