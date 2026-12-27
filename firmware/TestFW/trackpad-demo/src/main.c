/*
 * Shows everything firmware/trackpad does, together with demo.py.
 *
 * To the PC, per reading: "x y pressure touched clicked mouse_x mouse_y haptics raw1 raw2", or "!problem".
 * From the PC:
 *   "s <click %> <tick travel> <own haptics 0/1> <full press> <volume dB> <turns>", answered with "set ..."
 *   "r <report ID> <bytes...>" in hex: a haptic report as Steam sends it
 *   "u" opens the UF2 drive without pressing RST
 */
#include <haptics.h>
#include <trackpad.h>

#include <hal/nrf_power.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/util.h>

#define FREEZE_MS  1000 /* a frozen program is restarted, which also stops the motor */
#define UF2_REBOOT 0x57 /* tells the bootloader to open the drive */

static const struct device *const usb = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
static const struct device *const watchdog = DEVICE_DT_GET(DT_ALIAS(watchdog0));

static bool set(const char *line)
{
	struct trackpad_settings settings = TRACKPAD_DEFAULTS;
	unsigned int travel;
	unsigned int local;
	unsigned int full;
	unsigned int turns;
	int click;
	int volume;

	if (sscanf(line, "%d %u %u %u %d %u", &click, &travel, &local, &full, &volume,
		   &turns) != 6 ||
	    !IN_RANGE(click, -1, 100) || travel > UINT16_MAX || full > UINT16_MAX || turns > 3 ||
	    !IN_RANGE(volume, -24, 6)) {
		return false;
	}
	settings.click_pressure = click;
	settings.tick_travel = travel;
	settings.local_haptics = local;
	settings.full_press = full;
	settings.quarter_turns = turns;
	if (trackpad_configure(&settings) != 0) {
		return false;
	}
	haptics_set_volume(volume);
	printk("set %d %u %u %u %d %u\n", click, travel, local, full, volume, turns);
	return true;
}

static bool report(const char *line)
{
	uint8_t bytes[12];
	size_t count = 0;
	char *end;

	while (count < sizeof(bytes)) {
		const unsigned long value = strtoul(line, &end, 16);

		if (end == line || value > UINT8_MAX) {
			break;
		}
		bytes[count++] = value;
		line = end;
	}
	return count > 0 && haptics_report(true, bytes[0], &bytes[1], count - 1) == 0;
}

static void obey(const char *line)
{
	if (line[0] == 'u') {
		nrf_power_gpregret_set(NRF_POWER, 0, UF2_REBOOT);
		sys_reboot(SYS_REBOOT_COLD);
	}
	if (!(line[0] == 's' && set(&line[1])) && !(line[0] == 'r' && report(&line[1]))) {
		printk("!bad command\n");
	}
}

static void read_commands(void)
{
	static char line[48];
	static size_t len;
	unsigned char c;

	while (uart_poll_in(usb, &c) == 0) {
		if (c != '\n') {
			line[len] = c;
			len = MIN(len + 1, sizeof(line) - 1);
			continue;
		}
		line[len] = '\0';
		len = 0;
		obey(line);
	}
}

int main(void)
{
	const struct wdt_timeout_cfg cfg = {
		.window.max = FREEZE_MS,
		.flags = WDT_FLAG_RESET_SOC,
	};

	uart_irq_rx_enable(usb); /* the USB port receives nothing until this, even when polled */
	if (wdt_install_timeout(watchdog, &cfg) < 0 || wdt_setup(watchdog, 0) != 0) {
		printk("!no watchdog\n");
	}

	while (true) {
		struct trackpad_state pad;
		int err = trackpad_init();

		while (err == 0) {
			wdt_feed(watchdog, 0);
			read_commands();
			err = trackpad_read(&pad);
			if (err == 0) {
				printk("%d %d %u %d %d %d %d %d %d %d\n", pad.x, pad.y, pad.pressure,
				       pad.touched, pad.clicked, pad.mouse_x, pad.mouse_y,
				       haptics_active(), pad.raw_press[0],
				       pad.raw_press[1]);
			}
		}
		printk("!%s, error %d\n",
		       err == -EIO ? "electrode A (D4) or B (D5) touches ground or the other"
				   : "the pad does not answer", err);
		wdt_feed(watchdog, 0);
		read_commands();
		k_msleep(500);
	}
}
