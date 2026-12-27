/*
 * Steps one electrode of the pressure board and measures how much of the step reaches the other. The
 * grounded plate takes more of it as it comes closer.
 *
 * The ADC is used directly: while it has a pin selected, that pin cannot drive or read digitally,
 * and Zephyr's driver keeps its pins selected. The driver sets everything again for its own reads.
 */
#include "pressure.h"

#include <errno.h>
#include <hal/nrf_gpio.h>
#include <hal/nrf_saadc.h>
#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#define PAD       DT_NODELABEL(pad)
#define PIN_A     NRF_DT_GPIOS_TO_PSEL_BY_IDX(PAD, electrode_gpios, 0)
#define PIN_B     NRF_DT_GPIOS_TO_PSEL_BY_IDX(PAD, electrode_gpios, 1)
#define CYCLES    32
#define ADC_FULL  4096
#define SETTLE_US 5
#define BUSY_US   2000

/* P0.02..P0.05 are AIN0..3 and P0.28..P0.31 are AIN4..7 */
#define IS_ANALOG(p) (IN_RANGE(p, 2, 5) || IN_RANGE(p, 28, 31))
#define INPUT(p)     ((nrf_saadc_input_t)(NRF_SAADC_INPUT_AIN0 + ((p) < 28 ? (p) - 2 : (p) - 24)))
BUILD_ASSERT(IS_ANALOG(PIN_A) && IS_ANALOG(PIN_B), "The electrodes need analog pins");

static void adc_do(nrf_saadc_task_t task, nrf_saadc_event_t done)
{
	nrf_saadc_event_clear(NRF_SAADC, done);
	nrf_saadc_task_trigger(NRF_SAADC, task);
	while (!nrf_saadc_event_check(NRF_SAADC, done)) {
	}
	nrf_saadc_event_clear(NRF_SAADC, done);
}

static void adc_start(void)
{
	/* Measured against the supply, so supply changes cancel out */
	const nrf_saadc_channel_config_t config = {
		.gain = NRF_SAADC_GAIN1_4,
		.reference = NRF_SAADC_REFERENCE_VDD4,
		.acq_time = NRF_SAADC_ACQTIME_10US,
	};

	for (int i = 0; i < SAADC_CH_NUM; i++) {
		nrf_saadc_channel_input_set(NRF_SAADC, i, NRF_SAADC_INPUT_DISABLED,
					    NRF_SAADC_INPUT_DISABLED);
	}
	nrf_saadc_channel_init(NRF_SAADC, 0, &config);
	nrf_saadc_resolution_set(NRF_SAADC, NRF_SAADC_RESOLUTION_12BIT);
	nrf_saadc_oversample_set(NRF_SAADC, NRF_SAADC_OVERSAMPLE_DISABLED);
	nrf_saadc_continuous_mode_disable(NRF_SAADC);
	nrf_saadc_enable(NRF_SAADC);
}

static int adc_read_pin(uint32_t pin)
{
	static volatile nrf_saadc_value_t level;

	nrf_saadc_channel_input_set(NRF_SAADC, 0, INPUT(pin), NRF_SAADC_INPUT_DISABLED);
	nrf_saadc_buffer_init(NRF_SAADC, (nrf_saadc_value_t *)&level, 1);
	adc_do(NRF_SAADC_TASK_START, NRF_SAADC_EVENT_STARTED);
	adc_do(NRF_SAADC_TASK_SAMPLE, NRF_SAADC_EVENT_END);
	adc_do(NRF_SAADC_TASK_STOP, NRF_SAADC_EVENT_STOPPED);
	nrf_saadc_channel_input_set(NRF_SAADC, 0, NRF_SAADC_INPUT_DISABLED,
				    NRF_SAADC_INPUT_DISABLED);
	return level;
}

/* Both electrodes start at the same level, then only `drive` moves to the other level. */
static int step(uint32_t drive, uint32_t sense, bool up)
{
	nrf_gpio_pin_write(drive, !up);
	nrf_gpio_pin_write(sense, !up);
	nrf_gpio_cfg_output(drive);
	nrf_gpio_cfg_output(sense);
	k_busy_wait(SETTLE_US);
	nrf_gpio_cfg_default(sense);
	nrf_gpio_pin_write(drive, up);
	return adc_read_pin(sense);
}

int pressure_read(bool a_to_b, float *share)
{
	const uint32_t drive = a_to_b ? PIN_A : PIN_B;
	const uint32_t sense = a_to_b ? PIN_B : PIN_A;
	int sum = 0;
	uint32_t interrupts;

	/* Nothing else may start the ADC meanwhile. Interrupts still run. */
	k_sched_lock();
	for (int waited = 0; nrf_saadc_enable_check(NRF_SAADC); waited += 100) {
		k_sched_unlock();
		if (waited >= BUSY_US) {
			return -EBUSY;
		}
		k_usleep(100);
		k_sched_lock();
	}
	interrupts = nrf_saadc_int_enable_check(NRF_SAADC, ~0u);
	nrf_saadc_int_disable(NRF_SAADC, ~0u);
	adc_start();
	/* Up and down, so an offset or slow hum cancels out */
	for (int i = 0; i < CYCLES; i++) {
		sum += step(drive, sense, true);
		sum += ADC_FULL - step(drive, sense, false);
	}
	nrf_saadc_disable(NRF_SAADC);
	nrf_saadc_int_enable(NRF_SAADC, interrupts);
	k_sched_unlock();

	*share = sum * (100000.0f / (2 * CYCLES * ADC_FULL));
	return 0;
}

int pressure_init(void)
{
	bool ok;

	nrf_gpio_cfg_input(PIN_A, NRF_GPIO_PIN_PULLUP);
	nrf_gpio_cfg_input(PIN_B, NRF_GPIO_PIN_PULLUP);
	k_busy_wait(1000);
	ok = nrf_gpio_pin_read(PIN_A) && nrf_gpio_pin_read(PIN_B);
	if (ok) {
		nrf_gpio_pin_clear(PIN_B);
		nrf_gpio_cfg_output(PIN_B);
		k_busy_wait(1000);
		ok = nrf_gpio_pin_read(PIN_A);
	}
	return ok ? 0 : -EIO;
}
