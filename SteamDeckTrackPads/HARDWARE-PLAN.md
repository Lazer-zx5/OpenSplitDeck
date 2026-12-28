# Hardware plan

Goal: one set of hardware. First it runs everything OpenSplitDeck does. Later, new software makes it act like the 2026 Steam Controller.
A plan, not built or tested. Written 2026-12-26.

## Layout

Two detachable halves and a USB dongle, as in OpenSplitDeck. The halves use the same electronics, mirrored.

    left half  --radio--+
                        +--> dongle --USB--> PC
    right half --radio--+

The dongle joins both halves into one controller, so it decides what the PC sees: a PS4 controller now, a Steam Controller later.

## Parts in each half

| Function | Part | OpenSplitDeck | 2026 Steam Controller |
|---|---|---|---|
| Main chip, radio, charging, USB | XIAO nRF52840 Sense Plus | same | nRF52833, separate charger |
| Trackpad | Steam Deck LCD pad, SPI | own pad, IQS7211E | Valve touch chip, with pressure |
| Pad vibration | MAX98357A amp 1 (left channel) | DRV2605L, one motor | speaker-style signal at 4 kHz |
| Grip rumble | MAX98357A amp 2 (right channel) and a motor | shares the pad's motor | second pair of motors, sound data over I2S at 8 kHz |
| Buttons | TCA9555 on I2C, Mode wired directly | wired directly | mostly on an I2C chip |
| Stick, trigger | analog, hall or TMR sticks | same | same, TMR |
| Stick touch, grip touch | CAP1203 on I2C | none | yes |
| Motion sensor | the one on the Sense Plus | same | LSM6DSV16X, which also computes orientation |
| Screen | 0.91 inch 128 x 32 on I2C | same | none |
| Battery, power switch, magnets, pogo pins | same as OpenSplitDeck | same | one battery, magnetic charging puck |
| Contact between joined halves | 2 pogo pins, crossed: contact to GND | wished for, not built | not needed |

Both amps share the same three sound wires. The voltage on each amp's SD pin selects left or right.
The dongle is a plain XIAO nRF52840.

## What the 2026 Steam Controller sends

From the state report in github.com/mwdmwd/sc26re, and how this hardware provides it:

| Data | Provided by |
|---|---|
| 20 buttons | 11 inputs per half cover them: D-pad or ABXY, View or Menu, Steam or QAM, bumper, stick click, two back buttons, one spare |
| Sticks, triggers, trigger clicks | analog inputs, clicks from a trigger limit |
| Pad position and touch | working on the right pad |
| Pad pressure and click | separate capacitive pressure board read by the XIAO itself, works alone (see `PINOUT.md`); not tested with touch and motor running. Needs 2 analog pins, see `PIN-PLAN.md` |
| Stick touch, grip touch | CAP1203 |
| Acceleration, rotation, orientation | motion sensor, orientation computed on the main chip |
| Four vibration channels | two amps per half |

Not possible with split halves as planned: pairing with Valve's own puck, which expects one controller.

## Order of work

1. Test whether the Steam Deck pad senses pressure. Done, it does. Next: together with touch and motor.
2. Test the amp with the pad motor, then a second amp with a grip motor on the same wires.
3. Trace and test the left pad.
4. Breadboard one half: pad, amps, button chip, touch chip.
5. Radio test with the pad running, then draw the PCB.
6. OpenSplitDeck features on the new hardware.
7. 2026 Steam Controller software.

## To settle

- Shell: OpenSplitDeck cuts a Steam Deck case and uses OLED sticks and triggers. Our pads are from the LCD model, so check that case, sticks, triggers and pads are for the same model.
- Grip motor: not chosen.
- Battery: 400 mAh per half in OpenSplitDeck. Two amps may need more; measure first.
- Licence: sc26re is AGPL-3.0, OpenSplitDeck is MIT. Firmware we share that contains sc26re code must be released under the AGPL.
