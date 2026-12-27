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
#define SETTLE_US  15  /* the puck needs this to switch from sending to listening */

struct haptic_report {
	uint8_t id;
	uint8_t len;
	uint8_t data[FRAME_PAYLOAD_MAX];
};

K_MSGQ_DEFINE(haptic_reports, sizeof(struct haptic_report), 16, 1);

static struct session session;
static bool has_key;
static volatile bool off;
static bool sending;
static bool restart;
static uint32_t heard_ms;
static struct link_counts counts;
static uint8_t received[FRAME_SIZE] __aligned(4);
static uint8_t reply[FRAME_SIZE] __aligned(4);

static void play_reports(struct k_work *work)
{
	struct haptic_report report;

	ARG_UNUSED(work);
	while (k_msgq_get(&haptic_reports, &report, K_NO_WAIT) == 0) {
		(void)haptics_report(report.id, report.data, report.len); /* grip motors: none */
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
	const uint32_t base = reversed(session.base);

	if (off || !has_key) {
		return;
	}
	NRF_RADIO->FREQUENCY = session.channel;
	NRF_RADIO->BASE0 = base;
	NRF_RADIO->PREFIX0 = __RBIT(session.prefix) >> 24;
	NRF_RADIO->PACKETPTR = (uint32_t)received;
	NRF_RADIO->TASKS_RXEN = 1;
}

/* Runs after every frame, received or sent. */
static void radio_done(const void *arg)
{
	const bool was_sending = sending;

	ARG_UNUSED(arg);
	sending = false;
	if (restart) {
		restart = false;
		NRF_RADIO->TASKS_DISABLE = 1;
		while (NRF_RADIO->STATE != RADIO_STATE_STATE_Disabled) {
		}
		NRF_RADIO->EVENTS_DISABLED = 0;
		(void)NRF_RADIO->EVENTS_DISABLED;
		listen();
		return;
	}
	NRF_RADIO->EVENTS_DISABLED = 0;
	(void)NRF_RADIO->EVENTS_DISABLED;
	if (was_sending) {
		listen();
		return;
	}
	if (NRF_RADIO->CRCSTATUS == 0) {
		counts.damaged += session.linked;
		listen();
		return;
	}
	heard_ms = k_uptime_get_32();
	counts.heard++;
	if (!session_receive(&session, received, heard_ms, reply)) {
		listen();
		return;
	}
	k_busy_wait(SETTLE_US);
	sending = true;
	counts.answered++;
	NRF_RADIO->PACKETPTR = (uint32_t)reply;
	NRF_RADIO->TASKS_TXEN = 1;
}

/* Looks for the puck from the start. Call with interrupts locked. */
static void search(void)
{
	session_search(&session);
	restart = true;
	NVIC_SetPendingIRQ(RADIO_IRQn);
}

static int start_crystal(void)
{
	static struct onoff_client client;
	int result;
	int err;

	sys_notify_init_spinwait(&client.notify);
	err = onoff_request(z_nrf_clock_control_get_onoff(CLOCK_CONTROL_NRF_SUBSYS_HF), &client);
	if (err < 0) {
		return err;
	}
	while (sys_notify_fetch_result(&client.notify, &result) == -EAGAIN) {
		k_msleep(1);
	}
	return result;
}

int link_init(const char *serial)
{
	const int err = start_crystal();

	if (err < 0) {
		return err;
	}
	session.serial = serial;
	session.report[0] = 0x45; /* nothing touched, until the first link_update() */
	session_search(&session);

	NRF_RADIO->MODE = RADIO_MODE_MODE_Ble_2Mbit;
	NRF_RADIO->MODECNF0 = RADIO_MODECNF0_RU_Fast << RADIO_MODECNF0_RU_Pos;
	NRF_RADIO->TXPOWER = RADIO_TXPOWER_TXPOWER_Pos8dBm;
	NRF_RADIO->PCNF0 = 8 << RADIO_PCNF0_LFLEN_Pos | 3 << RADIO_PCNF0_S1LEN_Pos;
	NRF_RADIO->PCNF1 = FRAME_PAYLOAD_MAX << RADIO_PCNF1_MAXLEN_Pos | 4 << RADIO_PCNF1_BALEN_Pos |
			   RADIO_PCNF1_ENDIAN_Big << RADIO_PCNF1_ENDIAN_Pos;
	NRF_RADIO->CRCCNF = RADIO_CRCCNF_LEN_Two;
	NRF_RADIO->CRCPOLY = 0x11021;
	NRF_RADIO->CRCINIT = 0xFFFF;
	NRF_RADIO->TXADDRESS = 0;
	NRF_RADIO->RXADDRESSES = 1;
	NRF_RADIO->SHORTS = RADIO_SHORTS_READY_START_Msk | RADIO_SHORTS_END_DISABLE_Msk;
	NRF_RADIO->INTENSET = RADIO_INTENSET_DISABLED_Msk;
	IRQ_CONNECT(RADIO_IRQn, 1, radio_done, NULL, 0);
	irq_enable(RADIO_IRQn);
	return 0;
}

void link_set_key(const uint8_t key[KEY_SIZE])
{
	const unsigned int lock = irq_lock();

	has_key = key != NULL;
	if (has_key) {
		memcpy(session.key, key, KEY_SIZE);
	}
	off = false;
	search();
	irq_unlock(lock);
}

void link_update(const uint8_t report[REPORT_SIZE])
{
	const unsigned int lock = irq_lock();

	memcpy(session.report, report, REPORT_SIZE);
	if (session.linked && k_uptime_get_32() - heard_ms > SILENCE_MS) {
		search();
	}
	irq_unlock(lock);
}

bool link_is_off(void)
{
	return off;
}

void link_wake(void)
{
	const unsigned int lock = irq_lock();

	off = false;
	search();
	irq_unlock(lock);
}

bool link_is_up(void)
{
	return has_key && !off && session.linked;
}

struct link_counts link_counts(void)
{
	counts.channel = session.channel;
	return counts;
}
