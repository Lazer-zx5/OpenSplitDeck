/*
 * Gentle test of the trackpad's vibration motor through one transistor, while reading touch.
 * Send one character over USB: 'c' for a click, '1' to '5' for a half-second buzz.
 * 'r' reports why the board last restarted and how long it has been running.
 * Prints the same lines as pad-position, plus "~" for a touch not trusted yet because of the motor.
 */
#include "position.h"
#include "touchpad.h"

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#define CLICK_US 3000
#define BUZZ_MS  500
#define FREEZE_MS 1000 /* a frozen program is restarted, which also releases the motor pin */

static const uint16_t buzz_hz[] = { 80, 120, 160, 200, 250 };

static const struct gpio_dt_spec motor = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), motor_gpios);
static const struct device *const usb = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));

static const struct device *const watchdog = DEVICE_DT_GET(DT_ALIAS(watchdog0));

static uint32_t reset_cause;
static atomic_t half_waves;

/* Runs at the end of each half wave: switch over, or switch off after the last one. */
static void half_wave_done(struct k_timer *timer)
{
	if (atomic_dec(&half_waves) > 1) {
		gpio_pin_toggle_dt(&motor);
	} else {
		k_timer_stop(timer);
		gpio_pin_set_dt(&motor, 0);
	}
}

static K_TIMER_DEFINE(wave_timer, half_wave_done, NULL);

static void drive(uint32_t half_wave_us, int count)
{
	k_timer_stop(&wave_timer);
	atomic_set(&half_waves, count);
	gpio_pin_set_dt(&motor, 1);
	k_timer_start(&wave_timer, K_USEC(half_wave_us), K_USEC(half_wave_us));
}

static int start_watchdog(void)
{
	const struct wdt_timeout_cfg cfg = {
		.window.max = FREEZE_MS,
		.flags = WDT_FLAG_RESET_SOC,
	};
	int channel = wdt_install_timeout(watchdog, &cfg);

	return channel < 0 ? channel : wdt_setup(watchdog, 0);
}

static void handle_command(void)
{
	unsigned char c;

	if (uart_poll_in(usb, &c) != 0) {
		return;
	}
	if (c == 'r') {
		printk("reset 0x%x up %u ms\n", reset_cause, k_uptime_get_32());
	} else if (c == 'c') {
		drive(CLICK_US, 1);
	} else if (c >= '1' && c < '1' + ARRAY_SIZE(buzz_hz)) {
		uint32_t hz = buzz_hz[c - '1'];

		drive(USEC_PER_SEC / 2 / hz, 2 * hz * BUZZ_MS / MSEC_PER_SEC);
	}
}

int main(void)
{
	int wait = 0;
	int err = gpio_is_ready_dt(&motor) ? gpio_pin_configure_dt(&motor, GPIO_OUTPUT_INACTIVE)
					   : -ENODEV;

	hwinfo_get_reset_cause(&reset_cause);
	hwinfo_clear_reset_cause();
	if (err == 0) {
		err = start_watchdog();
	}

	uart_irq_rx_enable(usb); /* the USB port receives nothing until this, even when polled */

	while (err != 0) {
		printk("!motor setup error %d\n", err);
		k_msleep(1000);
	}

	while (true) {
		err = touchpad_init(PAD_RIGHT);
		while (err == 0) {
			bool touched;
			bool motor_on;
			uint16_t x;
			uint16_t y;

			wdt_feed(watchdog, 0);
			handle_command();
			motor_on = atomic_get(&half_waves) > 0;
			err = touchpad_read(PAD_RIGHT, &touched, &x, &y);
			if (err != 0) {
				break;
			}
			if (position_confirm(&wait, touched, motor_on)) {
				printk("%u %u\n", x, y);
			} else {
				printk(touched ? "~\n" : "-\n");
			}
		}
		printk("!pad error %d, retrying\n", err);
		wdt_feed(watchdog, 0);
		k_msleep(500);
	}
}
