#include "link.h"

#include <haptics.h>

#include <errno.h>
#include <hal/nrf_radio.h>
#include <string.h>
#include <zephyr/drivers/clock_control/nrf_clock_control.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#define SILENCE_MS 500 /* like the controller: then the puck is looked for again */
#define CALL_CHANNEL 78 /* where a half that wakes up calls the sleeping one */
#define CALL         0xB3 /* first payload byte, next to those in halves.c */
#define SETTLE_US  15  /* the other side needs this to switch from sending to listening */

/* The two addresses the radio listens to */
#define TO_PUCK       0
#define TO_OTHER_HALF 1

struct haptic_report {
	uint8_t id;
	uint8_t len;
	uint8_t data[FRAME_PAYLOAD_MAX];
};

K_MSGQ_DEFINE(haptic_reports, sizeof(struct haptic_report), 16, 1);

static struct halves halves;
static volatile bool off;
static bool asleep;
static bool sending;
static bool restart;
static volatile bool state_due;
static uint32_t heard_ms;
static struct link_counts counts;
static uint8_t received[FRAME_SIZE] __aligned(4);
static uint8_t reply[FRAME_SIZE] __aligned(4);

static void play_reports(struct k_work *work)
{
	struct haptic_report report;

	ARG_UNUSED(work);
	while (k_msgq_get(&haptic_reports, &report, K_NO_WAIT) == 0) {
		/*
		 * Steam's answer to a press is a tick at -4 dB, those for sliding have -9. It comes 10 to
		 * 200 ms late, so the pad makes its own click and this one is left out.
		 * shortcut: fits the strength set in Steam now, tell them apart otherwise if that changes
		 */
		if (report.id == 0x82 && report.len >= 3 && report.data[1] == 1 && (int8_t)report.data[2] > -7) {
			continue;
		}
		/* Steam's ping is script 12 for both grip motors. There are none, so the pads play it. */
		if (report.id == 0x85 && report.len > 0) {
			static const uint8_t pad_for[] = { 0, 1, 2, 0, 1, 2, 6, 2 };

			report.data[0] = pad_for[report.data[0] & 7];
		}
		(void)haptics_report(report.id, report.data, report.len); /* rumble for the grips: left out */
	}
}

static K_WORK_DEFINE(play_work, play_reports);

void session_haptics(uint8_t report_id, const uint8_t *data, size_t len)
{
	struct haptic_report report = { .id = report_id, .len = len };

	memcpy(report.data, data, len);
	(void)k_msgq_put(&haptic_reports, &report, K_NO_WAIT); /* full: this one is lost */
	k_work_submit(&play_work);
}

void session_turn_off(void)
{
	off = true;
}

/* The controller sends its address bits in the other order than this radio. */
static uint32_t reversed(const uint8_t base[4])
{
	return __RBIT(base[0] | base[1] << 8 | base[2] << 16 | (uint32_t)base[3] << 24);
}

static void listen(void)
{
	const struct session *const session = halves_session(&halves);
	const uint8_t *const key = halves_key(&halves);

	if (off || session == NULL) {
		return;
	}
	NRF_RADIO->FREQUENCY = session->channel;
	NRF_RADIO->BASE0 = reversed(session->base);
	NRF_RADIO->PREFIX0 = __RBIT(session->prefix) >> 24;
	NRF_RADIO->RXADDRESSES = BIT(TO_PUCK);
	if (key != NULL) {
		NRF_RADIO->BASE1 = reversed(key);
		NRF_RADIO->PREFIX0 |= __RBIT(key[4]) >> 24 << 8;
		NRF_RADIO->RXADDRESSES = BIT(TO_PUCK) | BIT(TO_OTHER_HALF);
	}
	NRF_RADIO->PACKETPTR = (uint32_t)received;
	NRF_RADIO->TASKS_RXEN = 1;
}

static void stop(void)
{
	NRF_RADIO->TASKS_DISABLE = 1;
	while (NRF_RADIO->STATE != RADIO_STATE_STATE_Disabled) {
	}
	NRF_RADIO->EVENTS_DISABLED = 0;
	(void)NRF_RADIO->EVENTS_DISABLED;
	NVIC_ClearPendingIRQ(RADIO_IRQn);
	sending = false;
}

static void transmit(uint8_t address)
{
	sending = true;
	NRF_RADIO->TXADDRESS = address;
	NRF_RADIO->PACKETPTR = (uint32_t)reply;
	NRF_RADIO->TASKS_TXEN = 1;
}

static void state_is_due(struct k_timer *timer)
{
	ARG_UNUSED(timer);
	state_due = true;
	NVIC_SetPendingIRQ(RADIO_IRQn);
}

static K_TIMER_DEFINE(pause, state_is_due, NULL);

/* Both halves play the part of the controller that they are now. */
static void haptics_role(void)
{
	haptics_set_role(halves.side, halves.players.two ? PAD_RIGHT : halves.side);
}

/* Handles the received frame. True when `reply` must be sent to `address`. */
static bool answer(uint8_t address)
{
	const uint32_t now_ms = k_uptime_get_32();
	bool send_state;
	bool follow;
	bool replies;

	if (address == TO_OTHER_HALF) {
		counts.other_half++;
		replies = halves_other_frame(&halves, received, now_ms, reply, &follow);
		haptics_role();
		if (follow) {
			heard_ms = now_ms;
		}
		return replies;
	}
	heard_ms = now_ms;
	counts.heard++;
	replies = halves_puck_frame(&halves, received, now_ms, reply, &send_state);
	if (send_state) {
		k_timer_start(&pause, K_USEC(HALVES_PAUSE_US), K_NO_WAIT);
	}
	counts.answered += replies;
	return replies;
}

/* Runs after every frame, received or sent, and when something else must be done with the radio. */
static void radio_done(const void *arg)
{
	const uint8_t address = NRF_RADIO->RXMATCH;
	const bool was_sending = sending;

	ARG_UNUSED(arg);
	if (restart) {
		restart = false;
		stop();
		listen();
		return;
	}
	if (NRF_RADIO->EVENTS_DISABLED == 0) {
		if (state_due && !sending && !off && halves_session(&halves) != NULL) {
			stop();
			halves_state(&halves, reply);
			transmit(TO_OTHER_HALF);
		}
		state_due = false;
		return;
	}
	NRF_RADIO->EVENTS_DISABLED = 0;
	(void)NRF_RADIO->EVENTS_DISABLED;
	sending = false;
	if (was_sending) {
		listen();
		return;
	}
	if (NRF_RADIO->CRCSTATUS == 0) {
		counts.damaged += link_is_up();
		listen();
		return;
	}
	if (!answer(address)) {
		listen();
		return;
	}
	k_busy_wait(SETTLE_US);
	transmit(address);
}

/* Another conversation from now on, or the same from the start. Call with interrupts locked. */
static void follow_session(void)
{
	heard_ms = k_uptime_get_32();
	restart = true;
	NVIC_SetPendingIRQ(RADIO_IRQn);
}

static void search(void)
{
	if (halves_session(&halves) != NULL) {
		session_search(halves_session(&halves));
	}
	follow_session();
}

static struct onoff_manager *crystal(void)
{
	return z_nrf_clock_control_get_onoff(CLOCK_CONTROL_NRF_SUBSYS_HF);
}

static int start_crystal(void)
{
	static struct onoff_client client;
	int result;
	int err;

	sys_notify_init_spinwait(&client.notify);
	err = onoff_request(crystal(), &client);
	if (err < 0) {
		return err;
	}
	while (sys_notify_fetch_result(&client.notify, &result) == -EAGAIN) {
		k_msleep(1);
	}
	return result;
}

int link_init(enum pad_side side, const char *serial, struct players players)
{
	const int err = start_crystal();

	if (err < 0) {
		return err;
	}
	halves.side = side;
	halves.players = players;
	halves.own.serial = serial;
	halves.right.serial = serial;
	haptics_role();
	(void)halves_update(&halves, &(struct half){ 0 }, 0); /* nothing touched yet */

	NRF_RADIO->MODE = RADIO_MODE_MODE_Ble_2Mbit;
	NRF_RADIO->MODECNF0 = RADIO_MODECNF0_RU_Fast << RADIO_MODECNF0_RU_Pos;
	NRF_RADIO->TXPOWER = RADIO_TXPOWER_TXPOWER_Pos8dBm;
	NRF_RADIO->PCNF0 = 8 << RADIO_PCNF0_LFLEN_Pos | 3 << RADIO_PCNF0_S1LEN_Pos;
	NRF_RADIO->PCNF1 = FRAME_PAYLOAD_MAX << RADIO_PCNF1_MAXLEN_Pos | 4 << RADIO_PCNF1_BALEN_Pos |
			   RADIO_PCNF1_ENDIAN_Big << RADIO_PCNF1_ENDIAN_Pos;
	NRF_RADIO->CRCCNF = RADIO_CRCCNF_LEN_Two;
	NRF_RADIO->CRCPOLY = 0x11021;
	NRF_RADIO->CRCINIT = 0xFFFF;
	NRF_RADIO->SHORTS = RADIO_SHORTS_READY_START_Msk | RADIO_SHORTS_END_DISABLE_Msk;
	NRF_RADIO->INTENSET = RADIO_INTENSET_DISABLED_Msk;
	IRQ_CONNECT(RADIO_IRQn, 1, radio_done, NULL, 0);
	irq_enable(RADIO_IRQn);
	return 0;
}

void link_set_keys(const uint8_t *own, const uint8_t *right)
{
	const unsigned int lock = irq_lock();

	halves_set_keys(&halves, own, right);
	irq_unlock(lock);
	link_wake();
}

void link_change_players(bool two)
{
	const unsigned int lock = irq_lock();

	if (halves_change_players(&halves, two)) {
		follow_session();
	}
	haptics_role();
	irq_unlock(lock);
}

struct players link_players(void)
{
	const unsigned int lock = irq_lock();
	const struct players players = halves.players;

	irq_unlock(lock);
	return players;
}

void link_update(const struct half *half)
{
	const unsigned int lock = irq_lock();
	const struct session *session;

	if (halves_update(&halves, half, k_uptime_get_32())) {
		follow_session();
	}
	session = halves_session(&halves);
	if (session != NULL && session->linked && k_uptime_get_32() - heard_ms > SILENCE_MS) {
		search();
	}
	irq_unlock(lock);
}

uint16_t link_unused(uint16_t own_s)
{
	const unsigned int lock = irq_lock();
	const uint16_t unused_s = halves_unused(&halves, own_s);

	irq_unlock(lock);
	return unused_s;
}

void link_turn_off(void)
{
	const unsigned int lock = irq_lock();

	off = true;
	follow_session(); /* stops the radio */
	irq_unlock(lock);
}

void link_sleep(void)
{
	if (asleep) {
		return; /* the crystal is given back only once, USB needs it too */
	}
	off = true;
	asleep = true;
	k_timer_stop(&pause);
	irq_disable(RADIO_IRQn);
	stop();
	(void)onoff_release(crystal());
}

/* While asleep the radio is used without its interrupt. */
static bool hear_call(uint32_t us)
{
	NRF_RADIO->EVENTS_DISABLED = 0;
	NRF_RADIO->PACKETPTR = (uint32_t)received;
	NRF_RADIO->TASKS_RXEN = 1;
	for (uint32_t waited = 0; NRF_RADIO->EVENTS_DISABLED == 0; waited += 5) {
		if (waited >= us) {
			stop();
			return false;
		}
		k_busy_wait(5);
	}
	return NRF_RADIO->CRCSTATUS != 0 && received[0] == 1 && received[2] == CALL;
}

static void send_call(void)
{
	reply[0] = 1;
	reply[1] = 0;
	reply[2] = CALL;
	NRF_RADIO->EVENTS_DISABLED = 0;
	transmit(TO_OTHER_HALF);
	for (int waited = 0; NRF_RADIO->EVENTS_DISABLED == 0 && waited < 1000; waited += 5) {
		k_busy_wait(5);
	}
	stop();
}

/* False when the halves do not know each other. */
static bool start_calls(void)
{
	const uint8_t *const key = halves_key(&halves);

	if (key == NULL || start_crystal() < 0) {
		return false;
	}
	NRF_RADIO->FREQUENCY = CALL_CHANNEL;
	NRF_RADIO->BASE1 = reversed(key);
	NRF_RADIO->PREFIX0 = __RBIT(key[4]) >> 24 << 8;
	NRF_RADIO->RXADDRESSES = BIT(TO_OTHER_HALF);
	return true;
}

bool link_called(void)
{
	bool heard = false;

	if (!start_calls()) {
		return false;
	}
	for (int i = 0; i < 3 && !heard; i++) {
		heard = hear_call(700); /* longer than two calls */
	}
	if (heard) {
		k_busy_wait(SETTLE_US);
		send_call();
	}
	(void)onoff_release(crystal());
	return heard;
}

bool link_call(void)
{
	bool heard = false;

	if (!start_calls()) {
		return true; /* nobody to wait for */
	}
	for (int i = 0; i < 50 && !heard; i++) {
		send_call();
		heard = hear_call(300);
	}
	(void)onoff_release(crystal());
	return heard;
}

bool link_is_off(void)
{
	return off;
}

void link_wake(void)
{
	unsigned int lock;

	if (asleep) {
		asleep = false;
		(void)start_crystal();
		stop(); /* also forgets the interrupt of the last call */
		irq_enable(RADIO_IRQn);
	}
	lock = irq_lock();
	off = false;
	/* Or the other half still hears HALVES_SLEEP until the first reading, and sleeps again */
	(void)halves_unused(&halves, 0);
	search();
	irq_unlock(lock);
}

bool link_is_up(void)
{
	const struct session *const session = halves_session(&halves);

	/* As a part of the right half's controller this half needs the right one */
	return !off && session != NULL && session->linked &&
	       (session == &halves.own || halves.other_here);
}

bool link_has_other_half(void)
{
	return halves.other_here;
}

struct link_counts link_counts(void)
{
	const struct session *const session = halves_session(&halves);

	counts.channel = session != NULL ? session->channel : 0;
	return counts;
}
