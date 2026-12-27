/*
 * Between the effects (haptics.c) and the hardware that plays them. For another amplifier, such as
 * the MAX98357A, replace haptics_transistor.c with a file that provides the last five functions.
 */
#ifndef HAPTICS_OUTPUT_H
#define HAPTICS_OUTPUT_H

#include "pad_side.h"

#include <stdbool.h>
#include <stddef.h>

#define HAPTICS_RATE_HZ 4000

/* Writes the next samples, -1..1. Returns false when they are silence. Fine in an interrupt. */
bool haptics_render(enum pad_side side, float *samples, size_t count);

/* 0, or -ENODEV without a motor for this pad */
int haptics_output_init(enum pad_side side);

/* Something is to be played: call haptics_render() until it returns false. */
void haptics_output_start(enum pad_side side);

/* Waits until the motor is off, after HAPTICS_STOP. */
void haptics_output_finish(enum pad_side side);

/* Keeps haptics_render() from running in between. */
unsigned int haptics_output_lock(void);
void haptics_output_unlock(unsigned int key);

#endif
