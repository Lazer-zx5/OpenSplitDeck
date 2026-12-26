# Trackpad position on the XIAO

The XIAO measures the right pad and works out the finger position itself, one finger only.
It prints one line per scan over USB: `x y` (0 to 1023, left to right and top to bottom), `-` when not touched, `!` and a reason on errors.

1. Same wiring as `../pad-test`. Double-press RST and copy `pad-position.uf2` onto the drive that appears.
2. Keep fingers off for the first second after it starts: that is when it learns the untouched readings.
3. `python view.py` draws the position (needs `pyserial`). Any serial monitor works too.

To use the pad in other firmware, take `src/touchpad.*` and `src/position.*`, plus the `pad` node and SPI pins from `../pad-test/app.overlay` and its binding.

Build: nRF Connect SDK v3.2.2, board `xiao_ble/nrf52840`.
