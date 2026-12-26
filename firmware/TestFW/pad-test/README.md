# Trackpad chip test

Checks whether the touch chip on the **right** Steam Deck LCD pad answers. It only reads from the chip.
It does not read finger position.

## Wiring

Picture: `SteamDeckTrackPads/wiring.png`. The six wires the test uses are next to each other on the XIAO nRF52840. Pad contact 1 is the end nearest the chip
(see `SteamDeckTrackPads/PINOUT.md`).

| XIAO pin | Pad contact | Signal |
|---|---|---|
| GND | 3 (or 8 or 11) | Ground |
| 3V3 | 7 | Power |
| D10 | 2 | MOSI |
| D9 | 5 | MISO |
| D8 | 1 | Clock |
| D7 | 6 | Chip select |
| D3 | 4 | Data ready (optional, this test ignores it) |

Leave contacts 9, 10 and 12 unconnected. **Never use the XIAO's 5V pin**: the chip's limit is 3.6 V.

## Steps

1. **XIAO alone, no wires.** Double-press its reset button; a USB drive appears. Copy `pad-test.uf2` onto it.
2. Open the XIAO's serial port at any speed. It should say `NO ANSWER: nothing is driving MISO`.
   That proves the XIAO and the test are working.
3. **Unplug USB.** Connect the cable, adapter and wires.
4. **Still unplugged, check with the meter**, because an adapter can number its pins in reverse:
   - XIAO 3V3 beeps to chip pin 1, and GND beeps to chip pin 2.
   - 3V3 to GND does not beep steadily.
   - D10, D9, D8 and D7 reach chip pins 39, 38, 40 and 35. Expect about 33 ohms on 39 and 38.
5. Plug in USB and read the serial port again. If anything gets warm, unplug it.

## Results

| Message | Meaning |
|---|---|
| `PASS` | The chip returned its ID (0x5A) 100 times out of 100 |
| `UNSTABLE` | It answers sometimes: loose or long wires |
| `NO ANSWER: nothing is driving MISO` | No power, or MISO, clock or chip select is not connected |
| `NO ANSWER: MISO is held low` | Pad not powered, or MISO is shorted to ground |
| `WRONG ANSWER` | Something replies, but wrongly: check clock, MOSI and MISO |

## Build

nRF Connect SDK v3.2.2, board `xiao_ble/nrf52840` (also runs on the Sense versions).
