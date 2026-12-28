# Trackpad module

Touch, pressure, click and haptics of a Steam Deck LCD trackpad, behaving like the pads of the 2026 Steam Controller. A Zephyr module for nRF52 chips, built with nRF Connect SDK v3.2.2. Try it with [`TestFW/trackpad-demo`](../TestFW/trackpad-demo/README.md).

## API

```c
#include <trackpad.h>
#include <haptics.h>

struct trackpad_state pad;

int err = trackpad_init(PAD_RIGHT);           /* fingers off for half a second */
while (err == 0) {
	err = trackpad_read(PAD_RIGHT, &pad); /* 12 to 16 ms, plays its own ticks and clicks */
	/* pad.x, pad.y, pad.pressure, pad.touched, pad.clicked, pad.mouse_x, pad.mouse_y */
}
```

- `trackpad_configure()` sets click pressure, tick distance, full pressure, how the pad is turned, and the pad's own haptics on or off.
- `haptics_play()` plays a tick, click, tone, sweep or pulse train from any thread.
- `haptics_report()` plays a haptic report as Steam sends it.
- `haptics_set_volume()` sets the overall volume.
- `trackpad_sleep()` stops the pad's haptics and switches its touch chip off. The next `trackpad_read()` wakes it.

Every call except `haptics_report()` and `haptics_set_volume()` takes the pad, `PAD_LEFT` or `PAD_RIGHT`. With two pads, call `trackpad_init()` for each and read them in turn from one thread. That gives about 32 readings a second per pad.

To wake up by touch, sleep between checks. A touch counts from the second reading:

```c
do {
	trackpad_sleep(PAD_RIGHT);
	k_msleep(100);
	trackpad_read(PAD_RIGHT, &pad);
	err = trackpad_read(PAD_RIGHT, &pad);
} while (err == 0 && !pad.touched);
```

All fields are described in [`include/trackpad.h`](include/trackpad.h) and [`include/haptics.h`](include/haptics.h).

## Add it to a firmware

1. In `CMakeLists.txt`, before `find_package(Zephyr ...)`: `list(APPEND EXTRA_ZEPHYR_MODULES <path to this folder>)`
2. In `prj.conf`: `CONFIG_TRACKPAD=y`
3. In the overlay: the `pad` node with `electrode-gpios`, and the `opensplitdeck,pad-amplifier` node, as in [`trackpad-demo/app.overlay`](../TestFW/trackpad-demo/app.overlay) and [`pad-test/app.overlay`](../TestFW/pad-test/app.overlay). The pad says which `side` it is. Leave the amplifier's I2S unit disabled, the module drives it. The PWM units stay free.
4. For a second pad: another `cirque,1ca037` node with its own chip select, electrodes and the other `side`. Both amplifiers share the three sound wires: SD on Vin plays the left pad, SD through 210k to 3V3 the right one (not tried).

Zephyr's ADC driver can be used from other threads: the module waits for it and holds it off for 1.7 ms twice per reading.

**Not yet tried in either firmware below.** These lines come from reading their code.

OpenSplitDeck, `controller/src/main.c` (it wants 0 to 1023 with both axes swapped, and 0, 0 for no touch):

```c
const int side = CONTROLLER_ID == 0 ? 1 : -1; /* the halves count in opposite directions */

controller_data.padX = pad.touched ? 512 + side * pad.y * 511 / 32767 : 0;
controller_data.padY = pad.touched ? 512 + side * pad.x * 511 / 32767 : 0;
/* pad click is bit 0x40 of the buttons. Remove its old haptic pulses: the pad plays its own. */
```

Rumble there can be `haptics_play()` with a 65 Hz tone, which is what the 2026 controller uses.

2026 controller firmware (sc26re): copy `x`, `y` and `pressure` to the pad fields of its report as they are, `touched` and `clicked` to the button bits, and pass output reports to `haptics_report()`. Set `local_haptics` to false while Steam has turned lizard mode off. sc26re is AGPL-3.0, so a firmware that combines both must follow that licence.

## What matches the 2026 controller

The rules come from [sc26re](https://github.com/mwdmwd/sc26re), which reverse-engineered the controller. Its README says pressure and clicks are not yet an exact match of Valve's firmware. No code was copied from it. The notes of Steam's scripts (pitch, length, strength) are the values it found in Valve's firmware.

| | Here |
|---|---|
| Ticks while sliding | same rule: moves over 1500 count, a tick once they pass 5500 |
| Click | same rule: on at 48 %, off at 32 % for the default setting of 40, haptic click at both, none when clicking is off |
| Scrolling with the left pad | same rule: the cursor's, with a divisor of 1024. `mouse_y` is the wheel, `mouse_x` the sideways wheel |
| Coordinates, pressure range | same |
| Cursor and glide after a flick | same rule, assuming its 4 ms steps |
| Tick and click feel | own formulas that match the recorded pulses 97 % and 94 % |
| Steam's pulse, tick/click, tone and sweep reports | same meaning. Different kinds play together, and the gain of ticks and clicks is ignored, as there |
| Steam's scripts 1 to 16 (0x85) | same notes and times. A new one is ignored while one plays |
| Streamed sound (0x86, 0x87, 0x89) | same formats, buffer of 512 bytes and start after 8 ms. As there, the pads take up to 4000 samples a second, and only 0x86 can address the right pad alone |

## What differs

- Haptics need a MAX98357A amplifier per motor (`SteamDeckTrackPads/amplifier-wiring.png`). Its strength is limited to 1.8 V, 220 mA in the motor, because the motor's own limit is unknown (`STRONGEST` in `src/haptics_amplifier.c`). For other hardware see `src/haptics_output.h`.
- The amplifier takes up to 7.5 ms to wake, so the first tick after a second of silence comes about 8 ms later. Awake it takes about 2.4 mA, waiting 0.34 mA (datasheet).
- Tones are 0.8 % lower than asked: the chip's clock gives 3968 instead of 4000 samples a second.
- About 75 readings a second with a finger on the pad, 60 without, half that with two pads. The controller reports about every 4 ms.
- A click needs a touch, and the reading just before a touch counts as no press. Otherwise a hand picking up the pad looked like a press. The sensor is also read in both directions, because a hand on its wires changes them differently than a press. This helps but is not perfect: keep those wires short, shielded and out of reach. A light touch without a click also counts as no press after some seconds.
- Keep the pads off wireless chargers, also mouse charging pads. Their search pulse blinds the pressure sensor for 0.1 s about once a second, and fast clicks then stick.
- Full pressure is one user's setting, not a force in grams. Set `full_press` per pad.
- Not included: grip rumble (0x80) and stereo sound (0x88). On the controller both go to the grip motors, not to the pads. `haptics_report()` answers them with `-ENOTSUP`, so a firmware with grip motors can play them itself.
- Script 16 is a recorded scream on the controller. Here three sweeps imitate its pitch and strength, the recording is Valve's.
- Pressure is measured so that the noise tone seen on the test board cancels, unless it is very strong. Readings spoiled by strong or other noise are dropped and the last good one stays. With constant noise of that kind the pad would not click.
- A pressure measurement holds interrupts back for up to 60 us at a time. Not tested together with Bluetooth.
- `press_without_touch` lets pressure and clicks work without a finger, for tests with weights and plastic objects. Switch it on with nothing on the pad: the load at that moment counts as zero. The zero then follows only upwards, so slow sensor drift stays in the reading.
- An "off" report ends tones, sweeps, pulses, scripts and streamed sound. In sc26re it ends nothing, so an endless tone could not be stopped.
- The reported pressure is smoothed more, for a steady weight. Clicks do not use that smoothing.
- `mouse_x` and `mouse_y` can exceed the -127 to 127 of a USB mouse report. The controller sends the rest with the next report, here the firmware must do that.
- The controller holds the position back while a finger lifts. Here only the smoothing does.
- One finger only.
- Two pads were only tested as one real pad connected as both. The left pad works on its own board: touch, motor and direction (`quarter_turns` 1 in its holder). Its electrodes are swapped in software, clicks were not checked separately.
- Asleep, the chip should take about 10 uA instead of 1 mA by its datasheet. Its power bits confirm that it is off, the current was not measured. The SPI bus and the ADC are left to the firmware.

## What differs from OpenSplitDeck

Where the two projects disagree, the module follows the controller.

| | OpenSplitDeck | Here |
|---|---|---|
| Click | a switch under the pad | pressure |
| Pressure | none | 0 to 32767 |
| Tick | after 120 of 1023 steps along one axis, about 7700 of our units | after moves that add up to 5500 or more, in any direction |
| Haptic click | at press and release, same pulse as a tick | at press and release, stronger than a tick |
| Cursor and scrolling | left to the PC | own, or left to the PC |
| Rumble | buzzes of the pad motor | not included, see above |

## Checks

`tests/run.sh` checks position, rules and haptics on the PC. It needs gcc, for example in WSL.
