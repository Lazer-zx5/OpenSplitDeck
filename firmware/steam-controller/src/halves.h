/*
 * Two halves that are one controller or two. No hardware in here, see tests/.
 *
 * One player: the right half talks to the puck for both. The left half listens to the same
 * conversation, so it hears Steam's haptics itself, and sends its state to the right half in the
 * pause after a poll. This is the same with the halves together or apart.
 * Two players: each half talks to the puck in its own slot. Now and then they still compare the
 * number of players, so a change on one half reaches the other.
 */
#ifndef HALVES_H
#define HALVES_H

#include "session.h"

/*
 * The puck asks up to four controllers one after the other, at most about 0.6 ms each, and starts
 * again every 4 ms. This long after its own poll a half disturbs nobody.
 */
#define HALVES_PAUSE_US 1500

struct players {
	uint32_t changes; /* the setting with more changes wins */
	bool two;
};

struct halves {
	enum pad_side side;
	struct players players;
	bool leaving; /* two players from now on, the right half does not know yet */
	struct half half[PAD_SIDES];
	bool other_here;
	uint32_t other_ms; /* when the other half was heard last */
	uint8_t sequence;  /* of our reports */
	uint32_t battery_ms; /* when the battery was reported last */
	uint16_t unused_s;
	uint16_t other_unused_s;
	uint8_t polls;
	bool has_own;
	bool has_right;
	struct session own;
	struct session right; /* only on the left half: the right one's place at the puck */
};

/* The key of this half, and on the left half that of the right one. NULL for none. */
void halves_set_keys(struct halves *halves, const uint8_t *own, const uint8_t *right);

/* The conversation to follow now, or NULL without a key. */
struct session *halves_session(struct halves *halves);

/* The key the halves find each other with, or NULL without one. */
const uint8_t *halves_key(const struct halves *halves);

/* The user changes the number of players. True when another conversation must be followed now. */
bool halves_change_players(struct halves *halves, bool two);

/* Takes the state of this half and forgets the other one when it is gone. Returns the same. */
bool halves_update(struct halves *halves, const struct half *half, uint32_t now_ms);

/*
 * How long the controller is unused. Takes the time for this half. The other half counts too while
 * both are one controller. HALVES_SLEEP from one half sends both to sleep.
 */
#define HALVES_SLEEP UINT16_MAX
uint16_t halves_unused(struct halves *halves, uint16_t own_s);

/*
 * A frame of the conversation. True when `reply` must be sent on the channel it came from.
 * `send_state`: send halves_state() to the other half HALVES_PAUSE_US from now.
 */
bool halves_puck_frame(struct halves *halves, const uint8_t frame[FRAME_SIZE], uint32_t now_ms,
		       uint8_t reply[FRAME_SIZE], bool *send_state);
void halves_state(const struct halves *halves, uint8_t frame[FRAME_SIZE]);

/*
 * A frame from the other half. True when `reply` must be sent back to it. `follow`: another
 * conversation must be followed now.
 */
bool halves_other_frame(struct halves *halves, const uint8_t frame[FRAME_SIZE], uint32_t now_ms,
			uint8_t reply[FRAME_SIZE], bool *follow);

#endif
