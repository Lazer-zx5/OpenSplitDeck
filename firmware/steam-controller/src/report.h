/*
 * What the controller says to Steam: its state report and its answers to Steam's questions.
 * No hardware in here, so tests/ can check it on a PC.
 */
#ifndef REPORT_H
#define REPORT_H

#include <pad_side.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define REPORT_SIZE  46
#define ANSWER_MAX   45

#define CLICK_PRESSURE 35 /* percent, the pad clicks 8 above and lets go 8 below */

/* Buttons of one half, by place: the four are the D-pad on the left, A B X Y on the right. */
enum half_button {
	HALF_DOWN,
	HALF_RIGHT,
	HALF_LEFT,
	HALF_UP,
	HALF_BUMPER,
	HALF_STICK,
	HALF_MENU,  /* View on the left, Menu on the right */
	HALF_STEAM, /* quick access on the left, Steam on the right */
	HALF_BACK_TOP,
	HALF_BACK_BOTTOM,
	HALF_TRIGGER, /* trigger pulled through */
	HALF_PAD_TOUCH,
	HALF_PAD_CLICK,
	HALF_BUTTONS,
};

struct half {
	uint16_t buttons; /* one bit per half_button */
	int16_t stick_x;
	int16_t stick_y;
	uint16_t trigger; /* 0..32767 */
	int16_t pad_x;
	int16_t pad_y;
	uint16_t pad_pressure;
};

/* One player holds both halves as one controller. */
void report_one_player(const struct half halves[PAD_SIDES], uint8_t sequence, uint32_t time_us,
		       uint8_t report[REPORT_SIZE]);

/*
 * A half as a controller of its own. Both kinds look the same to a game: the stick is the left one,
 * the four buttons are A B X Y, pad, trigger and bumper are the right ones.
 */
void report_two_players(const struct half *half, uint8_t sequence, uint32_t time_us,
			uint8_t report[REPORT_SIZE]);

/*
 * Handles a command from Steam, [id][length][data...], and writes the answer in the same form.
 * Returns the length of the answer.
 */
size_t report_answer(const uint8_t *command, size_t len, const char *serial, uint32_t now_ms,
		     uint8_t answer[ANSWER_MAX]);

/* False while Steam makes the ticks and clicks of the pads itself. */
bool report_local_haptics(uint32_t now_ms);

#endif
