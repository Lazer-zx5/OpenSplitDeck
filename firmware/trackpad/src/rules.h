/*
 * What the 2026 Steam Controller does with a pad's readings. Written new from the behaviour
 * described by github.com/mwdmwd/sc26re, no code taken from it.
 */
#ifndef RULES_H
#define RULES_H

#include "trackpad.h"

#define RULES_HISTORY 20

struct rules {
	enum pad_side side;
	int time_ms; /* not yet covered by a step */
	float x, y;
	bool untouched_press; /* the setting press_without_touch that rest_share fits */
	bool learned;        /* rest_share is set */
	float rest_share[2]; /* sensor readings without a press */
	float press;
	float shown;          /* the same, steadier, for the reported pressure */
	bool touched;
	bool clicked;

	float tick_x, tick_y;
	int moves;

	float history[RULES_HISTORY][2]; /* movement per step */
	int steps;
	float travel;
	float speed[2]; /* at release */
	float glide;    /* share of that speed left, 1..0 */
	float rest[2];  /* movement too small for a cursor step so far */
};

/*
 * One reading. `seen` is a finger on the pad, `touched` one that also counts as a touch. Position
 * in pad units, both `share`s as from pressure_read(), elapsed_ms since the last reading.
 */
void rules_update(struct rules *r, const struct trackpad_settings *settings, bool seen, bool touched,
		  int x, int y, const float share[2], int elapsed_ms, struct trackpad_state *out);

#endif
