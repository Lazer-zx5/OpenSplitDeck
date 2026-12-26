# Trackpad haptic demo

The right pad vibrates under your finger while a window on the PC shows the touch and sets the vibration.

1. Wire the pad as in `SteamDeckTrackPads/wiring.png` and the motor as in `motor-wiring.png`.
2. Double-press RST and copy `pad-demo.uf2` onto the drive that appears.
3. `python demo.py` (needs `pyserial`).

- **Buzz while touching**: vibrates as long as a finger is on the pad.
- **Ticks while sliding**: one short pulse on touch and one each 1/16 of the pad.
- **Frequency** 40 to 400 Hz, **strength** 0 to 100 %. Strength changes the width of the pulses.

The XIAO decides when to vibrate, the PC only sends the settings. The motor is off until the window connects and after it closes.

Build: nRF Connect SDK v3.2.2, board `xiao_ble/nrf52840`.
