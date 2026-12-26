#ifndef TOUCHPAD_H
#define TOUCHPAD_H

#include <stdbool.h>
#include <stdint.h>

/* Checks the chip and learns the untouched readings: keep fingers off. 0 or negative errno. */
int touchpad_init(void);

/* Measures the pad once. x and y are 0..1023 and only set when touched. 0 or negative errno. */
int touchpad_read(bool *touched, uint16_t *x, uint16_t *y);

#endif
