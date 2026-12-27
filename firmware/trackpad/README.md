# Trackpad module

Touch, pressure, click and haptics of a Steam Deck LCD trackpad, behaving like the pads of the 2026 Steam Controller. A Zephyr module for nRF52 chips, built with nRF Connect SDK v3.2.2. Try it with [`TestFW/trackpad-demo`](../TestFW/trackpad-demo/README.md).

## API

```c
#include <trackpad.h>
#include <haptics.h>

struct trackpad_state pad;

int err = trackpad_init();              /* fingers off for half a second */
while (err == 0) {
	err = trackpad_read(&pad);      /* about 16 ms, plays its own ticks and clicks */
	/* pad.x, pad.y, pad.pressure, pad.touched, pad.clicked, pad.mouse_x, pad.mouse_y */
}
```

- `trackpad_configure()` sets click pressure, tick distance, full pressure, how the pad is turned, and the pad's own haptics on or off.
- `haptics_play()` plays a tick, click, tone, sweep or pulse train from any thread.
- `haptics_report()` plays a haptic report as Steam sends it.
- `haptics_set_volume()` sets the overall volume.

All fields are described in [`include/trackpad.h`](include/trackpad.h) and [`include/haptics.h`](include/haptics.h).

## Add it to a firmware

1. In `CMakeLists.txt`, before `find_package(Zephyr ...)`: `list(APPEND EXTRA_ZEPHYR_MODULES <path to this folder>)`
2. In `prj.conf`: `CONFIG_TRACKPAD=y`
3. In the overlay: the `pad` node with `electrode-gpios`, and the `opensplitdeck,pad-motor` node, as in [`trackpad-demo/app.overlay`](../TestFW/trackpad-demo/app.overlay) and [`pad-test/app.overlay`](../TestFW/pad-test/app.overlay). The motor uses PWM1.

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

The rules come from [sc26re](https://github.com/mwdmwd/sc26re), which reverse-engineered the controller. Its README says pressure and clicks are not yet an exact match of Valve's firmware. No code was copied from it.

| | Here |
|---|---|
| Ticks while sliding | same rule: moves over 1500 count, a tick once they pass 5500, +2 dB |
| Click | same rule: on at 48 %, off at 32 % for the default setting of 40, haptic click at both, +6 dB |
| Coordinates, pressure range | same |
| Cursor and glide after a flick | same rule, assuming its 4 ms steps |
| Tick and click feel | own formulas that match the recorded pulses 97 % and 94 % |
| Steam's pulse, tick/click, tone and sweep reports | same meaning |

## What differs

- The transistor pushes the motor one way only, so haptics are weaker than with an amplifier. For the MAX98357A, replace `src/haptics_transistor.c`, see `src/haptics_output.h`.
- About 60 readings a second. The controller reports about every 4 ms.
- A click needs a touch, and the reading just before a touch counts as no press. Otherwise a hand picking up the pad looked like a press. The sensor is also read in both directions, because a hand on its wires changes them differently than a press. This helps but is not perfect: keep those wires short, shielded and out of reach. A light touch without a click also counts as no press after some seconds.
- Full pressure is one user's setting, not a force in grams. Set `full_press` per pad.
- Not included: Steam's haptic scripts (0x85), streamed sound (0x86 to 0x89) and grip rumble (0x80).
- One finger, one pad per chip, right pad only: the left one is not traced yet.

## Checks

`tests/run.sh` checks position, rules and haptics on the PC. It needs gcc, for example in WSL.
