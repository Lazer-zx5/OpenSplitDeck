/*
 * Haptic demo: the trackpad vibrates under the finger, set live from demo.py.
 *
 * From the PC: "<mode> <Hz> <strength %>", mode b = buzz while touching, t = ticks while sliding,
 * o = off. Answers "set ..." with the same settings, or "!bad settings".
 * To the PC, per reading: "x y" while touched, "x y *" if the motor runs, "-" while not touched,
 * "~" for a touch not trusted yet.
 */
#include "position.h"
#include "touchpad.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <zephyr/device.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#define MIN_HZ        40
#define MAX_HZ        400
#define TICK_DISTANCE 64   /* of PAD_MAX, so about 16 ticks across the pad */
#define FREEZE_MS     1000 /* a frozen program is restarted, which also stops the motor */

struct settings {
	char mode;
	unsigned int hz;
	unsigned int strength;
};

static const struct pwm_dt_spec motor = PWM_DT_SPEC_GET(DT_PATH(zephyr_user));
static const struct device *const usb = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
static const struct device *const watchdog = DEVICE_DT_GET(DT_ALIAS(watchdog0));

static struct settings now = { .mode = 'o', .hz = 160 };
static bool buzzing;

static void motor_off(struct k_work *work)
{
	ARG_UNUSED(work);
	pwm_set_pulse_dt(&motor, 0); /* finishes the wave it is in */
}

static K_WORK_DELAYABLE_DEFINE(tick_end, motor_off);

static void motor_stop(void)
{
	struct k_work_sync sync;

	k_work_cancel_delayable_sync(&tick_end, &sync);
	motor_off(NULL);
	buzzing = false;
}

/* The transistor only switches, so strength is the width of each pulse, at most half a wave. */
static int motor_start(void)
{
	const uint32_t wave = NSEC_PER_SEC / now.hz;

	return pwm_set_dt(&motor, wave, (uint32_t)(wave * asinf(now.strength / 100.0f) / 3.14159f));
}

static int motor_tick(void)
{
	struct k_work_sync sync;
	int err;

	k_work_cancel_delayable_sync(&tick_end, &sync);
	err = motor_start();
	if (err == 0) {
		/* Only after the start, which can wait for the previous wave to end */
		k_work_schedule(&tick_end, K_USEC(USEC_PER_SEC / now.hz / 2));
	}
	return err;
}

/* Returns whether the motor runs. */
static bool update_motor(bool touched, uint16_t x, uint16_t y, bool changed)
{
	static bool was_touched;
	static int tick_x;
	static int tick_y;
	const bool new_touch = touched && !was_touched;
	int err = 0;

	was_touched = touched;
	if (buzzing && (!touched || changed)) {
		motor_stop();
	}
	if (!touched || now.mode == 'o' || now.strength == 0) {
		return false;
	}
	if (now.mode == 'b') {
		if (!buzzing) {
			err = motor_start();
			buzzing = err == 0;
		}
	} else if (new_touch || hypotf(x - tick_x, y - tick_y) >= TICK_DISTANCE) {
		tick_x = x;
		tick_y = y;
		err = motor_tick();
	} else {
		return false;
	}
	if (err != 0) {
		printk("!motor error %d\n", err);
	}
	return err == 0;
}

/* Returns whether new settings arrived. */
static bool read_settings(void)
{
	static char line[24];
	static size_t len;
	bool changed = false;
	unsigned char c;

	while (uart_poll_in(usb, &c) == 0) {
		struct settings wanted;
		char extra;

		if (c != '\n') {
			if (len < sizeof(line)) {
				line[len++] = c;
			}
			continue;
		}
		line[MIN(len, sizeof(line) - 1)] = '\0';
		if (len < sizeof(line) &&
		    sscanf(line, "%c %u %u %c", &wanted.mode, &wanted.hz, &wanted.strength,
			   &extra) == 3 &&
		    (wanted.mode == 'b' || wanted.mode == 't' || wanted.mode == 'o') &&
		    wanted.hz >= MIN_HZ && wanted.hz <= MAX_HZ && wanted.strength <= 100) {
			now = wanted;
			changed = true;
			printk("set %c %u %u\n", now.mode, now.hz, now.strength);
		} else {
			printk("!bad settings\n");
		}
		len = 0;
	}
	return changed;
}

static int start(void)
{
	const struct wdt_timeout_cfg cfg = {
		.window.max = FREEZE_MS,
		.flags = WDT_FLAG_RESET_SOC,
	};
	int channel;

	if (!pwm_is_ready_dt(&motor)) {
		return -ENODEV;
	}
	channel = wdt_install_timeout(watchdog, &cfg);
	return channel < 0 ? channel : wdt_setup(watchdog, 0);
}

int main(void)
{
	int wait = 0;
	int err = start();

	uart_irq_rx_enable(usb); /* the USB port receives nothing until this, even when polled */

	while (err != 0) {
		printk("!start error %d\n", err);
		k_msleep(1000);
	}

	while (true) {
		bool vibrating = false;

		err = touchpad_init(PAD_RIGHT);
		while (err == 0) {
			bool changed = read_settings();
			bool touched;
			uint16_t x;
			uint16_t y;

			wdt_feed(watchdog, 0);
			err = touchpad_read(PAD_RIGHT, &touched, &x, &y);
			if (err != 0) {
				break;
			}
			if (position_confirm(&wait, touched, vibrating)) {
				vibrating = update_motor(true, x, y, changed);
				printk(vibrating ? "%u %u *\n" : "%u %u\n", x, y);
			} else {
				vibrating = update_motor(false, 0, 0, changed);
				printk(touched ? "~\n" : "-\n");
			}
		}
		motor_stop();
		printk("!pad error %d, retrying\n", err);
		wdt_feed(watchdog, 0);
		k_msleep(500);
	}
}
