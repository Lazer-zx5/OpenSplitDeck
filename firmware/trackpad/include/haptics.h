/*
 * Trackpad haptics with the effects of the 2026 Steam Controller. All functions can be called from
 * any thread, none of them waits.
 */
#ifndef HAPTICS_H
#define HAPTICS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum haptics_type {
	HAPTICS_STOP,
	HAPTICS_TICK,  /* short pulse for sliding, 18 ms. One that already plays is not restarted. */
	HAPTICS_CLICK, /* stronger pulse for pressing, 23 ms. Same. */
	HAPTICS_TONE,  /* frequency_hz for duration_ms, 0 = until stopped */
	HAPTICS_SWEEP, /* frequency_hz to end_frequency_hz over duration_ms */
	HAPTICS_PULSE, /* on_us on, off_us off, repeats times */
};

struct haptics_effect {
	enum haptics_type type;
	int8_t gain_db; /* not used by HAPTICS_PULSE */
	uint16_t frequency_hz;
	uint16_t end_frequency_hz;
	uint16_t duration_ms;
	uint16_t lfo_hz;   /* tone: how often its strength goes up and down, 0 = steady */
	uint8_t lfo_depth; /* tone: by how much, 0..100 % */
	uint16_t on_us;
	uint16_t off_us;
	uint16_t repeats;
};

/* 0 or negative errno. trackpad_init() calls this. */
int haptics_init(void);

/* Tick, click and one other effect play at the same time. 0 or -EINVAL. */
int haptics_play(const struct haptics_effect *effect);

/*
 * Plays a haptic report as Steam sends it to the 2026 controller. `data` starts after the report
 * ID. Parts meant for the other pad or the grip motors are ignored. Handles 0x81 pulse,
 * 0x82 tick/click, 0x83 tone and 0x84 sweep. 0, -EINVAL, or -ENOTSUP for the others.
 */
int haptics_report(bool right_pad, uint8_t report_id, const uint8_t *data, size_t len);

/* Overall volume, -24..6 dB. Starts at -3 like the 2026 controller. */
void haptics_set_volume(int8_t db);

bool haptics_active(void);

#endif
