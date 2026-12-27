# Trackpad raw touch test

`scan.py` shows the right pad's 8 x 8 touch grid live. `dot.py` shows the finger as a live dot, one finger only.
For a pad mounted another way round, run `python dot.py --corners` and copy the `ORIENT` it prints into `dot.py`.
`levels.py` records hovering, light and normal touches, to set the touch limits in `../../trackpad/src/position.c`.
Same wiring as `../pad-test`; run that test first.

1. Double-press RST on the XIAO and copy `pad-scan.uf2` onto the drive that appears.
2. `python scan.py` (needs `pyserial` and `numpy`). Keep your hands off until it says to touch.

The XIAO only passes requests from the PC to the chip, so measurement changes need no reload.
`python scan.py --test` checks the script without hardware.

Build: nRF Connect SDK v3.2.2, board `xiao_ble/nrf52840`.
