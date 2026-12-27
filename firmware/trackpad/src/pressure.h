#ifndef PRESSURE_H
#define PRESSURE_H

#include <stdbool.h>

/* Checks the two wires. 0 or -EIO when they touch ground or each other. */
int pressure_init(void);

/*
 * Measures once, about 1.5 ms. The share of electrode B's signal that reaches A, or of A's
 * that reaches B, in 0.001 %. It falls when the pad is pressed. 0, or -EBUSY when something else keeps the ADC on.
 */
int pressure_read(bool a_to_b, float *share);

#endif
