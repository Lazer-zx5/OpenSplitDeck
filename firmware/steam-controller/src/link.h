/* The radio link to the puck and to the other half. */
#ifndef LINK_H
#define LINK_H

#include "halves.h"

/* `serial` is this controller's own number and must stay valid. */
int link_init(enum pad_side side, const char *serial, struct players players);

/* The puck's key for this half, and on the left half also that of the right one. NULL for none. */
void link_set_keys(const uint8_t *own, const uint8_t *right);

/* One controller of two halves, or each half is one. The other half follows. */
void link_change_players(bool two);
struct players link_players(void); /* may also have been changed on the other half */

/* The state to send from now on. Call it at least every 100 ms. */
void link_update(const struct half *half);

/* See halves_unused(). Call it after link_update(). */
uint16_t link_unused(uint16_t own_s);

/* Steam can turn the controller off, too. It then stays silent until link_wake(). */
void link_turn_off(void);
bool link_is_off(void);
void link_wake(void);

/*
 * Turned off without power for the radio until link_wake(). Meanwhile link_called() listens for
 * about 2 ms whether the other half calls. link_call() calls it for about 20 ms. True when heard.
 */
void link_sleep(void);
bool link_called(void);
bool link_call(void);

bool link_is_up(void);
bool link_has_other_half(void);

/* For the status line. Counted since the start, damaged ones only while the link is up. */
struct link_counts {
	uint8_t channel;
	uint32_t heard;
	uint32_t answered;
	uint32_t damaged;
	uint32_t other_half; /* frames from the other half */
};
struct link_counts link_counts(void);

#endif
