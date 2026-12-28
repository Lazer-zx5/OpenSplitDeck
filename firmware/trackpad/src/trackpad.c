#include "trackpad.h"
#include "haptics.h"
#include "haptics_output.h"
#include "position.h"
#include "pressure.h"
#include "rules.h"
#include "touchpad.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#define LONGEST_MS 100 /* no reading for longer than this is a pause, not a slow movement */

static struct {
	struct trackpad_settings settings;
	struct rules rules;
	int wait;
	float share[2]; /* last good pressure readings */
	int64_t read_at;
} pads[PAD_SIDES] = {
	[PAD_LEFT] = { .settings = TRACKPAD_LEFT_DEFAULTS },
	[PAD_RIGHT] = { .settings = TRACKPAD_DEFAULTS },
};

int trackpad_configure(enum pad_side side, const struct trackpad_settings *new)
{
	if (!IN_RANGE(new->click_pressure, -1, 100) || new->mouse_divisor == 0 ||
	    new->full_press == 0 || new->quarter_turns > 3) {
		return -EINVAL;
	}
	pads[side].settings = *new;
	return 0;
}

static void forget(enum pad_side side)
{
	pads[side].rules = (struct rules){ .side = side };
	pads[side].wait = 0;
}

int trackpad_init(enum pad_side side)
{
	int err;

	err = haptics_init(side); /* first, so the motor is off even if the rest fails */
	if (err == 0) {
		err = touchpad_init(side);
	}
	if (err == 0) {
		err = pressure_init(side);
	}
	forget(side);
	pads[side].read_at = k_uptime_get();
	return err;
}

int trackpad_sleep(enum pad_side side)
{
	const struct haptics_effect stop = { .type = HAPTICS_STOP };

	if (haptics_play(side, &stop) == 0) {
		haptics_output_finish(side);
	}
	forget(side); /* how the pad is held may change meanwhile */
	return touchpad_sleep(side);
}

static int to_axis(uint16_t position)
{
	return position * 2 * INT16_MAX / PAD_MAX - INT16_MAX;
}

int trackpad_read(enum pad_side side, struct trackpad_state *state)
{
	bool seen;
	bool touched;
	uint16_t x = 0;
	uint16_t y = 0;
	float *const share = pads[side].share;
	int64_t elapsed_ms;
	int err;

	/* One after the other: the touch chip is quiet while the pressure is measured. */
	err = touchpad_read(side, &seen, &x, &y);
	for (int i = 0; i < 2 && err == 0; i++) {
		err = pressure_read(side, i == 1, &share[i]);
		if (err == -EAGAIN) {
			err = 0; /* noise: the last good reading stays */
		}
	}
	if (err != 0) {
		return err;
	}
	elapsed_ms = k_uptime_delta(&pads[side].read_at); /* not inside MIN, which runs it twice */
	/* Not told about haptics: with the amplifier they caused no false touch in 2000 readings */
	touched = position_confirm(&pads[side].wait, seen, false);
	rules_update(&pads[side].rules, &pads[side].settings, seen, touched, to_axis(x),
		     -to_axis(y), share, (int)MIN(elapsed_ms, LONGEST_MS), state);
	state->raw_press[0] = (int32_t)share[0];
	state->raw_press[1] = (int32_t)share[1];
	return 0;
}
