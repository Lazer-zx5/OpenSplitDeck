#include "position.h"

#include <math.h>

/*
 * Measured on the right pad: a finger hovering at 1 mm drops readings by up to 420, the lightest
 * touch by at least 1130. A touch ends at the lower limit, so a light one does not flicker.
 */
#define TOUCH_DROP   1000
#define RELEASE_DROP 750

/* A reading this far above rest means that rest was learned with a finger on the pad. */
#define WRONG_REST 600

/* Grid positions a fingertip reaches at the pad's edges, in thousandths of a line. Measured. */
#define EDGE_LOW   200
#define EDGE_HIGH  6700

/* Weaker drops are mostly noise and pull the position about. */
#define NOISE_DROP 200

/*
 * Smoothing, tuned on recordings: low-pass cutoff in Hz for a resting finger, and how much it
 * rises per unit of speed (positions per second). Higher follows faster but shakes more.
 */
#define REST_CUTOFF  3.0f
#define SPEED_CUTOFF 0.01f
#define SPEED_SMOOTH 1.0f /* cutoff in Hz for the speed itself */

/* The longest false touch while buzzing lasted 4 readings, of 20 recorded. */
#define MOTOR_TOUCH_READINGS 5
#define TOUCH_READINGS       2 /* hides single bad readings */

static int max_int(int a, int b)
{
	return a > b ? a : b;
}

static int min_int(int a, int b)
{
	return a < b ? a : b;
}

/* Weighted centre of the lines around the peak, reversed because both axes run backwards. */
static uint16_t centre(const int32_t *profile, int count, int peak)
{
	int64_t sum = 0;
	int64_t moment = 0;
	int32_t pos;

	for (int i = max_int(0, peak - 2); i <= min_int(count - 1, peak + 2); i++) {
		sum += profile[i];
		moment += (int64_t)profile[i] * i;
	}
	pos = (int32_t)(moment * 1000 / sum);
	pos = max_int(EDGE_LOW, min_int(EDGE_HIGH, pos));
	return (uint16_t)((EDGE_HIGH - pos) * PAD_MAX / (EDGE_HIGH - EDGE_LOW));
}

/* shortcut: follows the strongest touch only, revisit if two fingers must be told apart. */
bool position_find(struct position *p, const int32_t drop[PAD_ROWS][PAD_COLS], uint16_t *x,
		   uint16_t *y)
{
	int32_t row_profile[PAD_ROWS] = { 0 };
	int32_t col_profile[PAD_COLS] = { 0 };
	int row = 0;
	int col = 0;

	for (int r = 0; r < PAD_ROWS; r++) {
		for (int c = 0; c < PAD_COLS; c++) {
			if (drop[r][c] > drop[row][col]) {
				row = r;
				col = c;
			}
		}
	}
	p->touched = drop[row][col] >= (p->touched ? RELEASE_DROP : TOUCH_DROP);
	if (!p->touched) {
		return false;
	}

	/* A finger also raises far-away crossings, so negative and weak drops count as zero. */
	for (int r = 0; r < PAD_ROWS; r++) {
		for (int c = max_int(0, col - 1); c <= min_int(PAD_COLS - 1, col + 1); c++) {
			row_profile[r] += max_int(0, drop[r][c] - NOISE_DROP);
		}
	}
	for (int c = 0; c < PAD_COLS; c++) {
		for (int r = max_int(0, row - 1); r <= min_int(PAD_ROWS - 1, row + 1); r++) {
			col_profile[c] += max_int(0, drop[r][c] - NOISE_DROP);
		}
	}

	*x = centre(row_profile, PAD_ROWS, row);
	*y = centre(col_profile, PAD_COLS, col);
	return true;
}

void position_learn_rest(int32_t rest[PAD_ROWS][PAD_COLS], const int32_t drop[PAD_ROWS][PAD_COLS])
{
	for (int r = 0; r < PAD_ROWS; r++) {
		for (int c = 0; c < PAD_COLS; c++) {
			/* Slow, about 12 s, or a finger that comes down slowly is learned as rest. */
			rest[r][c] -= drop[r][c] < -WRONG_REST ? drop[r][c] * 32 : drop[r][c];
		}
	}
}

static int middle_of(const int v[3])
{
	return max_int(min_int(v[0], v[1]), min_int(max_int(v[0], v[1]), v[2]));
}

/* Share of the remaining distance a low-pass filter covers in this time */
static float follow(float cutoff, float seconds)
{
	return 1.0f / (1.0f + 1.0f / (2.0f * 3.14159f * cutoff * seconds));
}

/* One Euro filter behind a median of three: steady at rest, quick when the finger moves. */
void position_smooth(struct position *p, bool touched, int elapsed_ms, uint16_t *x, uint16_t *y)
{
	const float seconds = max_int(1, min_int(100, elapsed_ms)) / 1000.0f;
	uint16_t *const axis[2] = { x, y };
	float share;

	if (!touched) {
		p->smoothing = false;
		return;
	}
	for (int i = 0; i < 2; i++) {
		float middle;

		if (!p->smoothing) {
			p->recent[i][0] = p->recent[i][1] = p->recent[i][2] = *axis[i];
			p->last[i] = p->shown[i] = *axis[i];
			p->speed[i] = 0.0f;
		}
		p->recent[i][p->next] = *axis[i];
		middle = middle_of(p->recent[i]);
		p->speed[i] += follow(SPEED_SMOOTH, seconds) *
			       ((middle - p->last[i]) / seconds - p->speed[i]);
		p->last[i] = middle;
	}
	p->smoothing = true;
	p->next = (p->next + 1) % 3;

	share = follow(REST_CUTOFF + SPEED_CUTOFF * hypotf(p->speed[0], p->speed[1]), seconds);
	for (int i = 0; i < 2; i++) {
		p->shown[i] += share * (p->last[i] - p->shown[i]);
		*axis[i] = (uint16_t)(p->shown[i] + 0.5f);
	}
}

bool position_confirm(int *wait, bool touched, bool motor_on)
{
	/* 0 when nothing touches, otherwise 1 more than the readings until the touch counts */
	if (!touched) {
		*wait = 0;
	} else if (*wait == 0) {
		*wait = motor_on ? MOTOR_TOUCH_READINGS : TOUCH_READINGS;
	} else if (*wait > 1) {
		(*wait)--;
	}
	return *wait == 1;
}
