#include "halves.h"

#include <string.h>

/* First payload byte, none that the puck or a controller uses */
#define STATE  0xB1 /* left to right: players and unused time, then the half */
#define ANSWER 0xB2 /* right to left: players and unused time */

#define PLAYERS_SIZE 7
#define GONE_MS      200 /* its buttons are let go then */
#define BATTERY_MS   2000 /* between two battery reports, like the controller */
#define SELDOM       8   /* polls between two comparisons with two players, 32 ms */

_Static_assert(sizeof(struct half) == 16, "sent as it is, both halves run the same firmware");

/* The left half as a part of the right one's controller */
static bool is_part(const struct halves *halves)
{
	return halves->has_right && (!halves->players.two || halves->leaving);
}

struct session *halves_session(struct halves *halves)
{
	if (is_part(halves)) {
		return &halves->right;
	}
	return halves->has_own ? &halves->own : NULL;
}

const uint8_t *halves_key(const struct halves *halves)
{
	if (halves->side == PAD_LEFT) {
		return halves->has_right ? halves->right.key : NULL;
	}
	return halves->has_own ? halves->own.key : NULL;
}

void halves_set_keys(struct halves *halves, const uint8_t *own, const uint8_t *right)
{
	halves->has_own = own != NULL;
	halves->has_right = right != NULL && halves->side == PAD_LEFT;
	halves->leaving = false;
	if (halves->has_own) {
		memcpy(halves->own.key, own, KEY_SIZE);
	}
	if (halves->has_right) {
		memcpy(halves->right.key, right, KEY_SIZE);
	}
	session_search(&halves->own);
	session_search(&halves->right);
}

static bool set_players(struct halves *halves, struct players players, bool leaving)
{
	struct session *const before = halves_session(halves);
	struct session *after;

	halves->players = players;
	halves->leaving = leaving;
	after = halves_session(halves);
	if (after == before) {
		return false;
	}
	/* All slots of a puck share the channel, and each keeps its address */
	if (after != NULL && after->linked && before != NULL && before->linked) {
		after->channel = before->channel;
	} else if (after != NULL) {
		session_search(after);
	}
	return true;
}

static void build_report(struct halves *halves, uint32_t now_ms)
{
	uint8_t *const report = halves->own.report;

	halves->sequence++;
	if (halves->players.two) {
		report_two_players(&halves->half[halves->side], halves->sequence, now_ms * 1000,
				   report);
	} else {
		report_one_player(halves->half, halves->sequence, now_ms * 1000, report);
	}
}

static void report_power(struct halves *halves, uint32_t now_ms)
{
	const struct half *const own = &halves->half[halves->side];
	const struct half *const other = halves->players.two ? own : &halves->half[!halves->side];

	if (now_ms - halves->battery_ms >= BATTERY_MS) {
		halves->battery_ms = now_ms;
		halves->own.battery_due = report_battery(own, other, halves->own.battery);
	}
}

bool halves_change_players(struct halves *halves, bool two)
{
	const struct players players = { .changes = halves->players.changes + 1, .two = two };

	if (two == halves->players.two) {
		return false;
	}
	return set_players(halves, players, two && halves->has_right && halves->other_here);
}

bool halves_update(struct halves *halves, const struct half *half, uint32_t now_ms)
{
	bool follow = false;

	halves->half[halves->side] = *half;
	if (halves->other_here && now_ms - halves->other_ms > GONE_MS) {
		halves->other_here = false;
		halves->half[!halves->side] = (struct half){ 0 };
		follow = set_players(halves, halves->players, false);
	}
	build_report(halves, now_ms);
	report_power(halves, now_ms);
	return follow;
}

bool halves_puck_frame(struct halves *halves, const uint8_t frame[FRAME_SIZE], uint32_t now_ms,
		       uint8_t reply[FRAME_SIZE], bool *send_state)
{
	struct session *const session = halves_session(halves);
	const bool part = is_part(halves);
	const bool replies = session_receive(session, frame, now_ms, reply);

	*send_state = replies && halves->has_right && session_is_poll(frame) &&
		      (part || ++halves->polls % SELDOM == 0);
	return replies && !part;
}

uint16_t halves_unused(struct halves *halves, uint16_t own_s)
{
	const uint16_t other_s = halves->other_unused_s;

	halves->unused_s = own_s;
	if (halves->players.two || !halves->other_here || own_s == HALVES_SLEEP) {
		return own_s;
	}
	return other_s == HALVES_SLEEP || other_s < own_s ? other_s : own_s;
}

static size_t put_players(const struct halves *halves, uint8_t type, uint8_t *frame)
{
	frame[0] = 1 + PLAYERS_SIZE;
	frame[1] = 0;
	frame[2] = type;
	frame[3] = halves->players.two;
	memcpy(&frame[4], &halves->players.changes, sizeof(halves->players.changes));
	memcpy(&frame[8], &halves->unused_s, sizeof(halves->unused_s));
	return 3 + PLAYERS_SIZE;
}

void halves_state(const struct halves *halves, uint8_t frame[FRAME_SIZE])
{
	const size_t at = put_players(halves, STATE, frame);

	memcpy(&frame[at], &halves->half[halves->side], sizeof(struct half));
	frame[0] += sizeof(struct half);
}

bool halves_other_frame(struct halves *halves, const uint8_t frame[FRAME_SIZE], uint32_t now_ms,
			uint8_t reply[FRAME_SIZE], bool *follow)
{
	const bool is_right = halves->side == PAD_RIGHT;
	const uint8_t *const state = &frame[3 + PLAYERS_SIZE];
	struct half *const left = &halves->half[PAD_LEFT];
	struct players players = { .two = frame[3] != 0 };
	int32_t newer;

	*follow = false;
	if (frame[2] != (is_right ? STATE : ANSWER) ||
	    frame[0] != 1 + PLAYERS_SIZE + (is_right ? sizeof(struct half) : 0)) {
		return false;
	}
	halves->other_here = true;
	halves->other_ms = now_ms;
	memcpy(&players.changes, &frame[4], sizeof(players.changes));
	memcpy(&halves->other_unused_s, &frame[8], sizeof(halves->other_unused_s));
	newer = (int32_t)(players.changes - halves->players.changes);
	/* Changed on both at once: the right half decides. This also ends `leaving`. */
	if (newer > 0 || (newer == 0 && !is_right)) {
		*follow = set_players(halves, players, false);
	}
	if (!is_right) {
		return false;
	}
	if (newer > 0 || memcmp(left, state, sizeof(*left)) != 0) {
		memcpy(left, state, sizeof(*left));
		build_report(halves, now_ms); /* at once, not with our own next reading */
	}
	(void)put_players(halves, ANSWER, reply);
	return true;
}
