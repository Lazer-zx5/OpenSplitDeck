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
#define READINGS_HZ  83.0f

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
bool position_find(const int32_t drop[PAD_ROWS][PAD_COLS], uint16_t *x, uint16_t *y)
{
	int32_t row_profile[PAD_ROWS] = { 0 };
	int32_t col_profile[PAD_COLS] = { 0 };
	static bool touched;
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
	touched = drop[row][col] >= (touched ? RELEASE_DROP : TOUCH_DROP);
	if (!touched) {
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

/* Share of the remaining distance a low-pass filter covers per reading */
static float follow(float cutoff)
{
	return 1.0f / (1.0f + READINGS_HZ / (2.0f * 3.14159f * cutoff));
}

/* One Euro filter behind a median of three: steady at rest, quick when the finger moves. */
void position_smooth(bool touched, uint16_t *x, uint16_t *y)
{
	static bool was_touched;
	static int recent[2][3];
	static int next;
	static float last[2];
	static float speed[2];
	static float shown[2];
	uint16_t *const axis[2] = { x, y };
	float share;

	if (!touched) {
		was_touched = false;
		return;
	}
	for (int i = 0; i < 2; i++) {
		float middle;

		if (!was_touched) {
			recent[i][0] = recent[i][1] = recent[i][2] = *axis[i];
			last[i] = shown[i] = *axis[i];
			speed[i] = 0.0f;
		}
		recent[i][next] = *axis[i];
		middle = middle_of(recent[i]);
		speed[i] += follow(SPEED_SMOOTH) * ((middle - last[i]) * READINGS_HZ - speed[i]);
		last[i] = middle;
	}
	was_touched = true;
	next = (next + 1) % 3;

	share = follow(REST_CUTOFF +
		       SPEED_CUTOFF * sqrtf(speed[0] * speed[0] + speed[1] * speed[1]));
	for (int i = 0; i < 2; i++) {
		shown[i] += share * (last[i] - shown[i]);
		*axis[i] = (uint16_t)(shown[i] + 0.5f);
	}
}

bool position_confirm(bool touched, bool motor_on)
{
	static int wait = -1; /* readings until the touch counts, -1 when nothing touches */

	if (!touched) {
		wait = -1;
		return false;
	}
	if (wait < 0) {
		wait = motor_on ? MOTOR_TOUCH_READINGS : TOUCH_READINGS;
	}
	if (wait > 0) {
		wait--;
	}
	return wait == 0;
}
