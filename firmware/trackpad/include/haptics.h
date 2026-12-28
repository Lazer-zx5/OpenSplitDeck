/*
 * Trackpad haptics with the effects of the 2026 Steam Controller. All functions can be called from
 * any thread, none of them waits.
 */
#ifndef HAPTICS_H
#define HAPTICS_H

#include "pad_side.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum haptics_type {
	HAPTICS_STOP,  /* ends everything except a tick or click, which plays to its end */
	HAPTICS_TICK,  /* short pulse for sliding, 18 ms. One that already plays is not restarted. */
	HAPTICS_CLICK, /* stronger pulse for pressing, 23 ms. Same. */
	HAPTICS_TONE,  /* frequency_hz for duration_ms, 0 = until stopped */
	HAPTICS_SWEEP, /* frequency_hz to end_frequency_hz over duration_ms */
	HAPTICS_PULSE, /* on_us on, off_us off, repeats times */
};

struct haptics_effect {
	enum haptics_type type;
	int8_t gain_db; /* -24..24, only for tones and sweeps, as on the controller */
	uint16_t frequency_hz;
	uint16_t end_frequency_hz;
	uint16_t duration_ms;
	uint16_t lfo_hz;   /* tone: how often its strength goes up and down, 0 = steady */
	uint8_t lfo_depth; /* tone: by how much, 0..100 % */
	uint16_t on_us;
	uint16_t off_us;
	uint16_t repeats;
};

/* 0 or a negative error. trackpad_init() calls this. */
int haptics_init(enum pad_side side);

/*
 * One effect of each kind can play at the same time, a new one replaces the last of its kind. A tone
 * of 0 Hz ends the tone. 0, -EINVAL, or -ENODEV before haptics_init().
 */
int haptics_play(enum pad_side side, const struct haptics_effect *effect);

/*
 * Plays a haptic report as Steam sends it to the 2026 controller. `data` starts after the report
 * ID. It reaches the pads that are started, parts for other motors are ignored. Handles 0x81 pulse,
 * 0x82 tick/click, 0x83 tone, 0x84 sweep, 0x85 script and the streamed sound 0x86, 0x87 and 0x89.
 * 0, -EINVAL, or -ENOTSUP for the others: 0x80 rumble and 0x88 stereo sound are for the grip motors.
 */
int haptics_report(uint8_t report_id, const uint8_t *data, size_t len);

/*
 * Which pad of the controller this one stands for in haptics_report(), its own side at the start.
 * A half that is a controller of its own is the right pad.
 */
void haptics_set_role(enum pad_side side, enum pad_side role);

/* Overall volume of all pads, -24..6 dB. Starts at -3 like the 2026 controller. */
void haptics_set_volume(int8_t db);

bool haptics_active(enum pad_side side);

#endif
