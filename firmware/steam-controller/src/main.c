/*
 * One controller half with a Steam Deck trackpad. Both together, or each alone, are seen by the puck
 * as a 2026 Steam Controller, see halves.h.
 *
 * Commands over USB, one per line, used by pair.py:
 *   "status"          prints one line about the link and the settings
 *   "pair <48 hex>"   8 bytes of key, 16 bytes with the serial number of the puck
 *   "right <16 hex>"  left half only: the key of the right one
 *   "unpair"
 *   "players 1|2"     halves together are one controller, or each half is one
 *   "turn 0..3"       how the pad is mounted, in quarter turns
 *   "battery <mV>"    what a meter shows on the battery now, corrects this board's reading
 *   "u"               opens the UF2 drive without pressing RST
 */
#include "link.h"

#include <haptics.h>
#include <trackpad.h>

#include <hal/nrf_ficr.h>
#include <hal/nrf_power.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/adc.h>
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
#define OFF_MS     5000 /* the Steam button alone this long: sleep, like the controller */
#define SLEEP_AFTER_S (15 * 60) /* unused, like the controller */
#define TELL_MS    100  /* the other half hears in this time that it has to sleep too */
#define LISTEN_MS  1000 /* between two times a sleeping half listens */
#define CALL_MS    1200 /* longer than a sleeping half waits before it listens again */
#define CALL_AGAIN_MS 3000 /* a half that was called needs less to be back */
#define EMPTY_MV   3300 /* the battery is protected from here on */
#define BATTERY_READ_MS 2000
#define BATTERY_EXACT 10000 /* the scale of a board that measures without error */
#define JOINED_READINGS 4 /* in a row, about 50 ms: the contacts bounce */

/* Set with trackpad-demo on this pad and motor */
#define FULL_PRESS 380
#define VOLUME_DB  2

static const struct device *const usb = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
static const struct device *const watchdog = DEVICE_DT_GET(DT_ALIAS(watchdog0));
static const struct gpio_dt_spec steam_button = GPIO_DT_SPEC_GET(DT_NODELABEL(steam_button), gpios);
static const struct gpio_dt_spec a_button = GPIO_DT_SPEC_GET(DT_NODELABEL(a_button), gpios);
static const struct gpio_dt_spec joined = GPIO_DT_SPEC_GET(DT_NODELABEL(joined), gpios);
static const struct gpio_dt_spec charging = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), charging_gpios);
static const struct adc_dt_spec battery = ADC_DT_SPEC_GET(DT_NODELABEL(battery));
static const struct gpio_dt_spec joined_led = GPIO_DT_SPEC_GET(DT_NODELABEL(led0), gpios);
static const struct gpio_dt_spec linked_led = GPIO_DT_SPEC_GET(DT_NODELABEL(led1), gpios);
static const struct gpio_dt_spec two_led = GPIO_DT_SPEC_GET(DT_NODELABEL(led2), gpios);

/* Kept in flash. New members go to the end, so an older record still fits. */
static struct {
	uint8_t record[RECORD_SIZE]; /* all zero while not paired */
	uint8_t two_players;
	uint8_t quarter_turns;
	uint32_t changes;            /* of two_players, see halves.h */
	uint8_t right_key[KEY_SIZE]; /* zero on the right half, and until the left one has it */
	uint16_t battery_scale;      /* of BATTERY_EXACT, 0 = never corrected */
} saved = { .quarter_turns = SIDE == PAD_LEFT ? 1 : 3 }; /* as in the bench holders */

static char serial[14];
static uint32_t readings; /* of the pad */
static bool spent;        /* the buttons count as up until both are up */
static int64_t off_at;    /* when to turn off, 0 = not asked to */
static int64_t used_ms;   /* when this half was used last */
static int64_t called_ms; /* when the other half was called last */

static K_SEM_DEFINE(steam_pressed, 0, 1);
static int measured_mv;   /* of the battery, not corrected, 0 = not measured */

RING_BUF_DECLARE(input, 256);

/* NULL while it is all zero */
static const uint8_t *key_or_null(const uint8_t *key)
{
	static const uint8_t none[KEY_SIZE];

	return memcmp(key, none, KEY_SIZE) != 0 ? key : NULL;
}

static void use_keys(void)
{
	link_set_keys(key_or_null(saved.record), key_or_null(saved.right_key));
}

static bool save(void)
{
	const int err = settings_save_one("controller/saved", &saved, sizeof(saved));

	if (err != 0) {
		printk("!not saved, error %d\n", err);
	}
	return err == 0;
}

static enum half_power power(void)
{
	if (gpio_pin_get_dt(&charging) > 0) {
		return POWER_CHARGING;
	}
	return nrf_power_usbregstatus_vbusdet_get(NRF_POWER) ? POWER_FULL : POWER_BATTERY;
}

static int battery_mv(void)
{
	return measured_mv * (saved.battery_scale ? saved.battery_scale : BATTERY_EXACT) / BATTERY_EXACT;
}

/* From the thread that reads the pad: they share the ADC. */
static void read_battery(void)
{
	static int64_t next;
	int16_t raw;
	struct adc_sequence sequence = { .buffer = &raw, .buffer_size = sizeof(raw) };
	int32_t mv;

	if (k_uptime_get() < next) {
		return;
	}
	next = k_uptime_get() + BATTERY_READ_MS;
	if (adc_sequence_init_dt(&battery, &sequence) != 0 || adc_read_dt(&battery, &sequence) != 0) {
		measured_mv = 0;
		return;
	}
	mv = raw;
	(void)adc_raw_to_millivolts_dt(&battery, &mv);
	mv = MAX(mv, 0) * (DT_PROP(DT_NODELABEL(battery), full_ohms) / 1000) /
	     (DT_PROP(DT_NODELABEL(battery), output_ohms) / 1000);
	/* The motor pulls the voltage down for a moment */
	measured_mv = measured_mv == 0 ? mv : measured_mv + (mv - measured_mv) / 4;
}

static void print_status(void)
{
	static const char *const powers[] = {
		[POWER_BATTERY] = "battery", [POWER_CHARGING] = "charging", [POWER_FULL] = "usb",
	};
	const struct link_counts counts = link_counts();

	printk("serial %s puck %.15s link %s channel %u heard %u answered %u damaged %u players %u "
	       "turn %u haptics %s side %s other %s exchanged %u readings %u "
	       "battery %d.%02dV level %u%% power %s\n",
	       serial, key_or_null(saved.record) ? (const char *)&saved.record[KEY_SIZE] : "none",
	       link_is_off() ? "off" : link_is_up() ? "up" : "searching",
	       counts.channel, counts.heard, counts.answered, counts.damaged,
	       link_players().two ? 2 : 1, saved.quarter_turns,
	       report_local_haptics(k_uptime_get_32()) ? "own" : "steam",
	       SIDE == PAD_LEFT ? "left" : "right", link_has_other_half() ? "here" : "none",
	       counts.other_half, readings, battery_mv() / 1000, battery_mv() % 1000 / 10,
	       report_battery_level(battery_mv()), powers[power()]);
}

static bool pair(const char *hex)
{
	uint8_t record[RECORD_SIZE];

	if (strlen(hex) != 2 * RECORD_SIZE ||
	    hex2bin(hex, strlen(hex), record, sizeof(record)) != sizeof(record)) {
		return false;
	}
	memcpy(saved.record, record, sizeof(record));
	use_keys();
	return save();
}

static bool set_right_key(const char *hex)
{
	uint8_t key[KEY_SIZE];

	if (SIDE != PAD_LEFT || strlen(hex) != 2 * KEY_SIZE ||
	    hex2bin(hex, strlen(hex), key, sizeof(key)) != sizeof(key)) {
		return false;
	}
	memcpy(saved.right_key, key, sizeof(key));
	use_keys();
	return save();
}

/* The ADC and the resistors are off by a few percent, more means a wrong number or no battery. */
static bool correct_battery(unsigned int meter_mv)
{
	unsigned int scale;

	if (measured_mv == 0 || !IN_RANGE(meter_mv, 3000, 4300)) {
		return false;
	}
	scale = meter_mv * BATTERY_EXACT / measured_mv;
	if (!IN_RANGE(scale, BATTERY_EXACT * 94 / 100, BATTERY_EXACT * 106 / 100)) {
		return false;
	}
	saved.battery_scale = scale;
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
		memset(saved.right_key, 0, sizeof(saved.right_key));
		use_keys();
		return save();
	}
	if (strncmp(line, "pair ", 5) == 0) {
		return pair(&line[5]);
	}
	if (strncmp(line, "right ", 6) == 0) {
		return set_right_key(&line[6]);
	}
	if (sscanf(line, "players %u", &value) == 1 && IN_RANGE(value, 1, 2)) {
		link_change_players(value == 2);
		return true;
	}
	if (sscanf(line, "battery %u", &value) == 1) {
		return correct_battery(value);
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

/* Both buttons held change the number of players, the Steam button alone turns off. */
static uint16_t read_buttons(void)
{
	static int64_t both_since;
	static int64_t steam_since;
	const bool steam = gpio_pin_get_dt(&steam_button) > 0;
	const bool a = gpio_pin_get_dt(&a_button) > 0;
	const int64_t now = k_uptime_get();

	if (!steam || !a) {
		both_since = now;
	} else if (!spent && now - both_since > SWITCH_MS) {
		spent = true;
		link_change_players(!link_players().two);
		print_status();
	}
	if (!steam || a || spent) {
		steam_since = now;
	} else if (now - steam_since > OFF_MS) {
		spent = true;
		off_at = now + TELL_MS;
	}
	if (!steam && !a) {
		spent = false;
	}
	return spent ? 0 : (steam ? BIT(HALF_STEAM) : 0) | (a ? BIT(HALF_DOWN) : 0);
}

/* Joined halves are always one controller, and stay one when they are taken apart. */
static bool check_joined(void)
{
	static int seen;

	seen = gpio_pin_get_dt(&joined) > 0 ? MIN(seen + 1, JOINED_READINGS) : 0;
	if (seen == JOINED_READINGS) {
		link_change_players(false);
	}
	return seen == JOINED_READINGS;
}

/* The number of players may also have been changed on the other half. */
static void keep_players(void)
{
	const struct players players = link_players();

	if (players.changes != saved.changes || players.two != (saved.two_players != 0)) {
		saved.changes = players.changes;
		saved.two_players = players.two;
		(void)save();
		used_ms = k_uptime_get(); /* also for a half that was not touched for long */
	}
}

static void steam_down(const struct device *port, struct gpio_callback *callback, uint32_t pins)
{
	ARG_UNUSED(port);
	ARG_UNUSED(callback);
	ARG_UNUSED(pins);
	(void)gpio_pin_interrupt_configure_dt(&steam_button, GPIO_INT_DISABLE);
	k_sem_give(&steam_pressed);
}

/* Wakes the other half. Only after link_sleep(). */
static void call_other_half(void)
{
	const int64_t end = k_uptime_get() + CALL_MS;

	do {
		wdt_feed(watchdog, 0);
	} while (!link_call() && k_uptime_get() < end);
	called_ms = k_uptime_get();
}

/*
 * Joined, or one player again, while the other half sleeps: it is called then too. Our own pad and
 * link stop for up to CALL_MS.
 */
static void call_when_missing(bool is_joined)
{
	static bool was_joined;
	static bool was_two;
	const bool two = link_players().two;
	const bool due = !two && (was_two || (is_joined && !was_joined));

	was_joined = is_joined;
	was_two = two;
	if (due && !link_has_other_half() && !link_is_off() &&
	    k_uptime_get() - called_ms > CALL_AGAIN_MS) {
		link_sleep();
		call_other_half();
		link_wake();
	}
}

/* Until the Steam button of this half, USB power or a call from the other half wakes it. */
static void sleep_until_woken(void)
{
	bool pressed = false;

	link_sleep();
	(void)trackpad_sleep(SIDE); /* the next reading wakes it */
	gpio_pin_set_dt(&joined_led, 0);
	gpio_pin_set_dt(&linked_led, 0);
	gpio_pin_set_dt(&two_led, 0);
	/* Its pull-up would cost 0.25 mA while the halves are joined */
	(void)gpio_pin_configure(joined.port, joined.pin, GPIO_DISCONNECTED);
	while (gpio_pin_get_dt(&steam_button) > 0) {
		wdt_feed(watchdog, 0);
		k_msleep(20);
	}
	k_msleep(20); /* the contact bounces */
	k_sem_reset(&steam_pressed);
	(void)gpio_pin_interrupt_configure_dt(&steam_button, GPIO_INT_LEVEL_ACTIVE);
	for (bool listen = false; !pressed && power() == POWER_BATTERY; listen = !listen) {
		wdt_feed(watchdog, 0);
		if (listen && link_called()) { /* the one that calls knows whether both belong together */
			break;
		}
		pressed = k_sem_take(&steam_pressed, K_MSEC(LISTEN_MS / 2)) == 0;
	}
	(void)gpio_pin_interrupt_configure_dt(&steam_button, GPIO_INT_DISABLE);
	(void)gpio_pin_configure_dt(&joined, GPIO_INPUT);
	k_msleep(1); /* for its pull-up */
	if (pressed && (!link_players().two || gpio_pin_get_dt(&joined) > 0)) {
		call_other_half();
	}
	wdt_feed(watchdog, 0);
	spent = true; /* the press that woke it is not for Steam */
	measured_mv = 0;
	used_ms = k_uptime_get();
	link_wake();
}

static void check_sleep(bool used)
{
	static int64_t listen_at;
	const bool on_battery = power() == POWER_BATTERY;
	const int64_t now = k_uptime_get();
	const bool empty = on_battery && IN_RANGE(battery_mv(), 2500, EMPTY_MV);
	uint16_t unused_s;

	if (used || !on_battery) {
		used_ms = now;
	}
	unused_s = link_unused(off_at != 0 ? HALVES_SLEEP
					   : MIN((now - used_ms) / 1000, HALVES_SLEEP - 1));
	if (off_at != 0 ? now >= off_at : empty || unused_s >= SLEEP_AFTER_S) {
		off_at = 0;
		link_turn_off();
	}
	if (link_is_off() && on_battery) {
		off_at = 0;
		sleep_until_woken();
	} else if (link_is_off() && now >= listen_at) { /* on USB the rest stays awake */
		listen_at = now + LISTEN_MS;
		link_sleep();
		if (link_called()) {
			link_wake();
		}
	}
}

static void send_state(const struct trackpad_state *pad)
{
	static bool was_active;

	read_battery();
	const struct half half = {
		.buttons = read_buttons() | (pad->touched ? BIT(HALF_PAD_TOUCH) : 0) |
			   (pad->clicked ? BIT(HALF_PAD_CLICK) : 0),
		.pad_x = pad->x,
		.pad_y = pad->y,
		.pad_pressure = pad->pressure,
		.battery = report_battery_level(battery_mv()),
		.power = power(),
	};
	const bool is_joined = check_joined(); /* after the buttons, it overrules them */

	if (link_is_off() && half.buttons != 0 && !was_active) { /* only on USB, see check_sleep() */
		link_sleep();
		if (!link_players().two || is_joined) {
			call_other_half();
		}
		link_wake();
	}
	was_active = half.buttons != 0;
	link_update(&half);
	keep_players();
	gpio_pin_set_dt(&joined_led, is_joined);
	gpio_pin_set_dt(&linked_led, link_is_up() && !is_joined);
	gpio_pin_set_dt(&two_led, link_players().two);
	call_when_missing(is_joined);
	check_sleep(was_active);
}

static int use_settings(void)
{
	struct trackpad_settings settings = TRACKPAD_DEFAULTS;

	settings.click_pressure = CLICK_PRESSURE;
	settings.full_press = FULL_PRESS;
	settings.quarter_turns = saved.quarter_turns;
	if (!report_local_haptics(k_uptime_get_32())) {
		settings.tick_travel = 0; /* Steam sends the ticks, the click is always our own */
	}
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
	static struct gpio_callback steam_callback;

	uart_irq_callback_user_data_set(usb, received, NULL);
	uart_irq_rx_enable(usb);
	check(gpio_pin_configure_dt(&steam_button, GPIO_INPUT), "Steam button");
	gpio_init_callback(&steam_callback, steam_down, BIT(steam_button.pin));
	check(gpio_add_callback_dt(&steam_button, &steam_callback), "Steam button");
	check(gpio_pin_configure_dt(&a_button, GPIO_INPUT), "A button");
	check(gpio_pin_configure_dt(&joined, GPIO_INPUT), "joined contact");
	check(gpio_pin_configure_dt(&charging, GPIO_INPUT), "charging");
	check(adc_channel_setup_dt(&battery), "battery");
	check(gpio_pin_configure_dt(&joined_led, GPIO_OUTPUT_INACTIVE), "red LED");
	check(gpio_pin_configure_dt(&linked_led, GPIO_OUTPUT_INACTIVE), "green LED");
	check(gpio_pin_configure_dt(&two_led, GPIO_OUTPUT_INACTIVE), "blue LED");

	/* In the form of the real ones, from the chip's own number */
	snprintf(serial, sizeof(serial), "FXA99602%05X",
		 (unsigned int)(nrf_ficr_deviceid_get(NRF_FICR, 0) & 0xFFFFF));
	check(settings_subsys_init(), "settings");
	check(settings_load_one("controller/saved", &saved, sizeof(saved)), "settings not read");
	check(link_init(SIDE, serial,
			(struct players){ .changes = saved.changes, .two = saved.two_players != 0 }),
	      "radio");
	use_keys();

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
				readings++;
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
