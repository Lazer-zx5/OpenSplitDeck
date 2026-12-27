# Trackpad demo

Shows everything the [trackpad module](../../trackpad/README.md) does: touch, pressure, click, haptics and the cursor.

1. Wiring as in `../pad-test`, plus the motor's transistor on D6 (`SteamDeckTrackPads/motor-wiring.png`), electrode A on D4 and B on D5. The mesh and the orange plate go to GND.
2. Double-press RST and copy `trackpad-demo.uf2` onto the drive that appears. Keep fingers off for a second after it starts.
3. `python demo.py` (needs `pyserial`).

If the dot moves in the wrong direction, press **Turn the pad 90°** until it follows your finger.

On the pressure bar, a click starts at the solid line and ends at the dashed one. If clicks come too easily or too hard, change **Full press**.

Build: nRF Connect SDK v3.2.2, board `xiao_ble/nrf52840`.
