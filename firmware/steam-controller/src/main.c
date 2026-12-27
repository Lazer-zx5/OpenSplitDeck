/*
 * One controller half with a Steam Deck trackpad, seen by the puck as a 2026 Steam Controller.
 *
 * Commands over USB, one per line, used by pair.py:
 *   "status"          prints one line about the link and the settings
 *   "pair <48 hex>"   8 bytes of key, 16 bytes with the serial number of the puck
 *   "unpair"
 *   "players 1|2"     halves together are one controller, or each half is one
 *   "turn 0..3"       how the pad is mounted, in quarter turns
 *   "u"               opens the UF2 drive without pressing RST
 */
#include "link.h"
#include "report.h"

#include <haptics.h>
#include <trackpad.h>

#include <hal/nrf_ficr.h>
#include <hal/nrf_power.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/sys/util.h>

#define SIDE       DT_ENUM_IDX(DT_NODELABEL(pad), side)
#define FREEZE_MS  1000 /* a frozen program is restarted, which also stops the motor */
#define UF2_REBOOT 0x57 /* tells the bootloader to open the drive */
#define SWITCH_MS  2000 /* both buttons this long: one or two players */

/* Set with trackpad-demo on this pad and motor */
#define FULL_PRESS 300
#define VOLUME_DB  6

static const struct device *const usb = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
static const struct device *const watchdog = DEVICE_DT_GET(DT_ALIAS(watchdog0));
static const struct gpio_dt_spec steam_button = GPIO_DT_SPEC_GET(DT_NODELABEL(steam_button), gpios);
static const struct gpio_dt_spec a_button = GPIO_DT_SPEC_GET(DT_NODELABEL(a_button), gpios);
static const struct gpio_dt_spec linked_led = GPIO_DT_SPEC_GET(DT_NODELABEL(led1), gpios);
static const struct gpio_dt_spec two_led = GPIO_DT_SPEC_GET(DT_NODELABEL(led2), gpios);

/* Kept in flash */
static struct {
	uint8_t record[RECORD_SIZE]; /* all zero while not paired */
	uint8_t two_players;
	uint8_t quarter_turns;
} saved = { .quarter_turns = 3 };

static char serial[14];

RING_BUF_DECLARE(input, 256);

static bool is_paired(void)
{
	static const uint8_t none[KEY_SIZE];

	return memcmp(saved.record, none, KEY_SIZE) != 0;
}

static bool save(void)
{
	const int err = settings_save_one("controller/saved", &saved, sizeof(saved));

	if (err != 0) {
		printk("!not saved, error %d\n", err);
	}
	return err == 0;
}

static void print_status(void)
{
	const struct link_counts counts = link_counts();

	printk("serial %s puck %.15s link %s channel %u heard %u answered %u damaged %u players %u "
	       "turn %u haptics %s\n",
	       serial, is_paired() ? (const char *)&saved.record[KEY_SIZE] : "none",
	       link_is_off() ? "off" : link_is_up() ? "up" : "searching",
	       counts.channel, counts.heard, counts.answered, counts.damaged,
	       saved.two_players ? 2 : 1, saved.quarter_turns,
	       report_local_haptics(k_uptime_get_32()) ? "own" : "steam");
}

static bool pair(const char *hex)
{
	uint8_t record[RECORD_SIZE];

	if (strlen(hex) != 2 * RECORD_SIZE ||
	    hex2bin(hex, strlen(hex), record, sizeof(record)) != sizeof(record)) {
		return false;
	}
	memcpy(saved.record, record, sizeof(record));
	link_set_key(is_paired() ? saved.record : NULL);
	return save();
}

static bool obey(const char *line)
{
	unsigned int value;

	if (strcmp(line, "u") == 0) {
		nrf_power_gpregret_set(NRF_POWER, 0, UF2_REBOOT);
		sys_reboot(SYS_REBOOT_COLD);
	}
	if (strcmp(line, "status") == 0) {
		return true;
	}
	if (strcmp(line, "unpair") == 0) {
		memset(saved.record, 0, sizeof(saved.record));
		link_set_key(NULL);
		return save();
	}
	if (strncmp(line, "pair ", 5) == 0) {
		return pair(&line[5]);
	}
	if (sscanf(line, "players %u", &value) == 1 && IN_RANGE(value, 1, 2)) {
		saved.two_players = value == 2;
		return save();
	}
	if (sscanf(line, "turn %u", &value) == 1 && value <= 3) {
		saved.quarter_turns = value;
		return save();
	}
	return false;
}

static void received(const struct device *dev, void *context)
{
	uint8_t bytes[64];

	ARG_UNUSED(context);
	while (uart_irq_update(dev) && uart_irq_rx_ready(dev)) {
		const int len = uart_fifo_read(dev, bytes, sizeof(bytes));

		if (len <= 0) {
			break;
		}
		ring_buf_put(&input, bytes, len);
	}
}

static void read_commands(void)
{
	static char line[80];
	static size_t len;
	uint8_t c;

	while (ring_buf_get(&input, &c, 1) == 1) {
		if (c != '\n') {
			line[len] = c;
			len = MIN(len + 1, sizeof(line) - 1);
			continue;
		}
		line[len] = '\0';
		len = 0;
		if (obey(line)) {
			print_status();
		} else {
			printk("!bad command\n");
		}
	}
}

/* Both buttons held change the number of players. Nothing is pressed until both are up again. */
static uint16_t read_buttons(void)
{
	static int64_t both_since;
	static bool changed;
	const bool steam = gpio_pin_get_dt(&steam_button) > 0;
	const bool a = gpio_pin_get_dt(&a_button) > 0;
	const int64_t now = k_uptime_get();

	if (!steam || !a) {
		both_since = now;
	} else if (!changed && now - both_since > SWITCH_MS) {
		changed = true;
		saved.two_players = !saved.two_players;
		(void)save();
		print_status();
	}
	if (!steam && !a) {
		changed = false;
	}
	return changed ? 0 : (steam ? BIT(HALF_STEAM) : 0) | (a ? BIT(HALF_DOWN) : 0);
}

static void send_state(const struct trackpad_state *pad)
{
	static uint8_t sequence;
	static bool was_active;
	const uint32_t time_us = k_ticks_to_us_floor64(k_uptime_ticks());
	struct half halves[PAD_SIDES] = {
		[SIDE] = {
			.buttons = read_buttons(),
			.pad_x = pad->x,
			.pad_y = pad->y,
			.pad_pressure = pad->pressure,
			.pad_touched = pad->touched,
			.pad_clicked = pad->clicked,
		},
	};
	const bool active = pad->touched || halves[SIDE].buttons != 0;
	uint8_t report[REPORT_SIZE];

	if (link_is_off() && active && !was_active) {
		link_wake();
	}
	was_active = active;
	if (saved.two_players) {
		report_two_players(&halves[SIDE], ++sequence, time_us, report);
	} else {
		report_one_player(halves, ++sequence, time_us, report);
	}
	link_update(report);
	gpio_pin_set_dt(&linked_led, link_is_up());
	gpio_pin_set_dt(&two_led, saved.two_players);
}

static int use_settings(void)
{
	struct trackpad_settings settings = TRACKPAD_DEFAULTS;

	settings.full_press = FULL_PRESS;
	settings.quarter_turns = saved.quarter_turns;
	settings.local_haptics = report_local_haptics(k_uptime_get_32());
	return trackpad_configure(SIDE, &settings);
}

static void check(int err, const char *what)
{
	if (err < 0) {
		printk("!%s, error %d\n", what, err);
	}
}

int main(void)
{
	const struct wdt_timeout_cfg cfg = {
		.window.max = FREEZE_MS,
		.flags = WDT_FLAG_RESET_SOC,
	};
	static const struct trackpad_state untouched;

	uart_irq_callback_user_data_set(usb, received, NULL);
	uart_irq_rx_enable(usb);
	check(gpio_pin_configure_dt(&steam_button, GPIO_INPUT), "Steam button");
	check(gpio_pin_configure_dt(&a_button, GPIO_INPUT), "A button");
	check(gpio_pin_configure_dt(&linked_led, GPIO_OUTPUT_INACTIVE), "green LED");
	check(gpio_pin_configure_dt(&two_led, GPIO_OUTPUT_INACTIVE), "blue LED");

	/* In the form of the real ones, from the chip's own number */
	snprintf(serial, sizeof(serial), "FXA99602%05X",
		 (unsigned int)(nrf_ficr_deviceid_get(NRF_FICR, 0) & 0xFFFFF));
	check(settings_subsys_init(), "settings");
	check(settings_load_one("controller/saved", &saved, sizeof(saved)), "settings not read");
	check(link_init(serial), "radio");
	link_set_key(is_paired() ? saved.record : NULL);

	if (wdt_install_timeout(watchdog, &cfg) < 0 || wdt_setup(watchdog, 0) != 0) {
		printk("!no watchdog\n");
	}
	while (true) {
		struct trackpad_state pad;
		int err = trackpad_init(SIDE);

		haptics_set_volume(VOLUME_DB);
		while (err == 0) {
			wdt_feed(watchdog, 0);
			read_commands();
			err = use_settings();
			if (err == 0) {
				err = trackpad_read(SIDE, &pad);
			}
			if (err == 0) {
				send_state(&pad);
			}
		}
		check(err, err == -EIO ? "electrode A (D4) or B (D5) touches ground or the other"
				       : "the pad does not answer");
		send_state(&untouched); /* buttons and link go on without the pad */
		wdt_feed(watchdog, 0);
		read_commands();
		k_msleep(200);
	}
}
