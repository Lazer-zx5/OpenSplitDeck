# Trackpad motor test

Buzzes the right pad's vibration motor gently through one S8050 transistor and checks whether that disturbs the touch readings.

1. Wire it as in `SteamDeckTrackPads/motor-wiring.png` (circuit) or `motor-breadboard.png` (hole by hole). The 33 to 47 ohm resistor and the diode are required.
2. Double-press RST and copy `pad-buzz.uf2` onto the drive that appears. The motor stays off until the PC asks.
3. `python buzz.py` (needs `pyserial`).

This drives the motor in one direction only, so it is weaker than a proper driver.

Build: nRF Connect SDK v3.2.2, board `xiao_ble/nrf52840`.
