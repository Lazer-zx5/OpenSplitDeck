# Steam Deck LCD (F7A) trackpad connector pinout

Right pad, board DAF7ATR24B0 rev B, touch chip Cirque 1CA037. Traced with a multimeter on 2026-12-26, pad unpowered.
Contact 1 is the end nearest the chip (our numbering, not Valve's).

| Contact | Signal | Chip pin | Notes |
|---|---|---|---|
| 1 | SPI clock | 40 | |
| 2 | MOSI (into the pad) | 39 | 33.3 ohm |
| 3 | Ground | 2, 47 | |
| 4 | Data ready | 41 | |
| 5 | MISO (out of the pad) | 38 | 33.3 ohm |
| 6 | Chip select | 35 | |
| 7 | Power | 1, 46 | chip range 2.4-3.6 V |
| 8 | Ground | 2, 47 | |
| 9 | unknown | | |
| 10 | unknown | | |
| 11 | Ground | 2, 47 | |
| 12 | unknown | | |

Left pad: wired by the user to the same contacts on a second XIAO nRF52840, 2026-12-27. `pad-test` read chip ID 0x5A 100/100 times, with the same registers 00-06 as the right pad, so contacts 1, 2, 3, 5, 6 and 7 match.
The left pad has the same 16 touch lines in the same order, and a finger drops the reading by about 2500. Held by the user as in the left half, touch side facing you: lines 21 to 31 run right to left, lines 4 to 16 run top to bottom. That is the right pad turned by 90 degrees, not mirrored (cable side not recorded).
`trackpad-demo` runs on it unchanged at 59 readings a second with 3 quarter turns (270 degrees) while held loose; the user confirmed smooth tracking on 2026-12-27. In its holder it needs 1 quarter turn (user confirmed).
2026-12-27: its motor works through a MAX98357A, wired as on the right. Its pressure electrodes seem mirrored: untouched, D4 and D5 read 39780 and 54515, the right pad 53700 and 39770. `left.overlay` swaps them. Pressing the left pad is not tested yet.

## Confirmed on hardware

2026-12-26: `firmware/TestFW/pad-test` on a XIAO nRF52840, 3.3 V, SPI mode 0 at 1 MHz. Chip ID 0x5A read 100/100 times.
Registers 00-06: `20 00 00 20 8F 5A 20`. This confirms contacts 1, 2, 3, 5, 6 and 7. Data ready (4) is traced but not tested.

2026-12-26: `firmware/TestFW/pad-scan` reads touch from the right pad. A finger lowers the reading at a crossing by about 2000 to 5000, from about 14000 untouched.

| Chip lines (E numbers), in physical order | Use |
|---|---|
| 4, 5, 6, 7, 8, 9, 10, 16 | one axis of the 8 x 8 touch grid |
| 21, 22, 23, 27, 28, 29, 30, 31 | the other axis |
| 0, 1, 2, 3 | connected to something, purpose unknown |
| 11-15, 17-20, 24-26 | look unconnected |

2026-12-26: `firmware/TestFW/pad-position` (its code is now in `firmware/trackpad`) works out the finger position on the XIAO itself: 86 readings a second at 4 MHz SPI, no errors in about 55 seconds of use. `position_smooth` drops single bad readings and smooths by speed (One Euro filter, about 30 ms of delay in a slide). Bad readings come in bursts of 1 to 5 and are about 5 times as common with a finger on the pad, so electrical noise is suspected, not confirmed.

The chip can answer one or more measurements late if a result is left unread. A finger in the middle then shows at the edges. Reading the results away before every measurement prevents it (reproduced and fixed 2026-12-26, now 82 readings a second). 114 readings a second was the sign of late answers.

Touch limits, from a recording with `pad-scan/levels.py` on 2026-12-26 (strongest drop at one crossing): hovering at 1 mm up to 420, lightest touch at least 1130, normal touch about 2100. A touch starts at 1000 for 2 readings and ends below 750. Untouched values are followed over about 12 s; the earlier 0.4 s learned a slowly lowered finger as untouched.

Open: two single-reading touches appeared while the pad was probably untouched, and two fingers make the position switch between them.

Directions, touch side facing you and held as the user held it (cable side not recorded): lines 4 to 16 run right to left, lines 21 to 31 run bottom to top.

Sleep, 2026-12-26: writing 0 to register 0x50 switches the ADC off. Register 0x06 then reads 20 instead of 26 (ADC_Active and ADC_Idle clear). Datasheet IC-DS-110811: 1 mA active, 5 to 10 uA plus 1 uA shut down, 3 us to wake.

Noise on the pressure wires, 2026-12-26: a burst about every 1.15 s lasts up to 0.1 s and swings single samples by up to 11 %. It stays with the touch chip off and with interrupts held off. Source, found 2026-12-27: the setup was lying on a wireless mouse charging pad, and the bursts stopped when it was moved off. Keep the pads away from wireless chargers: no cycle time tried reads through a strong burst, and a release during one is noticed late, so fast clicks stick. It moved the zero point during a press, so clicks hung after the release. It is one steady tone. Its frequency fits 6.78 MHz, and also 1.22, 2.78 and others 4 MHz apart. `pressure.c` times its 32 cycles exactly and weights them smoothly, which cancels the tone: the error stays below 30 where a click is about 200. Interrupts between the cycles spoil this, so they wait for up to 60 us. An hour later the bursts were 3 to 8 times stronger, with the old sampling as well, and moved the level itself by up to 12 %. Such readings are dropped, so pressure pauses during a strong burst.

Steady weight, 2026-12-26: 30 s without drift (medians within 4 of 53598), flicker about 10 per reading. The reported pressure is smoothed for small changes, clicks are not. Averaging 4 ADC samples per step cut the flicker only to 6.5 and needs other cycle times, so it is not used.

Open: rare false touches on an untouched pad, 0 to 4 per 1500 readings, those with a known place all at the top edge. Not caused by sleep, and older firmware has them too.

## Vibration motor (right pad)

Silver box marked AAC 220808, red and black wires, 8.2 ohm measured by the user on 2026-12-26. Voltage limit and frequency unknown. Never drive it straight from a XIAO pin.

Buzzes on 2026-12-26 from 3V3 through one S8050 and a 33 to 47 ohm resistor (`motor-wiring.png`, `firmware/TestFW/pad-buzz`). Two runs, 114 readings/s, made with the late-answer fault, so positions in them are wrong and the counts should be repeated:

- Untouched pad: 36 of 1426 readings during buzzes were false touches, 0 of 1769 when quiet, 0 of 514 around the 9 clicks. In the second run there were 20 false touches, 16 of one reading, the longest of 4.
- Resting finger: always detected. Small position bumps (50 to 300 of 1023) in 20 of 1141 readings during buzzes and 6 of 1369 when quiet.
- Jumps to the opposite edge came equally often with the motor quiet, so the motor is not their cause. The late-answer fault most likely was.

With the filter (`position_confirm`: a touch that starts while the motor runs must last 5 readings) an untouched pad gave 0 false touches in 1146 readings during buzzes; 27 were held back, the longest run 3.

Repeated 2026-12-26 with the late-answer fix and the new touch limits, 82 readings/s: 0 false touches in 837 readings during buzzes, 9 readings held back, never more than 2 in a row. A finger resting in the middle was always detected and stayed within 49 of 1023 of its place while buzzing, 11 when quiet, with no jumps to the edges.

`firmware/TestFW/pad-demo` vibrates under the finger with adjustable frequency and strength. Tried with a finger on 2026-12-26: feels good.

The motor shared the pad's 3V3 supply in these runs; whether that causes the false touches is not tested.

iFixit calls the Steam Deck LCD's touchpad motor a "voice coil", like a speaker (ifixit.com/News/57101). The driver chip is not named in any source found. Open-source firmware for the 2026 Steam Controller (github.com/mwdmwd/sc26re) plays its touchpad haptics as a 4 kHz audio-like signal over PWM. A small speaker amplifier is therefore probably a closer match than an LRA driver such as the DRV2605L.

From 2026-12-27 the firmware drives each motor through a MAX98357A amplifier (`amplifier-wiring.png`). The transistor circuit above is only for the older tests `pad-buzz` and `pad-demo`. LRC must not be on D1 (P0.03): it sits next to D4 (P0.04), and there it made electrode A 6 times noisier, so clicks came late and stuck. On D0 it does not. SD goes straight to 3V3: through 1M, as on Adafruit's board, it would get only 0.30 V, and the chip may need up to 0.355 V to turn on.

## Pressure sensing (right pad)

Two parts. The XIAO alone reads pressure from them (`firmware/TestFW/pad-press`, 2026-12-26):

- **Orange plate** on the spring frame: all 4 cable contacts are joined together and to ground (user's measurement, 2026-12-26).
- **Pressure board** DAF7ASS14E1 rev E: two electrodes on the snake side, a mesh behind them, no chip. The outer connector contacts go to the two electrodes and the middle two to the mesh (user's measurement, `pressure-board.png`). Neither electrode touches the mesh or the plate, also when pressed.

Pressing moves the grounded plate closer to the electrodes. The XIAO steps one electrode and measures how much reaches the other.
Two guided runs in the printed fixture, noise about 0.02 per reading at 100 readings/s:

| | Run 1 | Run 2 |
|---|---|---|
| Not touched | 53.08 % | 53.08 % |
| Finger resting | -0.04 | -0.04 |
| Gentle press, plastic | -0.13 | -0.17 |
| Firm press, plastic | -2.24 | -1.23 |

After every press it came back to within 0.01. The press force was not measured. Not tested: with touch reading or the motor running, corners, real force in grams.
A to B jumps about once a second (cause unknown), B to A does not.
While the ADC has a pin selected, that pin cannot drive or read digitally, so deselect it between samples.

2026-12-26: `firmware/trackpad` reads touch and pressure one after the other and plays haptics at the same time, 70 readings a second on the XIAO. Untouched for 5 s: no false touches or clicks. The motor pin was read back: off when idle, and off again after each tick and click.

Holding the assembly, user recording of 2026-12-26 (changes in 0.001 % of the step, B to A / A to B): finger clicks on the table mostly 160 to 300 / 140 to 260, in the hand 220 to 480 / 310 to 600, a hand on the wires 480 to 1550 / 60 to 440. A press moves both directions about equally, a hand on the wires mostly B to A. `firmware/trackpad` uses that and takes the reading just before each touch as zero. On that recording it removes 17 of 22 clicks caused by the wires. The wires to D4 and D5 need to be short and shielded in the final design.
