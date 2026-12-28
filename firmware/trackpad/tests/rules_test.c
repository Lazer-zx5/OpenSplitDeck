/* Checks rules.c on the PC: gcc -Wall -I../include -I../src rules_test.c ../src/rules.c -lm -o t && ./t */
#include "haptics.h"
#include "rules.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static struct trackpad_settings settings = TRACKPAD_DEFAULTS;
static struct rules r;
static struct trackpad_state out;
static int ticks;
static int clicks;
static float wire; /* same, by a hand on one of the wires */
static float hand; /* change of the sensor by something other than a press */

int haptics_play(enum pad_side side, const struct haptics_effect *effect)
{
	assert(side == PAD_RIGHT);
	ticks += effect->type == HAPTICS_TICK;
	clicks += effect->type == HAPTICS_CLICK;
	return 0;
}

static void reading(bool touched, int x, int y, float press)
{
	const float share[2] = { 53000 - hand - wire - press, 39000 - hand - wire / 4 - press };

	rules_update(&r, &settings, touched, touched, x, y, share, 14, &out);
}

/* Slides right across the pad in `count` readings, returns the cursor movement. */
static int slide(int count)
{
	int moved = 0;

	r = (struct rules){ .side = PAD_RIGHT };
	ticks = 0;
	for (int i = 0; i <= count; i++) {
		reading(true, -32000 + 64000 * i / count, 0, 0);
		moved += out.mouse_x;
		assert(out.mouse_y == 0);
	}
	return moved;
}

static int lift(void)
{
	int moved = 0;

	for (int i = 0; i < 60; i++) {
		reading(false, 0, 0, 0);
		moved += out.mouse_x;
	}
	return moved;
}

static void hold(float press, int count)
{
	while (count--) {
		reading(true, 0, 0, press);
	}
}

int main(void)
{
	float low;
	float high;
	int moved;

	/* Slow slide: a tick every 4 moves of just over 1500, all of the travel reaches the cursor */
	moved = slide(300);
	assert(ticks >= 9 && ticks <= 10);
	assert(moved >= 490 && moved <= 500);
	assert(lift() == 0);

	/* A flick glides on for about 0.4 s, then stops */
	slide(12);
	assert(lift() > 200 && lift() == 0);

	/* Touching again stops the glide */
	slide(12);
	reading(false, 0, 0, 0);
	hold(0, 3);
	assert(out.mouse_x == 0);

	/* Shaking neither ticks nor glides */
	r = (struct rules){ .side = PAD_RIGHT };
	ticks = 0;
	for (int i = 0; i < 200; i++) {
		reading(true, i % 2 * 1400, 0, 0);
	}
	assert(ticks == 0 && lift() == 0);

	/* Clicks above 48 %, ends below 32 %, with a haptic click at both */
	r = (struct rules){ .side = PAD_RIGHT };
	reading(false, 0, 0, 0);
	hold(480 * (0.05f + 0.9f * 0.45f), 15);
	assert(!out.clicked && clicks == 0);
	hold(480 * (0.05f + 0.9f * 0.55f), 15);
	assert(out.clicked && clicks == 1);
	hold(480 * (0.05f + 0.9f * 0.40f), 500); /* a held click stays */
	assert(out.clicked);
	hold(480 * (0.05f + 0.9f * 0.25f), 15);
	assert(!out.clicked && clicks == 2);
	hold(5000, 15);
	assert(out.pressure == 32767 && clicks == 3);
	hold(0, 15);
	assert(out.pressure == 0 && clicks == 4);

	/* Picking it up is no click, and the next touch works as before */
	for (hand = 0; hand < 800; hand += 40) {
		reading(false, 0, 0, 0);
		assert(!out.clicked);
	}
	for (int i = 0; i < 40; i++) {
		reading(false, 0, 0, 0);
	}
	hold(0, 20);
	assert(!out.clicked && out.pressure == 0 && clicks == 4);
	hold(300, 15);
	assert(out.clicked && clicks == 5);
	reading(false, 0, 0, 300); /* lifted: the click ends with the touch */
	assert(!out.clicked && clicks == 6);

	/* The hand lets go during a touch: pressing works again soon */
	hold(0, 20);
	hand = 0;
	hold(0, 60);
	hold(300, 15);
	assert(out.clicked && clicks == 7);
	hold(0, 15);
	assert(clicks == 8);

	/* Touching a wire is no click */
	wire = 500;
	hold(0, 3);
	assert(!out.clicked && clicks == 8);
	wire = 0;
	hold(0, 60);

	/* The hand closes slowly during a touch */
	for (; hand < 100; hand += 0.2f) {
		hold(0, 1);
	}
	assert(clicks == 8);

	/* Fast clicks, 6 a second: each counts and ends */
	r = (struct rules){ .side = PAD_RIGHT };
	hand = 0;
	clicks = 0;
	hold(0, 5);
	for (int i = 0; i < 10; i++) {
		for (int k = 0; k < 11; k++) {
			reading(true, 0, 0, k < 6 ? 340 * sinf(k * 0.6f) : 0);
		}
	}
	assert(clicks == 20);

	/* A plastic object clicks only with the setting, and a weight does not fade */
	for (int i = 0; i < 300; i++) {
		reading(false, 0, 0, 300);
	}
	assert(!out.clicked && out.pressure == 0);
	settings.press_without_touch = true;
	reading(false, 0, 0, 0); /* zero is taken here */
	for (int i = 0; i < 1500; i++) {
		reading(false, 0, 0, 300);
	}
	assert(out.clicked && !out.touched && out.pressure > 32767 * 0.6f);
	for (int i = 0; i < 20; i++) {
		reading(false, 0, 0, 0);
	}
	assert(!out.clicked && out.pressure == 0);
	for (int i = 0; i < 1500; i++) {
		reading(false, 0, 0, 100);
	}
	assert(!out.clicked && out.pressure > 32767 * 0.15f);
	/* Flicker of the sensor hardly shows on a steady weight */
	low = high = out.pressure;
	for (int i = 0; i < 300; i++) {
		reading(false, 0, 0, i % 2 ? 110 : 90);
		low = fminf(low, out.pressure);
		high = fmaxf(high, out.pressure);
	}
	assert(high - low < 32767 * 0.01f);
	settings.press_without_touch = false;
	reading(false, 0, 0, 100);
	assert(out.pressure == 0);
	clicks = 8;

	/* Turned clockwise, the top edge becomes the right one, and the cursor follows */
	r = (struct rules){ .side = PAD_RIGHT };
	settings.quarter_turns = 1;
	reading(true, 0, 0, 0);
	reading(true, 100, 6400, 0);
	assert(out.x == 6400 && out.y == -100);
	for (moved = out.mouse_x; r.steps < 40; moved += out.mouse_x) {
		reading(true, 100, 6400, 0);
	}
	assert(moved > 40);
	settings.quarter_turns = 3;
	reading(true, 100, 6400, 0);
	assert(out.x == -6400 && out.y == 100);
	settings.quarter_turns = 0;

	/* No ticks when Steam makes them, and the click shows in the reported pressure at once */
	settings.tick_travel = 0;
	ticks = 0;
	reading(false, 0, 0, 0);
	for (int x = 0; x < 30000; x += 1000) {
		reading(true, x, 0, 0);
	}
	assert(ticks == 0);
	for (int press = 0; !out.clicked; press += 5) {
		assert(press < 5000);
		reading(true, 0, 0, press);
	}
	assert(out.pressure >= (settings.click_pressure + 8) * INT16_MAX / 100);
	reading(false, 0, 0, 0);
	clicks = 8;

	settings.local_haptics = false;
	hold(5000, 15);
	assert(out.clicked && clicks == 8);
	settings.click_pressure = -1;
	hold(5000, 1);
	assert(!out.clicked && out.pressure == 32767);
	reading(false, 0, 0, 5000);
	assert(out.pressure == 0 && !out.touched);
	puts("All checks passed");
	return 0;
}
