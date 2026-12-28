#include "report.h"

#include <string.h>

#define REPORT_STATE   0x45
#define REPORT_BATTERY 0x43 /* SDL's TritonBatteryStatus_t */

/* Commands, as named in SDL's controller_constants.h */
#define SET_SETTINGS   0x87
#define GET_SETTINGS   0x89
#define GET_ATTRIBUTES 0x83
#define GET_STRING     0xAE

#define SETTING_LIZARD_MODE 9 /* 0 while Steam is in charge, repeated every few seconds */
#define STEAM_GONE_MS       10000

/* Bits of the state report, OpenPuck docs/PROTOCOL.md 8.1 */
#define BIT_A     0x00000001u
#define BIT_B     0x00000002u
#define BIT_X     0x00000004u
#define BIT_Y     0x00000008u
#define BIT_QUICK 0x00000010u
#define BIT_R3    0x00000020u
#define BIT_VIEW  0x00000040u
#define BIT_R4    0x00000080u
#define BIT_R5    0x00000100u
#define BIT_RB    0x00000200u
#define BIT_DOWN  0x00000400u
#define BIT_RIGHT 0x00000800u
#define BIT_LEFT  0x00001000u
#define BIT_UP    0x00002000u
#define BIT_MENU  0x00004000u
#define BIT_L3    0x00008000u
#define BIT_STEAM 0x00010000u
#define BIT_L4    0x00020000u
#define BIT_L5    0x00040000u
#define BIT_LB    0x00080000u
#define BIT_RPAD_TOUCH 0x00200000u
#define BIT_RPAD_CLICK 0x00400000u
#define BIT_RTRIGGER   0x00800000u
#define BIT_LPAD_TOUCH 0x02000000u
#define BIT_LPAD_CLICK 0x04000000u
#define BIT_LTRIGGER   0x08000000u

static const uint32_t left_bits[HALF_BUTTONS] = {
	BIT_DOWN, BIT_RIGHT, BIT_LEFT, BIT_UP, BIT_LB, BIT_L3, BIT_VIEW, BIT_QUICK,
	BIT_L4, BIT_L5, BIT_LTRIGGER, BIT_LPAD_TOUCH, BIT_LPAD_CLICK,
};
static const uint32_t right_bits[HALF_BUTTONS] = {
	BIT_A, BIT_B, BIT_X, BIT_Y, BIT_RB, BIT_R3, BIT_MENU, BIT_STEAM,
	BIT_R4, BIT_R5, BIT_RTRIGGER, BIT_RPAD_TOUCH, BIT_RPAD_CLICK,
};
static const uint32_t alone_bits[HALF_BUTTONS] = {
	BIT_A, BIT_B, BIT_X, BIT_Y, BIT_RB, BIT_L3, BIT_MENU, BIT_STEAM,
	BIT_R4, BIT_R5, BIT_RTRIGGER, BIT_RPAD_TOUCH, BIT_RPAD_CLICK,
};

static int16_t settings[256];
static bool steam_in_charge;
static uint32_t steam_seen_ms;

static void put16(uint8_t *to, uint16_t value)
{
	to[0] = value;
	to[1] = value >> 8;
}

static void put32(uint8_t *to, uint32_t value)
{
	put16(to, value);
	put16(to + 2, value >> 16);
}

static uint32_t bits(const struct half *half, const uint32_t map[HALF_BUTTONS])
{
	uint32_t result = 0;

	for (int i = 0; i < HALF_BUTTONS; i++) {
		if (half->buttons & (1u << i)) {
			result |= map[i];
		}
	}
	return result;
}

static void start(uint8_t *report, uint8_t sequence, uint32_t time_us)
{
	memset(report, 0, REPORT_SIZE);
	report[0] = REPORT_STATE;
	report[1] = sequence;
	put32(&report[30], time_us); /* time of the motion sensor, which is not sent yet */
}

/*
 * Steam clicks by pressure, from about 2050, and lets go below about 1300. The pressure sent stays
 * on the right side of both, so Steam clicks exactly when the pad does.
 */
static uint16_t steam_pressure(const struct half *half)
{
	const int32_t pressure = half->pad_pressure;
	const int32_t release = (CLICK_PRESSURE - 8) * INT16_MAX / 100;
	const int32_t click = (CLICK_PRESSURE + 8) * INT16_MAX / 100;

	if (!(half->buttons & 1u << HALF_PAD_CLICK)) {
		return pressure < click ? pressure * 1250 / click : 1250;
	}
	return pressure <= release ? 2100 : 2100 + (pressure - release) * (INT16_MAX - 2100) /
						   (INT16_MAX - release);
}

static void put_right_pad(uint8_t *report, const struct half *half)
{
	put16(&report[24], half->pad_x);
	put16(&report[26], half->pad_y);
	put16(&report[28], steam_pressure(half));
}

void report_one_player(const struct half halves[PAD_SIDES], uint8_t sequence, uint32_t time_us,
		       uint8_t report[REPORT_SIZE])
{
	const struct half *const left = &halves[PAD_LEFT];
	const struct half *const right = &halves[PAD_RIGHT];

	start(report, sequence, time_us);
	put32(&report[2], bits(left, left_bits) | bits(right, right_bits));
	put16(&report[6], left->trigger);
	put16(&report[8], right->trigger);
	put16(&report[10], left->stick_x);
	put16(&report[12], left->stick_y);
	put16(&report[14], right->stick_x);
	put16(&report[16], right->stick_y);
	put16(&report[18], left->pad_x);
	put16(&report[20], left->pad_y);
	put16(&report[22], steam_pressure(left));
	put_right_pad(report, right);
}

void report_two_players(const struct half *half, uint8_t sequence, uint32_t time_us,
			uint8_t report[REPORT_SIZE])
{
	start(report, sequence, time_us);
	put32(&report[2], bits(half, alone_bits));
	put16(&report[8], half->trigger);
	put16(&report[10], half->stick_x);
	put16(&report[12], half->stick_y);
	put_right_pad(report, half);
}

uint8_t report_battery_level(int millivolts)
{
	static const struct {
		int16_t millivolts;
		uint8_t percent;
	} curve[] = {
		{ 3300, 1 },  { 3610, 5 },  { 3690, 10 }, { 3730, 20 }, { 3770, 30 }, { 3800, 40 },
		{ 3840, 50 }, { 3870, 60 }, { 3950, 70 }, { 4020, 80 }, { 4110, 90 }, { 4180, 100 },
	};

	if (millivolts < 2500) {
		return 0;
	}
	if (millivolts <= curve[0].millivolts) {
		return 1;
	}
	for (size_t i = 1; i < sizeof(curve) / sizeof(curve[0]); i++) {
		const int from = curve[i - 1].millivolts;
		const int below = curve[i - 1].percent;

		if (millivolts < curve[i].millivolts) {
			return below + (millivolts - from) * (curve[i].percent - below) /
					       (curve[i].millivolts - from);
		}
	}
	return 100;
}

bool report_battery(const struct half *a, const struct half *b, uint8_t report[BATTERY_SIZE])
{
	const struct half *const half =
		a->battery == 0 || (b->battery != 0 && b->battery < a->battery) ? b : a;

	memset(report, 0, BATTERY_SIZE); /* voltages, currents and temperature are not sent */
	report[0] = REPORT_BATTERY;
	report[1] = half->power;
	report[2] = half->battery;
	return half->battery != 0;
}

bool report_local_haptics(uint32_t now_ms)
{
	return !steam_in_charge || now_ms - steam_seen_ms > STEAM_GONE_MS;
}

static size_t text(uint8_t *data, uint8_t which, const char *serial)
{
	/* 3 is the firmware version of the real controller that this imitates */
	const char *const value = which == 0 || which == 1 || which == 4 ? serial
				  : which == 3 ? "a371f66dd017" : "NA";

	data[0] = which;
	strncpy((char *)&data[1], value, 19); /* the rest stays zero */
	if (which == 0 || which == 4) {
		data[1] = 'M'; /* the circuit board's number, Steam refuses it otherwise */
	}
	return 20;
}

size_t report_answer(const uint8_t *command, size_t len, const char *serial, uint32_t now_ms,
		     uint8_t answer[ANSWER_MAX])
{
	/* Tag and value: product, abilities, bootloader, firmware date, board. As the real one. */
	static const uint8_t attributes[] = {
		0x01, 0x02, 0x13, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x0A, 0x2E, 0xF9,
		0xD2, 0x68, 0x04, 0x74, 0xFE, 0x3B, 0x6A, 0x09, 0x48, 0x00, 0x00, 0x00,
	};
	const uint8_t *const data = &command[2];
	uint8_t *const out = &answer[2];
	size_t used = 0;

	if (len < 2 || command[1] > len - 2) {
		return 0;
	}
	len = command[1];
	memset(answer, 0, ANSWER_MAX);
	switch (command[0]) {
	case GET_ATTRIBUTES:
		used = sizeof(attributes);
		memcpy(out, attributes, used);
		break;
	case GET_STRING:
		used = text(out, len > 0 ? data[0] : 1, serial);
		break;
	case SET_SETTINGS:
		steam_seen_ms = now_ms;
		for (size_t i = 0; i + 3 <= len; i += 3) {
			settings[data[i]] = data[i + 1] | data[i + 2] << 8;
			if (data[i] == SETTING_LIZARD_MODE) {
				steam_in_charge = settings[data[i]] == 0;
			}
		}
		break;
	case GET_SETTINGS:
		for (size_t i = 0; i < len && used + 3 <= ANSWER_MAX - 2; i++) {
			out[used] = data[i];
			put16(&out[used + 1], settings[data[i]]);
			used += 3;
		}
		break;
	default:
		break; /* an empty answer, so Steam does not wait for one */
	}
	answer[0] = command[0];
	answer[1] = used;
	return used + 2;
}
