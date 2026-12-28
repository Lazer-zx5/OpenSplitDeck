# Trackpad demo

Shows everything the [trackpad module](../../trackpad/README.md) does: touch, pressure, click, haptics and the cursor.

1. Wiring as in `../pad-test`, plus the motor's MAX98357A amplifier on D0 to D2 (`SteamDeckTrackPads/amplifier-wiring.png`), electrode A on D4 and B on D5. The mesh and the orange plate go to GND.
2. Double-press RST and copy `trackpad-demo.uf2` onto the drive that appears. Keep fingers off for a second after it starts.
3. `python demo.py` (needs `pyserial`).

If the dot moves in the wrong direction, press **Turn the pad 90°** until it follows your finger.

On the pressure bar, a click starts at the solid line and ends at the dashed one. If clicks come too easily or too hard, change **Full press**.

To test the pressure with a weight or a plastic object, take everything off the pad and turn **Pressure needs a finger** off. The pad takes its zero at that moment. A weight then stays on the bar for as long as it lies there.

**Steam script** plays one of the 16 haptic scripts built into the controller, **Streamed sound** sends 1.5 seconds of rising notes the way Steam streams sound.

Build: nRF Connect SDK v3.2.2, board `xiao_ble/nrf52840`.
