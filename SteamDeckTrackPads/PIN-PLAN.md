# Pin plan for one controller half

A plan, not built or tested. The parts are explained in `HARDWARE-PLAN.md`. Both halves use the same pins. Board: XIAO nRF52840 Sense Plus, as in OpenSplitDeck's hardware (19 usable pins).

## What a half needs

| Part | Pins |
|---|---|
| Stick X, stick Y, trigger (analog) | 3 |
| I2C: display and button chip | 2 |
| Steam Deck pad: SPI, chip select, data ready | 5 |
| MAX98357A amp: sound data, on/off | 4 |
| Buttons | 11 |
| **Everything wired directly** | **25** |

With 10 buttons on a TCA9555 (16 inputs on the I2C wires, 1 interrupt wire) it is **16 of 19**. The halves talk by radio, a contact that tells they are joined makes it **17 of 19**. A second amp and a touch chip (CAP1203) share existing wires.

## XIAO pins

| XIAO pin | nRF pin | Use | OpenSplitDeck today |
|---|---|---|---|
| D0 | P0.02 | Stick X | same |
| D1 | P0.03 | Stick Y | same |
| D2 | P0.28 | Trigger | same |
| D3 | P0.29 | Pad data ready | Stick click |
| D4 | P0.04 | I2C SDA | same |
| D5 | P0.05 | I2C SCL | same |
| D6 | P1.11 | Button chip interrupt | Bumper |
| D7 | P1.12 | Pad chip select | Start |
| D8 | P1.13 | Pad SPI clock | Face button / D-pad |
| D9 | P1.14 | Pad MISO | Face button / D-pad |
| D10 | P1.15 | Pad MOSI | Face button / D-pad |
| extra pad | P0.15 | Amp DIN | P4 |
| extra pad | P0.19 | Amp BCLK | P5 |
| extra pad | P1.01 | Amp LRC | Mode |
| extra pad | P1.03 | Mode button, wakes the controller | Face button / D-pad |
| extra pad | P1.05 | Both amps on/off (SD, through resistors) | Trackpad ready |
| extra pad | P1.07 | free | Pad click |
| extra pad | P0.09 | free | DRV2605L trigger |
| extra pad | P0.10 | Joined: touches GND of the other half | DRV2605L enable |

**Pressure is not in this table yet.** It needs 2 analog pins (only D0 to D5 are analog here) and two pins are free. Possible: electrodes on D3 and D4, I2C SDA to P1.07, no data ready wire (the test firmware does not use it). That leaves one free. A capacitance chip on the I2C wires would need none.

On the TCA9555: stick click, bumper, start/select, four face or D-pad buttons, P4, P5, pad click. Six inputs stay free.

## Bench version on the plain XIAO nRF52840 (11 pins)

D7 to D10 pad, D4 and D5 pressure electrodes, D0 LRC, D1 BCLK, D2 DIN, D3 pad data ready (not read yet), D6 A button.
Under the board: NFC1 (P0.09) Steam button, NFC2 (P0.10) joined contact.
The amp needs no on/off pin: it turns off when its clock stops. Sticks, trigger and I2C do not fit in this version.

## To check before drawing a PCB

- **Radio:** Nordic recommends slow signals only on some pins, P1.01 and P1.13 among them. The pad's 4 MHz clock is on P1.13. Measure the wireless link with the pad running.
- **Button delay:** a full display update takes about 12 ms on the shared I2C wires, and buttons wait for it. Update the display in small slices.
- **Pad click:** how the Steam Deck pad senses a press is unknown. Its chip lines 0 to 3 and contacts 9, 10 and 12 are unexplained.
- **Amp or DRV2605L:** the DRV2605L would need 0 to 2 pins in place of the amp's 4.
