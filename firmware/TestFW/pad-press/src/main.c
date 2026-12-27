/*
 * Pressure test: steps one electrode of the pressure board and measures how much of the step
 * reaches the other one. The grounded plate changes that share as it comes closer.
 *
 * Prints "<A to B> <B to A>" per reading, where FULL would be the whole step, or "!problem".
 * Send 'u' to open the UF2 drive without pressing RST.
 *
 * The ADC is used directly: while it has a pin selected, that pin cannot drive or read digitally,
 * and Zephyr's driver keeps its pins selected.
 */
#include <hal/nrf_gpio.h>
#include <hal/nrf_power.h>
#include <hal/nrf_saadc.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/reboot.h>

#define CYCLES     64
#define ADC_FULL   4096
#define FULL       (2 * CYCLES * ADC_FULL) /* 524288, also in press.py */
#define SETTLE_US  5
#define UF2_REBOOT 0x57 /* tells the bootloader to open the drive */

/* A on D4, B on D5 */
static const uint32_t pin[] = { NRF_GPIO_PIN_MAP(0, 4), NRF_GPIO_PIN_MAP(0, 5) };
static const nrf_saadc_input_t input[] = { NRF_SAADC_INPUT_AIN2, NRF_SAADC_INPUT_AIN3 };
static const struct device *const usb = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));

static void adc_start(void)
{
	/* Measured against the supply, so supply changes cancel out */
	const nrf_saadc_channel_config_t config = {
		.gain = NRF_SAADC_GAIN1_4,
		.reference = NRF_SAADC_REFERENCE_VDD4,
		.acq_time = NRF_SAADC_ACQTIME_10US,
	};

	nrf_saadc_channel_init(NRF_SAADC, 0, &config);
	nrf_saadc_resolution_set(NRF_SAADC, NRF_SAADC_RESOLUTION_12BIT);
	nrf_saadc_enable(NRF_SAADC);
}

static void adc_do(nrf_saadc_task_t task, nrf_saadc_event_t done)
{
	nrf_saadc_event_clear(NRF_SAADC, done);
	nrf_saadc_task_trigger(NRF_SAADC, task);
	while (!nrf_saadc_event_check(NRF_SAADC, done)) {
	}
}

static int adc_read_pin(nrf_saadc_input_t from)
{
	static volatile nrf_saadc_value_t level;

	nrf_saadc_channel_input_set(NRF_SAADC, 0, from, NRF_SAADC_INPUT_DISABLED);
	nrf_saadc_buffer_init(NRF_SAADC, (nrf_saadc_value_t *)&level, 1);
	adc_do(NRF_SAADC_TASK_START, NRF_SAADC_EVENT_STARTED);
	adc_do(NRF_SAADC_TASK_SAMPLE, NRF_SAADC_EVENT_END);
	adc_do(NRF_SAADC_TASK_STOP, NRF_SAADC_EVENT_STOPPED);
	nrf_saadc_channel_input_set(NRF_SAADC, 0, NRF_SAADC_INPUT_DISABLED,
				    NRF_SAADC_INPUT_DISABLED);
	return level;
}

/* Both electrodes start at the same level, then only `drive` moves to the other level. */
static int step(int drive, int sense, bool up)
{
	nrf_gpio_pin_write(pin[drive], !up);
	nrf_gpio_pin_write(pin[sense], !up);
	nrf_gpio_cfg_output(pin[drive]);
	nrf_gpio_cfg_output(pin[sense]);
	k_busy_wait(SETTLE_US);
	nrf_gpio_cfg_default(pin[sense]);
	nrf_gpio_pin_write(pin[drive], up);
	return adc_read_pin(input[sense]);
}

/* Steps up and down, so an offset or slow hum cancels out. */
static int measure(int drive, int sense)
{
	int share = 0;

	for (int i = 0; i < CYCLES; i++) {
		share += step(drive, sense, true);
		share += ADC_FULL - step(drive, sense, false);
	}
	return share;
}

/* Returns what is wrong with the wires, or NULL. */
static const char *wiring_problem(void)
{
	bool a;
	bool b;

	nrf_gpio_cfg_input(pin[0], NRF_GPIO_PIN_PULLUP);
	nrf_gpio_cfg_input(pin[1], NRF_GPIO_PIN_PULLUP);
	k_busy_wait(1000);
	a = nrf_gpio_pin_read(pin[0]);
	b = nrf_gpio_pin_read(pin[1]);
	if (!a || !b) {
		return a ? "B (D5) touches ground"
			 : b ? "A (D4) touches ground" : "A and B touch ground";
	}
	nrf_gpio_pin_clear(pin[0]);
	nrf_gpio_cfg_output(pin[0]);
	k_busy_wait(1000);
	return nrf_gpio_pin_read(pin[1]) ? NULL : "A (D4) and B (D5) touch each other";
}

int main(void)
{
	uart_irq_rx_enable(usb); /* the USB port receives nothing until this, even when polled */
	adc_start();

	while (true) {
		const char *problem = wiring_problem();
		unsigned char c;

		if (uart_poll_in(usb, &c) == 0 && c == 'u') {
			nrf_power_gpregret_set(NRF_POWER, 0, UF2_REBOOT);
			sys_reboot(SYS_REBOOT_COLD);
		}
		if (problem) {
			printk("!%s\n", problem);
			k_msleep(500);
			continue;
		}
		printk("%d %d\n", measure(0, 1), measure(1, 0));
		k_msleep(1);
	}
}
