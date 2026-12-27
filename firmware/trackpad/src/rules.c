#include "rules.h"
#include "haptics.h"

#include <math.h>

/* The controller works in steps of 4 ms. Longer readings are split, so its numbers still fit. */
#define STEP_MS 4

/* Pressure: the lowest and highest 5 % of the range are cut off, clicking has 8 % of play. */
#define PRESS_TRIM 0.05f
#define PRESS_SPAN 0.90f
#define CLICK_PLAY 0.08f

/*
 * A hand that holds the pad changes the sensor more than a finger press does. So the reading just
 * before a touch counts as no press, and later slow changes are followed. Shares per reading.
 */
#define REST_FREE  0.2f   /* no finger: 0.07 s */
#define REST_BELOW 0.1f   /* finger, but less than no press: 0.14 s */
#define REST_LIGHT 0.005f /* finger without a click: 3 s */

/*
 * A press changes both directions about equally, a hand on one electrode's wire mostly the first.
 * In a recording this kept the presses and removed 17 of 22 clicks caused by the wires.
 */
#define WIRE_RATIO 0.5f

#define TICK_MOVE     1500.0f /* smaller moves do not count, which hides shaking */
#define TICK_GAIN_DB  2
#define CLICK_GAIN_DB 6

#define MOUSE_RECENT 8 /* steps averaged for the cursor */
#define MOUSE_LIFT   5 /* last steps before the release, shaky from lifting the finger */
#define GLIDE_TRAVEL 700.0f
#define GLIDE_SPEED  200.0f /* per step */
#define GLIDE_STEPS  100

static void play(enum haptics_type type, int8_t gain_db)
{
	const struct haptics_effect effect = { .type = type, .gain_db = gain_db };

	haptics_play(&effect);
}

static void average(const struct rules *r, int skip, int count, float out[2])
{
	out[0] = out[1] = 0.0f;
	for (int i = 0; i < count; i++) {
		const float *move = r->history[(r->steps - 1 - skip - i) % RULES_HISTORY];

		out[0] += move[0] / count;
		out[1] += move[1] / count;
	}
}

static void mouse_step(struct rules *r, bool touched, float dx, float dy)
{
	float move[2] = { 0.0f, 0.0f };

	if (touched && r->touched) {
		float *slot = r->history[r->steps % RULES_HISTORY];

		slot[0] = dx;
		slot[1] = dy;
		r->steps++;
		r->travel += hypotf(dx, dy);
		average(r, 0, r->steps < MOUSE_RECENT ? r->steps : MOUSE_RECENT, move);
	} else if (touched) {
		r->steps = 0;
		r->travel = 0.0f;
		r->glide = 0.0f;
	} else if (r->touched && r->steps >= RULES_HISTORY) {
		average(r, MOUSE_LIFT, RULES_HISTORY - MOUSE_LIFT, r->speed);
		if (r->travel > GLIDE_TRAVEL && hypotf(r->speed[0], r->speed[1]) > GLIDE_SPEED) {
			r->glide = 1.0f;
		}
	}
	if (!touched && r->glide > 0.0f) {
		move[0] = r->speed[0] * r->glide;
		move[1] = r->speed[1] * r->glide;
		r->glide -= 1.0f / GLIDE_STEPS;
	}
	r->rest[0] += move[0];
	r->rest[1] -= move[1]; /* the pad counts up, a screen down */
}

static void tick_step(struct rules *r, const struct trackpad_settings *settings, bool touched)
{
	if (!touched) {
		return;
	}
	if (!r->touched) {
		r->tick_x = r->x;
		r->tick_y = r->y;
		r->moves = 0;
		return;
	}
	if (hypotf(r->x - r->tick_x, r->y - r->tick_y) > TICK_MOVE) {
		r->tick_x = r->x;
		r->tick_y = r->y;
		r->moves++;
	}
	if (r->moves * TICK_MOVE > settings->tick_travel) {
		r->moves = 0;
		if (settings->local_haptics) {
			play(HAPTICS_TICK, TICK_GAIN_DB);
		}
	}
}

static int16_t whole_steps(float *rest, uint16_t divisor)
{
	const float steps = fmaxf(-INT16_MAX, fminf(INT16_MAX, truncf(*rest / divisor)));

	*rest -= steps * divisor;
	return (int16_t)steps;
}

static float find_press(struct rules *r, bool seen, const float share[2])
{
	float press[2];

	for (int i = 0; i < 2; i++) {
		float follow = r->clicked ? 0.0f : REST_LIGHT;

		if (!r->learned) {
			follow = 1.0f;
		} else if (!seen) {
			follow = REST_FREE;
		} else if (share[i] > r->rest_share[i]) {
			follow = REST_BELOW;
		}
		r->rest_share[i] += (share[i] - r->rest_share[i]) * follow;
		press[i] = r->rest_share[i] - share[i];
	}
	r->learned = true;
	if (!seen) {
		return 0.0f;
	}
	/* Never ends a click: the second direction is noisier. */
	if (!r->clicked && press[1] < WIRE_RATIO * press[0]) {
		return fmaxf(press[1], 0.0f);
	}
	return press[0];
}

static uint16_t update_press(struct rules *r, const struct trackpad_settings *settings, bool touched,
			     float press)
{
	const float point = settings->click_pressure / 100.0f;
	float level;
	bool clicked;

	r->press += (press - r->press) / 2.0f;
	level = (r->press / settings->full_press - PRESS_TRIM) / PRESS_SPAN;
	clicked = r->clicked ? level > fmaxf(point - CLICK_PLAY, 0.0f)
			     : level >= fminf(point + CLICK_PLAY, 1.0f);
	clicked = clicked && touched && settings->click_pressure >= 0;
	if (clicked != r->clicked && settings->local_haptics) {
		play(HAPTICS_CLICK, CLICK_GAIN_DB);
	}
	r->clicked = clicked;
	return (uint16_t)(fmaxf(0.0f, fminf(1.0f, level)) * INT16_MAX);
}

void rules_update(struct rules *r, const struct trackpad_settings *settings, bool seen, bool touched,
		  int x, int y, const float share[2], int elapsed_ms, struct trackpad_state *out)
{
	const uint16_t pressure =
		update_press(r, settings, touched, find_press(r, seen, share));
	int steps;

	for (int turn = 0; turn < settings->quarter_turns; turn++) {
		const int old_x = x;

		x = y;
		y = -old_x;
	}
	r->time_ms += elapsed_ms;
	steps = r->time_ms / STEP_MS;
	r->time_ms %= STEP_MS;

	if (touched && !r->touched) {
		r->x = x;
		r->y = y;
	}
	for (int left = steps; left > 0; left--) {
		const float dx = touched ? (x - r->x) / left : 0.0f;
		const float dy = touched ? (y - r->y) / left : 0.0f;

		r->x += dx;
		r->y += dy;
		mouse_step(r, touched, dx, dy);
		tick_step(r, settings, touched);
		r->touched = touched;
	}

	*out = (struct trackpad_state){
		.x = touched ? x : 0,
		.y = touched ? y : 0,
		.pressure = touched ? pressure : 0,
		.touched = touched,
		.clicked = r->clicked,
		.mouse_x = whole_steps(&r->rest[0], settings->mouse_divisor),
		.mouse_y = whole_steps(&r->rest[1], settings->mouse_divisor),
	};
}
