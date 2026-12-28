#include "session.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t haptic_id;
static size_t haptic_len;
static bool turned_off;

void session_haptics(uint8_t report_id, const uint8_t *data, size_t len)
{
	(void)data;
	haptic_id = report_id;
	haptic_len = len;
}

void session_turn_off(void)
{
	turned_off = true;
}

static struct session session = {
	.key = { 1, 2, 3, 4, 5, 6, 7, 8 },
	.serial = "FXA9960212345",
	.report = { 0x45, 7 },
};
static uint8_t reply[FRAME_SIZE];

/* As the radio delivers it: exactly the frame, so reading past it is an error */
static bool receive(uint8_t number, const uint8_t *payload, size_t len, uint32_t now_ms)
{
	uint8_t frame[FRAME_SIZE] = { len, number };

	memcpy(&frame[2], payload, len);
	memset(reply, 0xAA, sizeof(reply));
	return session_receive(&session, frame, now_ms, reply);
}

#define RECEIVE(number, now, ...) \
	receive(number, (const uint8_t[]){ __VA_ARGS__ }, \
		sizeof((const uint8_t[]){ __VA_ARGS__ }), now)

static uint32_t buttons(const uint8_t *report)
{
	return report[2] | report[3] << 8 | report[4] << 16 | (uint32_t)report[5] << 24;
}

static void test_meeting(void)
{
	session_search(&session);
	assert(session.channel == 2 && memcmp(session.base, "ibex", 4) == 0);
	assert(!RECEIVE(1, 0, 0xE3)); /* a poll for somebody else */
	assert(!RECEIVE(0, 0, 0xE1, 1, 2, 3, 4, 5, 6, 7, 9, 18, 0, 0, 0, 10, 11, 12, 13, 14));
	assert(!session.linked);
	assert(!RECEIVE(0, 0, 0xE1, 1, 2, 3, 4, 5, 6, 7, 8, 18, 0, 0, 0, 10, 11, 12, 13, 14));
	assert(session.linked && session.channel == 18 && session.prefix == 14);
	assert(session.base[0] == 10 && session.base[3] == 13);
}

static void test_polls(void)
{
	assert(RECEIVE(3, 0, 0xE3));
	assert(reply[0] == 49 && reply[1] == 3 && reply[2] == 0xF1);
	assert(reply[3] == 46 && reply[4] == 6 && reply[5] == 0x45 && reply[6] == 7);

	assert(RECEIVE(5, 0, 0xE4, 80, 2, 0x50));
	assert(reply[1] == 5 && reply[2] == 0xF1 && session.channel == 80);
	assert(!RECEIVE(5, 0, 0xE4, 120));
	assert(session.channel == 80);

	assert(RECEIVE(1, 0, 0xE7, 0, 1));
	assert(reply[0] == 5 && reply[2] == 0xF3 && reply[3] == 1);

	assert(RECEIVE(1, 0, 0xE3, 4, 5, 0x82, 1, 1, 0xF7));
	assert(reply[0] == 49 && haptic_id == 0x82 && haptic_len == 3);
	haptic_id = 0;
	assert(!RECEIVE(1, 0, 0xE3, 1, 5, 0x82, 90, 5, 1)); /* cut off */
	assert(!RECEIVE(1, 0, 0xE3, 1));
	assert(haptic_id == 0);
	assert(RECEIVE(1, 0, 0xE3, 0, 5));
	assert(haptic_id == 0);
}

static void test_answers(void)
{
	/* The unit serial number, asked for the way OpenPuck does */
	assert(RECEIVE(1, 0, 0xE3, 3, 1, 0xAE, 1, 1, 1, 3, 0));
	assert(reply[0] == 49); /* not yet: this window is short */
	assert(RECEIVE(3, 0, 0xE3));
	assert(reply[0] == 49 + 2 + 22 && reply[3] == 22 && reply[4] == 4);
	assert(reply[5] == 0xAE && reply[6] == 0x14 && reply[7] == 1);
	assert(strcmp((char *)&reply[8], "FXA9960212345") == 0);
	assert(RECEIVE(1, 0, 0xE3, 3, 1, 0xAE, 1, 0, 1, 3, 0) && RECEIVE(2, 0, 0xE3));
	assert(strcmp((char *)&reply[8], "MXA9960212345") == 0);
	assert(reply[27] == 46 && reply[28] == 6 && reply[29] == 0x45);
	assert(RECEIVE(2, 0, 0xE3) && reply[0] == 73); /* same number: it was lost */
	assert(RECEIVE(5, 0, 0xE3) && reply[0] == 49);

	assert(RECEIVE(1, 0, 0xE3, 2, 1, 0x83, 0, 1, 3, 0) && RECEIVE(3, 0, 0xE3));
	assert(reply[3] == 27 && reply[5] == 0x83 && reply[6] == 25);
	assert(reply[7] == 1 && reply[8] == 0x02 && reply[9] == 0x13);

	/* The longest answer still fits a frame */
	uint8_t many[64] = { 0xE3, 42, 1, 0x89, 40 };

	assert(receive(1, many, 45, 0) && RECEIVE(3, 0, 0xE3) && reply[0] <= FRAME_PAYLOAD_MAX);

	assert(RECEIVE(1, 0, 0xE3, 3, 1, 0x89, 9, 1)); /* claims more than there is */
	assert(RECEIVE(3, 0, 0xE3) && reply[0] == 49);

	assert(!turned_off);
	RECEIVE(1, 0, 0xE3, 6, 1, 0x9F, 4, 'o', 'f', 'f', '!');
	assert(turned_off);
}

static void test_steam_in_charge(void)
{
	assert(report_local_haptics(1000));
	RECEIVE(1, 1000, 0xE3, 5, 1, 0x87, 3, 9, 0, 0);
	assert(!report_local_haptics(5000));
	assert(report_local_haptics(12000)); /* Steam was closed */
	RECEIVE(1, 13000, 0xE3, 5, 1, 0x87, 3, 9, 0, 0);
	RECEIVE(1, 13001, 0xE3, 5, 1, 0x87, 3, 9, 1, 0);
	assert(report_local_haptics(13002));
}

static void test_players(void)
{
	const struct half halves[PAD_SIDES] = {
		[PAD_LEFT] = { .buttons = 1 << HALF_DOWN | 1 << HALF_MENU | 1 << HALF_PAD_TOUCH, .stick_x = 100,
			       .trigger = 200, .pad_x = -2 },
		[PAD_RIGHT] = { .buttons = 1 << HALF_DOWN | 1 << HALF_MENU | 1 << HALF_PAD_CLICK, .stick_x = 300,
				.trigger = 400, .pad_x = 500, .pad_y = -1, .pad_pressure = 0x1234 },
	};
	uint8_t report[REPORT_SIZE];

	report_one_player(halves, 9, 0x01020304, report);
	assert(report[0] == 0x45 && report[1] == 9 && report[30] == 4 && report[33] == 1);
	/* D-pad down, View, left pad touched, A, Menu, right pad clicked */
	assert(buttons(report) == (0x400 | 0x40 | 0x2000000 | 0x1 | 0x4000 | 0x400000));
	assert(report[6] == 200 && report[8] == (400 & 0xFF));
	assert(report[10] == 100 && report[14] == (300 & 0xFF));
	assert(report[18] == 0xFE && report[19] == 0xFF && report[24] == (500 & 0xFF));
	assert(report[26] == 0xFF);

	/* The left half alone: its D-pad is A B X Y, its pad the right one */
	report_two_players(&halves[PAD_LEFT], 1, 0, report);
	assert(buttons(report) == (0x1 | 0x4000 | 0x200000));
	assert(report[6] == 0 && report[8] == 200 && report[10] == 100 && report[14] == 0);
	assert(report[18] == 0 && report[24] == 0xFE);

	/* The right half alone: its stick moves the player */
	report_two_players(&halves[PAD_RIGHT], 1, 0, report);
	assert(buttons(report) == (0x1 | 0x4000 | 0x400000));
	assert(report[10] == (300 & 0xFF) && report[14] == 0);
}

static int sent_pressure(uint16_t pressure, bool clicked)
{
	const struct half half = { .buttons = clicked << HALF_PAD_CLICK, .pad_pressure = pressure };
	uint8_t report[REPORT_SIZE];

	report_two_players(&half, 1, 0, report);
	return report[28] | report[29] << 8;
}

/* Steam clicks from about 2050 and lets go below about 1300 */
static void test_pressure(void)
{
	assert(sent_pressure(0, false) == 0 && sent_pressure(INT16_MAX, true) == INT16_MAX);
	for (int p = 0; p <= INT16_MAX; p++) {
		assert(sent_pressure(p, false) <= 1250 && sent_pressure(p, true) >= 2100);
		assert(p == 0 || sent_pressure(p, false) >= sent_pressure(p - 1, false));
		assert(p == 0 || sent_pressure(p, true) >= sent_pressure(p - 1, true));
	}
}

static void test_battery(void)
{
	const struct half none = { 0 };
	const struct half low = { .battery = 20, .power = POWER_BATTERY };
	const struct half high = { .battery = 90, .power = POWER_CHARGING };

	assert(report_battery_level(0) == 0 && report_battery_level(2600) == 1);
	assert(report_battery_level(3820) == 45 && report_battery_level(4300) == 100);
	for (int mv = 2501; mv < 4400; mv++) {
		assert(report_battery_level(mv) >= report_battery_level(mv - 1));
	}
	assert(!report_battery(&none, &none, session.battery));
	assert(report_battery(&none, &high, session.battery) && session.battery[2] == 90);
	assert(report_battery(&high, &none, session.battery) && session.battery[1] == 2);
	assert(report_battery(&low, &high, session.battery) && session.battery[2] == 20);
	assert(report_battery(&high, &low, session.battery) && session.battery[2] == 20);

	/* Once, after the state, and not in the short reply to a command or beside an answer */
	session.battery_due = true;
	assert(RECEIVE(1, 0, 0xE3, 2, 1, 0x83, 0) && reply[0] == 49);
	assert(RECEIVE(2, 0, 0xE3) && reply[0] == 49 + 27 + 2 && session.battery_due);
	assert(RECEIVE(3, 0, 0xE3) && reply[0] == 66 && reply[4] == 6 && reply[5] == 0x45);
	assert(reply[51] == 15 && reply[52] == 6 && reply[53] == 0x43 && reply[54] == 1 && reply[55] == 20);
	assert(RECEIVE(4, 0, 0xE3) && reply[0] == 49);
}

int main(void)
{
	test_meeting();
	test_polls();
	test_answers();
	test_steam_in_charge();
	test_players();
	test_pressure();
	test_battery();
	puts("all passed");
	return 0;
}
