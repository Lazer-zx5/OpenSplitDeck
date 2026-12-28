/*
 * Steam Deck trackpad with the behaviour of the 2026 Steam Controller: touch, pressure, click and
 * the pad's own haptics. One or two pads per chip. See README.md.
 */
#ifndef TRACKPAD_H
#define TRACKPAD_H

#include "pad_side.h"

#include <stdbool.h>
#include <stdint.h>

struct trackpad_state {
	int16_t x;         /* -32767 left .. 32767 right, 0 while not touched */
	int16_t y;         /* -32767 bottom .. 32767 top, 0 while not touched */
	uint16_t pressure; /* 0..32767, 0 while not touched, see press_without_touch */
	bool touched;
	bool clicked;      /* only while touched, same */
	int32_t raw_press[2]; /* both sensor readings, 0.001 % steps, fall when pressed. For tests. */
	int16_t mouse_x; /* cursor movement since the last reading, right and down positive. It */
	int16_t mouse_y; /* glides on after a flick, like the controller without Steam. */
};

struct trackpad_settings {
	int8_t click_pressure;  /* 0..100 % of full pressure, -1 = never clicks */
	uint16_t tick_travel;   /* finger travel per tick, in units of x and y. 0 = no ticks */
	bool local_haptics;     /* own ticks and clicks. Turn off while Steam sends haptics. */
	uint16_t mouse_divisor; /* pad units per cursor step. 128 for a cursor, 1024 for a wheel. */
	uint16_t full_press;    /* sensor change at full pressure, in 0.001 % steps. Per pad. */
	/*
	 * Pressure and clicks also without a finger, for tests with plastic objects and weights.
	 * Switching it on takes the present load as zero. A hand on the pad can then click.
	 */
	bool press_without_touch;
	uint8_t quarter_turns;  /* how the pad is mounted: turns x and y clockwise by 90 degrees each */
};

/* The 2026 controller's values. full_press is from one user's settings on one pad. */
#define TRACKPAD_DEFAULTS \
	{ .click_pressure = 40, .tick_travel = 5500, .local_haptics = true, \
	  .mouse_divisor = 128, .full_press = 480 }

/* The left pad scrolls: send mouse_y as wheel and mouse_x as sideways wheel. */
#define TRACKPAD_LEFT_DEFAULTS \
	{ .click_pressure = 40, .tick_travel = 5500, .local_haptics = true, \
	  .mouse_divisor = 1024, .full_press = 480 }

/* Starts this pad and learns the untouched state: keep fingers off. 0 or negative errno. */
int trackpad_init(enum pad_side side);

/*
 * Takes one reading, 12 to 16 ms, and plays the pad's own haptics. Call it in a loop, for both pads
 * from the same thread: they share the SPI bus and the ADC. 0 or negative errno: then call trackpad_init() again.
 */
int trackpad_read(enum pad_side side, struct trackpad_state *state);

/* Call from the thread that reads. 0 or -EINVAL. */
int trackpad_configure(enum pad_side side, const struct trackpad_settings *settings);

/*
 * Stops the pad's haptics and switches its touch chip off, from about 1 mA to about 10 uA. Any later
 * trackpad_read() wakes it, and a touch counts from the second reading. Call from the thread that
 * reads. 0 or negative errno.
 */
int trackpad_sleep(enum pad_side side);

#endif
