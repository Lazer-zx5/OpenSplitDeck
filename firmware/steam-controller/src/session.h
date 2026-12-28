/*
 * The conversation between the 2026 Steam Controller and its puck, as described in OpenPuck
 * docs/PROTOCOL.md. The puck asks, the controller answers. No hardware in here, see tests/.
 *
 * A frame in memory: [length][packet number and flags][payload...], length counts the payload.
 */
#ifndef SESSION_H
#define SESSION_H

#include "report.h"

#define FRAME_PAYLOAD_MAX 96
#define FRAME_SIZE        (2 + FRAME_PAYLOAD_MAX)
#define KEY_SIZE          8
#define RECORD_SIZE       24 /* key, then the serial number of the other side */

struct session {
	uint8_t key[KEY_SIZE];
	const char *serial;

	/* Where to listen. The meeting point until the puck of this key was heard. */
	bool linked;
	uint8_t channel;
	uint8_t base[4];
	uint8_t prefix;

	uint8_t report[REPORT_SIZE];
	uint8_t battery[BATTERY_SIZE];
	bool battery_due; /* goes out once, with the next poll that has room */
	uint8_t answer[ANSWER_MAX];
	uint8_t answer_len;  /* 0 = none */
	bool answer_sent;    /* in the last reply */
	uint8_t last_number;
};

/* Starts looking for the puck. */
void session_search(struct session *session);

/* A poll that carries nothing else: the puck is silent for a while after the reply. */
bool session_is_poll(const uint8_t frame[FRAME_SIZE]);

/* Handles a received frame. True when `reply` must be sent on the channel the frame came from. */
bool session_receive(struct session *session, const uint8_t frame[FRAME_SIZE], uint32_t now_ms,
		     uint8_t reply[FRAME_SIZE]);

/* What session_receive() calls. Provided by link.c, and by the test. */
void session_haptics(uint8_t report_id, const uint8_t *data, size_t len);
void session_turn_off(void);

#endif
