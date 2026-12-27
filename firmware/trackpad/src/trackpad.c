#include "trackpad.h"
#include "haptics.h"
#include "position.h"
#include "pressure.h"
#include "rules.h"
#include "touchpad.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

/* shortcut: one pad per chip, put this into a struct if one board must read both pads */
static struct trackpad_settings settings = TRACKPAD_DEFAULTS;
static struct rules rules;
static int64_t read_at;

int trackpad_configure(const struct trackpad_settings *new)
{
	if (!IN_RANGE(new->click_pressure, -1, 100) || new->mouse_divisor == 0 ||
	    new->full_press == 0 || new->quarter_turns > 3) {
		return -EINVAL;
	}
	settings = *new;
	return 0;
}

int trackpad_init(void)
{
	int err;

	err = haptics_init(); /* first, so the motor is off even if the rest fails */
	if (err == 0) {
		err = touchpad_init();
	}
	if (err == 0) {
		err = pressure_init();
	}
	rules = (struct rules){ 0 };
	read_at = k_uptime_get();
	return err;
}

static int to_axis(uint16_t position)
{
	return position * 2 * INT16_MAX / PAD_MAX - INT16_MAX;
}

int trackpad_read(struct trackpad_state *state)
{
	bool seen;
	uint16_t x = 0;
	uint16_t y = 0;
	float share[2];
	int err;

	/* One after the other: the touch chip is quiet while the pressure is measured. */
	err = touchpad_read(&seen, &x, &y);
	if (err == 0) {
		err = pressure_read(false, &share[0]);
	}
	if (err == 0) {
		err = pressure_read(true, &share[1]);
	}
	if (err != 0) {
		return err;
	}
	rules_update(&rules, &settings, seen, position_confirm(seen, haptics_active()), to_axis(x),
		     -to_axis(y), share, (int)k_uptime_delta(&read_at), state);
	state->raw_press[0] = (int32_t)share[0];
	state->raw_press[1] = (int32_t)share[1];
	return 0;
}
