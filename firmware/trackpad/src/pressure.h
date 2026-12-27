#ifndef PRESSURE_H
#define PRESSURE_H

#include "pad_side.h"

#include <stdbool.h>

/* Checks the two wires. 0 or -EIO when they touch ground or each other. */
int pressure_init(enum pad_side side);

/*
 * Measures once, 2 ms, or 4 ms when it has to avoid noise. The share of electrode B's signal that
 * reaches A, or of A's that reaches B, in 0.001 %. It falls when the pad is pressed. 0, -EAGAIN when
 * electrical noise still spoiled it, or -EBUSY when something else keeps the ADC on. *share is then
 * unchanged. Holds back interrupts for up to 60 us at a time.
 */
int pressure_read(enum pad_side side, bool a_to_b, float *share);

#endif
