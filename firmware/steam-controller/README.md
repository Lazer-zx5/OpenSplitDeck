# steam-controller

A controller half with a Steam Deck trackpad that an [OpenPuck](https://github.com/safijari/openpuck)
sees as a 2026 Steam Controller. So far: one pad with touch, pressure and haptics, and two push
buttons. Sticks, triggers, the other buttons and the motion sensor are not read yet.

Tried with one OpenPuck in Steam mode: 61 reports per second, none lost in 45 seconds.
Ticks, clicks and tones sent through the OpenPuck are felt on the pad.

## Wiring

The pad, pressure board and motor as in `../TestFW/trackpad-demo`. Two push buttons, both optional,
each between its pin and GND:

| Pin | Button |
|-----|--------|
| D1  | Steam  |
| D2  | A      |

## Pairing

Load the firmware, plug the controller and the OpenPuck (in Steam mode) into the PC, then:

    pip install hidapi pyserial
    python pair.py

It takes the first free slot of the OpenPuck and leaves the others alone. It never writes to a puck
from Valve. `python pair.py unpair` undoes it on both sides, `python pair.py status` shows the link.
Pairing survives a restart, the USB cable then only supplies power.

Green LED: connected. Blue LED: two players.

## One or two players

Hold both buttons for 2 seconds, or `python pair.py players 1` or `2`. The setting is kept.

| | One player | Two players |
|---|---|---|
| Halves | together one controller | each a controller of its own, each in its own slot |
| Left stick, pad, trigger, bumper | left ones | left stick, right pad, right trigger, right bumper |
| Right stick, pad, trigger, bumper | right ones | left stick, right pad, right trigger, right bumper |
| D-pad of the left half | D-pad | A B X Y by place |
| Small buttons | View and quick access left, Menu and Steam right | Menu and Steam on both |

With one half, one pad and these two buttons both settings send the same. One player with two
halves also needs the halves to talk to each other, which does not exist yet.

`python pair.py turn 0` to `3` sets how the pad is mounted, in quarter turns.

## Code

- `src/report.c`: the state report, both button maps, answers to Steam's questions
- `src/session.c`: the conversation with the puck
- `src/link.c`: the radio
- `src/main.c`: pad, buttons, settings, USB commands

`tests/run.sh` and `tests/pair_test.py` check everything but the radio on a PC.

Written from the protocol description in OpenPuck's `docs/PROTOCOL.md` and from the behaviour of
OpenPuck and sc26re. Both are AGPL-3.0, no code was copied from them.
