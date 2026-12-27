#ifndef TOUCHPAD_H
#define TOUCHPAD_H

#include "pad_side.h"

#include <stdbool.h>
#include <stdint.h>

/* Checks the chip, wakes it and learns the untouched readings: keep fingers off. 0 or negative errno. */
int touchpad_init(enum pad_side side);

/* Measures the pad once, also when it sleeps: that wakes it. x and y are 0..1023 and only set when touched. 0 or negative errno. */
int touchpad_read(enum pad_side side, bool *touched, uint16_t *x, uint16_t *y);

/* Switches the chip's measuring circuits off until the next reading. 0 or negative errno. */
int touchpad_sleep(enum pad_side side);

#endif
