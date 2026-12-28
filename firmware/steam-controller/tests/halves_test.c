/*
 * Both halves and a puck with two slots, simulated. The puck behaves like OpenPuck: a poll every
 * 4 ms, a slot that went silent is asked every 50 ms, after 5 s every 2 s. With nobody there it asks
 * the slots in turn. It announces itself on its own channel every 25 ms and at the meeting point
 * every 200 ms.
 */
#include "halves.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DISCOVERY 2
#define SILENCE_MS 500 /* as in link.c */

static const uint8_t keys[2][KEY_SIZE] = { { 1, 1, 1, 1, 1, 1, 1, 1 }, { 2, 2, 2, 2, 2, 2, 2, 2 } };

static struct unit {
	struct halves halves;
	struct half input;
	uint32_t heard_ms;
	bool on;
	int haptics;
} units[PAD_SIDES];
static struct unit *running;

static struct slot {
	uint8_t report[REPORT_SIZE];
	uint32_t replied_ms;
	uint32_t asked_ms;
	bool ever;
	int replies;
	uint8_t battery; /* as reported last */
} slots[2];
static uint8_t channel = 18;
static uint32_t now_ms;
static int loss_percent;

void session_haptics(uint8_t report_id, const uint8_t *data, size_t len)
{
	(void)report_id;
	(void)data;
	(void)len;
	running->haptics++;
}

void session_turn_off(void)
{
}

static bool lost(void)
{
	return rand() % 100 < loss_percent;
}

static bool listens(struct unit *unit, uint8_t on_channel, uint8_t slot_base)
{
	const struct session *const session = unit->on ? halves_session(&unit->halves) : NULL;

	return session != NULL && session->channel == on_channel && session->base[0] == slot_base;
}

static void exchange_state(struct unit *from, uint8_t on_channel)
{
	struct unit *const to = &units[from == &units[PAD_LEFT] ? PAD_RIGHT : PAD_LEFT];
	const struct session *const session = halves_session(&to->halves);
	uint8_t frame[FRAME_SIZE] = { 0 };
	uint8_t reply[FRAME_SIZE] = { 0 };
	bool follow;

	assert(from == &units[PAD_LEFT]); /* only the left one starts */
	halves_state(&from->halves, frame);
	if (!to->on || session == NULL || session->channel != on_channel || lost()) {
		return;
	}
	if (halves_other_frame(&to->halves, frame, now_ms, reply, &follow) && !lost()) {
		assert(!follow);
		assert(!halves_other_frame(&from->halves, reply, now_ms, frame, &follow));
		from->heard_ms = follow ? now_ms : from->heard_ms;
	}
}

static void ask(int slot, const uint8_t *payload, size_t len)
{
	uint8_t frame[FRAME_SIZE] = { len, 1 };
	uint8_t reply[FRAME_SIZE] = { 0 };
	const uint8_t asked_on = channel;
	struct unit *sender = NULL;
	struct unit *speaker = NULL;
	bool send_state;

	memcpy(&frame[2], payload, len);
	for (int i = 0; i < PAD_SIDES; i++) {
		uint8_t to_puck[FRAME_SIZE];

		running = &units[i];
		if (!listens(running, asked_on, slot + 1) || lost()) {
			continue;
		}
		running->heard_ms = now_ms;
		if (halves_puck_frame(&running->halves, frame, now_ms, to_puck, &send_state)) {
			assert(speaker == NULL); /* two at once would destroy both replies */
			speaker = running;
			memcpy(reply, to_puck, sizeof(reply));
		}
		if (send_state) {
			sender = running;
		}
	}
	if (speaker != NULL) {
		for (int i = 0; i < PAD_SIDES; i++) {
			running = &units[i];
			if (running != speaker && listens(running, asked_on, slot + 1) && !lost()) {
				uint8_t none[FRAME_SIZE];
				bool state_too;

				assert(!halves_puck_frame(&running->halves, reply, now_ms, none,
							  &state_too));
				assert(!state_too);
			}
		}
		if (!lost()) {
			const size_t part = reply[4] == 6 ? 3 : 5 + reply[3]; /* after an answer */

			assert(reply[part + 1] == 6 && reply[part + 2] == 0x45);
			memcpy(slots[slot].report, &reply[part + 2], REPORT_SIZE);
			if (reply[0] > part + REPORT_SIZE && reply[part + 4 + REPORT_SIZE] == 0x43) {
				slots[slot].battery = reply[part + 6 + REPORT_SIZE];
			}
			slots[slot].replied_ms = now_ms;
			slots[slot].ever = true;
			slots[slot].replies++;
		}
	}
	if (sender != NULL) {
		exchange_state(sender, channel);
	}
}

static void announce(uint8_t on_channel)
{
	for (int slot = 0; slot < 2; slot++) {
		uint8_t frame[FRAME_SIZE] = { 18, 0, 0xE1 };
		uint8_t reply[FRAME_SIZE];
		bool send_state;

		memcpy(&frame[3], keys[slot], KEY_SIZE);
		frame[11] = channel;
		frame[15] = slot + 1;
		for (int i = 0; i < PAD_SIDES; i++) {
			running = &units[i];
			if (listens(running, on_channel, on_channel == DISCOVERY ? 'i' : slot + 1) &&
			    !lost()) {
				assert(!halves_puck_frame(&running->halves, frame, now_ms, reply,
							  &send_state));
				running->heard_ms = now_ms;
			}
		}
	}
}

static bool linked(int slot)
{
	return slots[slot].ever && now_ms - slots[slot].replied_ms < 300;
}

static void run(uint32_t ms)
{
	for (const uint32_t end = now_ms + ms; now_ms != end; now_ms++) {
		if (now_ms % 12 == 0) {
			for (int i = 0; i < PAD_SIDES; i++) {
				struct unit *const unit = &units[i];
				struct session *session;

				if (!unit->on) {
					continue;
				}
				if (halves_update(&unit->halves, &unit->input, now_ms)) {
					unit->heard_ms = now_ms;
				}
				session = halves_session(&unit->halves);
				if (session != NULL && session->linked &&
				    now_ms - unit->heard_ms > SILENCE_MS) {
					session_search(session);
				}
			}
		}
		if (now_ms % 25 == 0) {
			announce(channel);
		}
		if (now_ms % 200 == 0) {
			announce(DISCOVERY);
		}
		if (now_ms % 4 == 0 && !linked(0) && !linked(1)) {
			ask(now_ms / 4 % 2, (const uint8_t[]){ 0xE3 }, 1);
			continue;
		}
		for (int slot = 0; now_ms % 4 == 0 && slot < 2; slot++) {
			const uint32_t silent = now_ms - slots[slot].replied_ms;
			const uint32_t every = !slots[slot].ever || silent > 5000 ? 2000
					       : silent > 2500 ? 50 : 0;

			if (now_ms - slots[slot].asked_ms >= every) {
				slots[slot].asked_ms = now_ms;
				ask(slot, (const uint8_t[]){ 0xE3 }, 1);
			}
		}
	}
}

static uint32_t buttons(int slot)
{
	const uint8_t *const report = slots[slot].report;

	return report[2] | report[3] << 8 | report[4] << 16 | (uint32_t)report[5] << 24;
}

/* The left half holds "down" and its pad, the right one "right" and its pad. */
#define ONE_PLAYER   (0x400u | 0x2 | 0x2000000 | 0x200000)
#define RIGHT_IN_ONE (0x2u | 0x200000)
#define LEFT_ALONE   (0x1u | 0x200000)
#define RIGHT_ALONE  (0x2u | 0x200000)

/* The puck asks a silent slot only every 2 s, and that question can get lost too. */
static uint32_t settle_ms(void)
{
	return loss_percent == 0 ? 2500 : 12500;
}

static bool alive(int slot)
{
	return slots[slot].ever && now_ms - slots[slot].replied_ms < 100;
}

static void expect_one(void)
{
	assert(alive(0) && buttons(0) == ONE_PLAYER && slots[0].report[18] == 11 &&
	       slots[0].report[24] == 22);
	assert(!alive(1));
	assert(!units[0].halves.players.two && !units[1].halves.players.two);
}

static void expect_two(void)
{
	assert(alive(0) && buttons(0) == RIGHT_ALONE && slots[0].report[18] == 0 &&
	       slots[0].report[24] == 22);
	assert(alive(1) && buttons(1) == LEFT_ALONE && slots[1].report[18] == 0 &&
	       slots[1].report[24] == 11);
	assert(units[0].halves.players.two && units[1].halves.players.two);
}

static void change(enum pad_side side, bool two)
{
	if (halves_change_players(&units[side].halves, two)) {
		units[side].heard_ms = now_ms;
	}
}

static void start(void)
{
	memset(units, 0, sizeof(units));
	memset(slots, 0, sizeof(slots));
	for (int i = 0; i < PAD_SIDES; i++) {
		units[i].halves.side = i;
		units[i].halves.own.serial = "FXA9960212345";
		units[i].halves.right.serial = "FXA9960212345";
		units[i].on = true;
		(void)halves_update(&units[i].halves, &units[i].input, now_ms); /* as link_init() */
	}
	units[PAD_LEFT].input = (struct half){ .buttons = 1 << HALF_DOWN | 1 << HALF_PAD_TOUCH,
					       .pad_x = 11 };
	units[PAD_RIGHT].input = (struct half){ .buttons = 1 << HALF_RIGHT | 1 << HALF_PAD_TOUCH,
						.pad_x = 22 };
	halves_set_keys(&units[PAD_LEFT].halves, keys[1], keys[0]);
	halves_set_keys(&units[PAD_RIGHT].halves, keys[0], NULL);
	run(settle_ms());
	expect_one();
}

static void test_changes(void)
{
	for (int side = 0; side < PAD_SIDES; side++) {
		start();
		for (int i = 0; i < 5; i++) {
			change(side, true);
			run(settle_ms() / 25); /* the other one knows long before the puck asks */
			assert(units[!side].halves.players.two);
			run(settle_ms());
			expect_two();
			change(side, false);
			run(loss_percent == 0 ? 200 : 500);
			expect_one();
			run(i * 1500);
			expect_one();
		}
	}
}

static void test_haptics(void)
{
	start();
	units[0].haptics = units[1].haptics = 0;
	for (int i = 0; i < 100; i++) {
		ask(0, (const uint8_t[]){ 0xE3, 4, 5, 0x82, 0, 1, 0xF7 }, 7);
	}
	/* The left half hears them without being asked to */
	assert(units[PAD_RIGHT].haptics > 60 && units[PAD_LEFT].haptics > 60);
	change(PAD_LEFT, true);
	run(settle_ms());
	units[0].haptics = units[1].haptics = 0;
	for (int i = 0; i < 100; i++) {
		ask(1, (const uint8_t[]){ 0xE3, 4, 5, 0x82, 1, 1, 0xF7 }, 7);
	}
	assert(units[PAD_RIGHT].haptics == 0 && units[PAD_LEFT].haptics > 60);
}

static void test_a_half_goes_away(void)
{
	start();
	units[PAD_LEFT].on = false;
	run(300);
	assert(alive(0) && buttons(0) == RIGHT_IN_ONE && slots[0].report[18] == 0);
	assert(!units[PAD_RIGHT].halves.other_here);
	units[PAD_LEFT].on = true;
	run(settle_ms());
	expect_one();

	/* Changed while the other half is off: it follows when it is back */
	units[PAD_RIGHT].on = false;
	run(1000);
	change(PAD_LEFT, true);
	run(settle_ms());
	assert(!alive(0) && alive(1) && buttons(1) == LEFT_ALONE);
	units[PAD_RIGHT].on = true;
	run(3 * settle_ms());
	expect_two();
}

static void test_battery(void)
{
	start();
	units[PAD_LEFT].input.battery = 30;
	units[PAD_RIGHT].input.battery = 70;
	run(2 * settle_ms());
	assert(slots[0].battery == 30);
	change(PAD_LEFT, true);
	run(2 * settle_ms());
	assert(slots[0].battery == 70 && slots[1].battery == 30);
}

static uint16_t unused(enum pad_side side, uint16_t own_s)
{
	return halves_unused(&units[side].halves, own_s);
}

static void test_sleep(void)
{
	start();
	for (int side = 0; side < PAD_SIDES; side++) { /* the half used last counts for both */
		(void)unused(side, 900);
		(void)unused(!side, 3);
		run(150);
		assert(unused(side, 900) == 3 && unused(!side, 3) == 3);
		(void)unused(side, HALVES_SLEEP);
		run(150);
		assert(unused(!side, 0) == HALVES_SLEEP);
	}
	units[PAD_LEFT].on = false;
	run(300);
	assert(unused(PAD_RIGHT, 7) == 7); /* gone: forgotten */

	start();
	(void)unused(PAD_LEFT, HALVES_SLEEP);
	change(PAD_LEFT, true);
	run(settle_ms());
	assert(unused(PAD_RIGHT, 5) == 5); /* two controllers sleep on their own */
}

static void test_both_change_at_once(void)
{
	start();
	units[PAD_LEFT].halves.players.changes = units[PAD_RIGHT].halves.players.changes = UINT32_MAX;
	change(PAD_LEFT, true); /* the counter passes its end */
	run(settle_ms());
	expect_two();

	/* Left goes back and forth, right once: more changes win */
	change(PAD_LEFT, false);
	change(PAD_LEFT, true);
	change(PAD_RIGHT, false);
	run(settle_ms());
	expect_two();

	/* Equally often: the right half wins */
	units[PAD_LEFT].halves.players = (struct players){ .changes = 9, .two = true };
	units[PAD_RIGHT].halves.players = (struct players){ .changes = 9, .two = false };
	run(settle_ms());
	expect_one();
}

static void test_new_channel(void)
{
	start();
	ask(0, (const uint8_t[]){ 0xE4, 42, 2, 0x50 }, 4);
	channel = 42;
	run(settle_ms());
	expect_one();
	change(PAD_LEFT, true);
	run(settle_ms());
	expect_two();
	change(PAD_LEFT, false);
	run(settle_ms());
	ask(0, (const uint8_t[]){ 0xE4, 60, 2, 0x50 }, 4); /* to the right half's slot only */
	channel = 60;
	run(settle_ms());
	change(PAD_LEFT, true);
	run(settle_ms() / 25);
	assert(halves_session(&units[PAD_LEFT].halves) == &units[PAD_LEFT].halves.own);
	assert(units[PAD_LEFT].halves.own.linked && units[PAD_LEFT].halves.own.channel == 60);
	run(settle_ms());
	expect_two();
	channel = 18; /* without telling: found again through the meeting point */
	run(2 * settle_ms());
	expect_two();
}

static void test_one_half_only(void)
{
	start();
	units[PAD_RIGHT].on = false;
	halves_set_keys(&units[PAD_LEFT].halves, keys[1], NULL); /* never paired with the right one */
	run(settle_ms());
	assert(alive(1) && buttons(1) == (0x400u | 0x2000000));
	halves_set_keys(&units[PAD_LEFT].halves, NULL, NULL);
	assert(halves_session(&units[PAD_LEFT].halves) == NULL);
	run(1000);
	assert(!alive(1));
}

/* Nonsense on the halves' address changes nothing. */
static void test_foreign_frames(void)
{
	uint8_t frame[FRAME_SIZE];
	uint8_t reply[FRAME_SIZE];
	bool follow;

	start();
	for (int i = 0; i < 100000; i++) {
		const struct players before = units[PAD_LEFT].halves.players;

		for (size_t b = 0; b < sizeof(frame); b++) {
			frame[b] = rand();
		}
		frame[2] = i % 2 ? 0xB1 : 0xE3;
		assert(!halves_other_frame(&units[PAD_LEFT].halves, frame, now_ms, reply, &follow));
		assert(!follow && memcmp(&before, &units[PAD_LEFT].halves.players, sizeof(before)) == 0);
	}
	run(100);
	expect_one();
}

int main(void)
{
	for (loss_percent = 0; loss_percent <= 20; loss_percent += 10) {
		srand(1);
		test_changes();
		test_haptics();
		test_a_half_goes_away();
		test_battery();
		test_sleep();
		test_both_change_at_once();
		test_new_channel();
		test_one_half_only();
		test_foreign_frames();
	}
	puts("all passed");
	return 0;
}
