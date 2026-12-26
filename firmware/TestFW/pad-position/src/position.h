#ifndef POSITION_H
#define POSITION_H

#include <stdbool.h>
#include <stdint.h>

#define PAD_ROWS 8
#define PAD_COLS 8
#define PAD_MAX  1023

/*
 * Finger position from how far each crossing dropped below its untouched reading.
 * x runs left to right and y top to bottom, 0..PAD_MAX. Returns false when nothing touches.
 */
bool position_find(const int32_t drop[PAD_ROWS][PAD_COLS], uint16_t *x, uint16_t *y);

/* Untouched readings are kept times 1 << REST_SHIFT, so slow changes are not rounded away. */
#define REST_SHIFT 10

/* Follows slow drift of the untouched readings. Call after each reading without a touch. */
void position_learn_rest(int32_t rest[PAD_ROWS][PAD_COLS], const int32_t drop[PAD_ROWS][PAD_COLS]);

/*
 * Steadies the position. Call once per reading, touched or not. Single bad readings are dropped
 * and shaking is smoothed, less so the faster the finger moves. Delays a slide by about 30 ms.
 */
void position_smooth(bool touched, uint16_t *x, uint16_t *y);

/*
 * Hides short false touches caused by the vibration motor. Call once per reading. A touch that
 * begins while the motor runs must last longer than others before it counts.
 */
bool position_confirm(bool touched, bool motor_on);

#endif
