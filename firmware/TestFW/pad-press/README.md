# Trackpad pressure test

Reads the Steam Deck pressure board (DAF7ASS14E1) with the XIAO alone, no extra chip. The motor and touch chip are not used.

| Pressure board (`SteamDeckTrackPads/pressure-board.png`) | XIAO |
|---|---|
| A, left gold dot | D4 |
| B, right gold dot | D5 |
| G, gold ring at a screw hole | GND |
| Orange plate, any contact of its cable | GND |

1. With USB unplugged, check that A, B and G do not beep to each other.
2. Double-press RST (or send `u` to a running pad-press) and copy `pad-press.uf2` onto the drive that appears.
3. `python press.py` (needs `pyserial`). Press **Start test** and follow the title. Press with plastic, not a finger.

It steps one electrode and measures how much of the step reaches the other, in both directions. The window shows B to A; A to B jumps about once a second and is only logged. The grounded plate changes that share as it comes closer.
Readings and results go to `press-log.txt`.

Build: nRF Connect SDK v3.2.2, board `xiao_ble/nrf52840`.
