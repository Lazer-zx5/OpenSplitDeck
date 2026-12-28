#ifndef POSITION_H
#define POSITION_H

#include <stdbool.h>
#include <stdint.h>

#define PAD_ROWS 8
#define PAD_COLS 8
#define PAD_MAX  1023

/* What one pad remembers between readings. Starts as zeros. */
struct position {
	bool touched;
	int row; /* the strongest crossing's, while touched */
	bool smoothing;
	bool held;
	float last[2];
	float speed[2];
	float shown[2];
};

/*
 * Finger position from how far each crossing dropped below its untouched reading.
 * x runs left to right and y top to bottom, 0..PAD_MAX. Returns false when nothing touches.
 */
bool position_find(struct position *p, const int32_t drop[PAD_ROWS][PAD_COLS], uint16_t *x,
		   uint16_t *y);

/* Untouched readings are kept times 1 << REST_SHIFT, so slow changes are not rounded away. */
#define REST_SHIFT 10

/* Follows slow drift of the untouched readings. Call after each reading without a touch. */
void position_learn_rest(int32_t rest[PAD_ROWS][PAD_COLS], const int32_t drop[PAD_ROWS][PAD_COLS]);

/*
 * Steadies the position. Call once per reading, touched or not, elapsed_ms after the last. A single
 * reading far away is dropped and shaking is smoothed, less so the faster the finger moves.
 */
void position_smooth(struct position *p, bool touched, int elapsed_ms, uint16_t *x, uint16_t *y);

/*
 * Hides short false touches caused by the vibration motor. Call once per reading. A touch that
 * begins while the motor runs must last longer than others before it counts. `wait` is one per pad
 * and starts at 0.
 */
bool position_confirm(int *wait, bool touched, bool motor_on);

#endif
