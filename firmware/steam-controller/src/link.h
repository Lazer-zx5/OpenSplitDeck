/* The radio link to the puck. */
#ifndef LINK_H
#define LINK_H

#include "session.h"

/* `serial` is this controller's own number and must stay valid. */
int link_init(const char *serial);

/* The puck to look for, or NULL for none. */
void link_set_key(const uint8_t key[KEY_SIZE]);

/* The state to send from now on. Call it at least a few times per second. */
void link_update(const uint8_t report[REPORT_SIZE]);

/* Steam can turn the controller off. It then stays silent until link_wake(). */
bool link_is_off(void);
void link_wake(void);

bool link_is_up(void);

/* For the status line. Counted since the start, damaged ones only while the link is up. */
struct link_counts {
	uint8_t channel;
	uint32_t heard;
	uint32_t answered;
	uint32_t damaged;
};
struct link_counts link_counts(void);

#endif
