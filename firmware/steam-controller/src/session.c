#include "session.h"

#include <string.h>

#define NUMBER_MASK 0x07
#define CHANNEL_MAX 100

/* First payload byte */
#define PUCK_HELLO   0xE1
#define PUCK_POLL    0xE3
#define PUCK_CHANNEL 0xE4
#define PUCK_AWAKE   0xE7
#define OUR_REPORT   0xF1
#define OUR_STATUS   0xF3

/* Parts of a poll and of a report: [length][type][data...] */
#define PART_WRITE   0x01
#define PART_READ    0x03
#define PART_ANSWER  0x04
#define PART_HAPTICS 0x05
#define PART_REPORT  0x06

#define TURN_OFF 0x9F

void session_search(struct session *session)
{
	session->linked = false;
	session->channel = 2;
	memcpy(session->base, "ibex", 4);
	session->prefix = 0x10;
	session->answer_len = 0;
}

static void hello(struct session *session, const uint8_t *payload, size_t len)
{
	if (len != 18 || memcmp(&payload[1], session->key, KEY_SIZE) != 0 ||
	    payload[9] > CHANNEL_MAX) {
		return; /* another controller's puck */
	}
	session->linked = true;
	session->channel = payload[9];
	memcpy(session->base, &payload[13], 4);
	session->prefix = payload[17];
}

static void command(struct session *session, const uint8_t *data, size_t len, uint32_t now_ms)
{
	if (len >= 6 && data[0] == TURN_OFF && memcmp(&data[2], "off!", 4) == 0) {
		session_turn_off();
		return;
	}
	session->answer_len = report_answer(data, len, session->serial, now_ms, session->answer);
	session->answer_sent = false;
}

/* False for a frame that is not well formed. Nothing of it is used then. */
static bool parts_fit(const uint8_t *payload, size_t len)
{
	size_t at = 1;

	while (at < len) {
		if (at + 2 > len || at + 2 + payload[at] > len) {
			return false;
		}
		at += 2 + payload[at];
	}
	return true;
}

static void poll(struct session *session, const uint8_t *payload, size_t len, uint32_t now_ms)
{
	for (size_t at = 1; at < len; at += 2 + payload[at]) {
		const uint8_t *const data = &payload[at + 2];

		if (payload[at + 1] == PART_WRITE) {
			command(session, data, payload[at], now_ms);
		} else if (payload[at + 1] == PART_HAPTICS && payload[at] > 0) {
			session_haptics(data[0], &data[1], payload[at] - 1);
		}
		/* PART_READ asks for the answer, which goes out with the next poll anyway */
	}
}

static size_t put_part(uint8_t *to, uint8_t type, const uint8_t *data, size_t len)
{
	to[0] = len;
	to[1] = type;
	memcpy(&to[2], data, len);
	return 2 + len;
}

static void build_report(struct session *session, bool with_answer, bool with_battery, uint8_t *reply)
{
	size_t len = 1;

	reply[2] = OUR_REPORT;
	if (with_answer) {
		len += put_part(&reply[2 + len], PART_ANSWER, session->answer, session->answer_len);
	}
	len += put_part(&reply[2 + len], PART_REPORT, session->report, REPORT_SIZE);
	if (with_battery) {
		len += put_part(&reply[2 + len], PART_REPORT, session->battery, BATTERY_SIZE);
	}
	reply[0] = len;
}

bool session_is_poll(const uint8_t frame[FRAME_SIZE])
{
	return frame[0] == 1 && frame[2] == PUCK_POLL;
}

bool session_receive(struct session *session, const uint8_t frame[FRAME_SIZE], uint32_t now_ms,
		     uint8_t reply[FRAME_SIZE])
{
	const uint8_t *const payload = &frame[2];
	const size_t len = frame[0];
	const uint8_t number = frame[1] & NUMBER_MASK;
	bool with_answer = false;
	bool with_battery = false;

	if (len == 0 || len > FRAME_PAYLOAD_MAX) {
		return false;
	}
	if (payload[0] == PUCK_HELLO) {
		hello(session, payload, len);
		return false;
	}
	if (!session->linked) {
		return false;
	}
	reply[1] = number; /* the puck checks that the reply belongs to its question */
	switch (payload[0]) {
	case PUCK_POLL:
		if (!parts_fit(payload, len)) {
			return false;
		}
		if (len > 1) {
			/* The puck waits only briefly after a command, so the answer comes later */
			poll(session, payload, len, now_ms);
			break;
		}
		if (session->answer_sent && number != session->last_number) {
			session->answer_len = 0; /* a new question, so the puck has the answer */
		}
		with_answer = session->answer_len > 0;
		with_battery = session->battery_due && !with_answer; /* both do not fit */
		session->battery_due &= !with_battery;
		break;
	case PUCK_CHANNEL:
		if (len < 2 || payload[1] > CHANNEL_MAX) {
			return false;
		}
		session->channel = payload[1];
		break;
	case PUCK_AWAKE:
		memcpy(&reply[2], (const uint8_t[]){ OUR_STATUS, 1, 0, 0, 1 }, 5);
		reply[0] = 5;
		return true;
	default:
		break;
	}
	build_report(session, with_answer, with_battery, reply);
	session->answer_sent = with_answer;
	session->last_number = number;
	return true;
}
