# steam-controller

Two controller halves with Steam Deck trackpads that an [OpenPuck](https://github.com/safijari/openpuck)
sees as one 2026 Steam Controller, or as two. So far each half reads its pad with touch, pressure and
haptics, two push buttons and its battery. Sticks, triggers, the other buttons and the motion sensor
are not read yet.

| | The OpenPuck sees |
|---|---|
| Halves joined | one controller |
| Halves apart, one player | the same controller, nothing changes |
| Halves apart, two players | two controllers |

Joining the halves always goes back to one player, and it stays that way when they are taken apart.

Tried with one OpenPuck in Steam mode, both halves on a desk: 250 polls per second answered, and the
halves exchange about 250 times per second. Switching the players took 0.04 to 0.7 seconds. The buttons
and the joined contact work, also with both halves on batteries and no USB. Not tried yet: the magnetic
connector, a body between the halves, and both halves in a game.

## Wiring

The pad, pressure board and amplifier as in `../TestFW/trackpad-demo`. The rest is optional, each
between its pin and GND. Nothing else may be on these pins. D3 is not used: the pad's data ready wire
may stay on it, but never a button as well, that would short the pad's output.

| Pin | |
|-----|--------|
| P0.09, the NFC1 pad under the board | Steam button |
| D6  | A button |
| P0.10, the NFC2 pad under the board | joined contact |

The magnetic connector joins GND to GND, and the joined contact of each half to GND of the other, see
[the drawing](../../SteamDeckTrackPads/buttons-and-connector-wiring.png). Everything else between the halves goes by radio. The firmware permanently sets the NFC pins to
normal ones.

## Battery

A lithium cell on BAT+ and BAT- under the board, measured by the board itself. **Load this firmware
before connecting one:** it holds P0.14 low, without that the whole battery voltage reaches the ADC pin.
`python pair.py status` shows the voltage, the level and `battery`, `charging` or `usb` (not charging).
Steam gets the level every 2 seconds: with one player that of the emptier half, with two each its own.
The level is estimated from the voltage, too high while charging, and means nothing without a battery.
The board's own reading is a few percent off. Once per half: measure at BAT+ and BAT- with a meter, then
`python pair.py battery 3814` with that number in millivolts, and the half keeps the correction.
A half goes to sleep below 3.3 V.

Both halves must run the same firmware.

## Sleep

As on the 2026 controller: after 15 minutes without a touch or button, when the Steam button alone is
held for 5 seconds, or when Steam turns the controller off. Steam button and A for 2 seconds still
change the players. The Steam button wakes it, a touch does not.

- One player, joined or apart: using one half keeps both awake, and both sleep and wake together. A
  sleeping half listens for the other one once a second. They tell each other to sleep only while the
  puck is on: without it, turn off each half.
- Two players: each half sleeps and wakes on its own. Joining them, or changing back to one player on
  the half that is awake, wakes the other one.
- On USB power it does not fall asleep. Turned off, only the radio stops, until either half is used again.
  Plugging in USB wakes a sleeping half.

## Loading

`right.uf2` for the right half, `left.uf2` for the left one: double-press RST and copy it onto the
drive that appears. To build the left one add `-DEXTRA_DTC_OVERLAY_FILE=left.overlay`.

## Pairing

Load the firmware, plug the halves and the OpenPuck (in Steam mode) into the PC, then:

    pip install hidapi pyserial
    python pair.py

Each half gets a free slot of the OpenPuck, the other slots are left alone. One after the other works
too: the right half first, because the left one also has to know its key. It never writes to a puck
from Valve. `python pair.py unpair` undoes it on both sides, `python pair.py status` shows the link.
Pairing survives a restart, the USB cable then only supplies power.

The LED, each half shows its own:

| Colour | |
|---|---|
| green | connected to the puck, halves apart, one player |
| cyan (green and blue) | connected, two players |
| red | halves joined, connected or not |
| off, or blue with two players | looking for the puck |

## Pressing the pad

Steam does not use the click bits: it clicks by pressure, from about 6 %, and answers with the tick of
sliding at a higher strength, 10 to 200 ms later. So the pressure sent is bent to pass Steam's
points exactly when the pad itself clicks and lets go, the pad plays its own click at once, and that
late tick is left out. The pad therefore also clicks when haptics are turned off in Steam.

Steam's built-in sounds for the grip motors, such as its ping, play on the pads. Game rumble is left out.
`CLICK_PRESSURE` and `FULL_PRESS` set the point.

## One or two players

Hold both buttons of either half for 2 seconds, or `python pair.py players 1` or `2`. The other half
follows, and both keep the setting. The second controller appears after up to about 2 seconds, because
the OpenPuck asks a silent slot only that often. Going back takes a fraction of a second. It needs
an OpenPuck with the fix from 2026-12-26 (dd6db02): older ones do not tell Steam that the second
controller left, so it stays in the list.

| | One player | Two players |
|---|---|---|
| Halves | together one controller | each a controller of its own, each in its own slot |
| Left stick, pad, trigger, bumper | left ones | left stick, right pad, right trigger, right bumper |
| Right stick, pad, trigger, bumper | right ones | left stick, right pad, right trigger, right bumper |
| D-pad of the left half | D-pad | A B X Y by place |
| Small buttons | View and quick access left, Menu and Steam right | Menu and Steam on both |

With one player the right half talks to the OpenPuck. The left one listens in, so it hears Steam's
haptics itself, and sends its state to the right one in the pause after a poll.

- Without the left half the right one goes on alone. The left one's buttons are let go after 0.2 s.
- Without the right half the left one is silent, unless there are two players.

`python pair.py turn 0` to `3` sets how the pad is mounted, in quarter turns. The start values, 3 on the
right and 1 on the left, fit the holders in `SteamDeckTrackPads`.

## Code

- `src/report.c`: the state report, both button maps, answers to Steam's questions
- `src/session.c`: the conversation with the puck
- `src/halves.c`: how the two halves are one controller or two
- `src/link.c`: the radio
- `src/main.c`: pad, buttons, settings, USB commands

`tests/run.sh` and `tests/pair_test.py` check everything but the radio on a PC.

Written from the protocol description in OpenPuck's `docs/PROTOCOL.md` and from the behaviour of
OpenPuck and sc26re. Both are AGPL-3.0, no code was copied from them.
