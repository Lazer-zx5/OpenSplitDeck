/*
 * Between the effects (haptics.c) and the hardware that plays them. For another amplifier, such as
 * the MAX98357A, replace haptics_transistor.c with a file that provides the last four functions.
 */
#ifndef HAPTICS_OUTPUT_H
#define HAPTICS_OUTPUT_H

#include <stdbool.h>
#include <stddef.h>

#define HAPTICS_RATE_HZ 4000

/* Writes the next samples, -1..1. Returns false when they are silence. Fine in an interrupt. */
bool haptics_render(float *samples, size_t count);

int haptics_output_init(void);

/* Something is to be played: call haptics_render() until it returns false. */
void haptics_output_start(void);

/* Keeps haptics_render() from running in between. */
unsigned int haptics_output_lock(void);
void haptics_output_unlock(unsigned int key);

#endif
