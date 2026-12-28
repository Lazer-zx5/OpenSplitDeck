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
#include <math.h>
#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#define CYCLES    32
#define ADC_FULL  4096
#define SETTLE_US 5
#define BUSY_US   2000

/*
 * A wireless charger nearby sends a steady high tone every 1.15 s for 0.1 s. Smooth weights over the
 * cycles remove it, unless a whole or half number of its waves fits a cycle. The scatter then
 * changes very slowly or flips every cycle, and another cycle time helps. Measured on the board,
 * the error stays below 30, a click is about 200.
 */
#define NOISE_LIMIT 8      /* standard deviation in ADC counts, clean readings have 2 to 5 */
#define NOISE_STRONG 130   /* above this the level itself moves, by up to 50 clicks */
#define NOISE_SLOW  0.5f   /* likeness of neighbouring cycles: 1 is the slowest */
#define NOISE_FLIP  -0.95f /* and -1 flips every time */

/* CPU clocks per cycle. A tone that upsets one does not upset the other. The last good one stays. */
static const uint16_t periods[2] = { 3744, 3808 };
static uint8_t period_used[PAD_SIDES][2];

/* P0.02..P0.05 are AIN0..3 and P0.28..P0.31 are AIN4..7 */
#define IS_ANALOG(p) (IN_RANGE(p, 2, 5) || IN_RANGE(p, 28, 31))
#define INPUT(p)     ((nrf_saadc_input_t)(NRF_SAADC_INPUT_AIN0 + ((p) < 28 ? (p) - 2 : (p) - 24)))

#define PIN(node, i) NRF_DT_GPIOS_TO_PSEL_BY_IDX(node, electrode_gpios, i)
#define PINS(node)   [DT_ENUM_IDX(node, side)] = { PIN(node, 0), PIN(node, 1) },
#define CHECK(node)                                                                                \
	BUILD_ASSERT(IS_ANALOG(PIN(node, 0)) && IS_ANALOG(PIN(node, 1)),                           \
		     "The electrodes need analog pins");

DT_FOREACH_STATUS_OKAY(cirque_1ca037, CHECK)

static const uint32_t pins[PAD_SIDES][2] = { DT_FOREACH_STATUS_OKAY(cirque_1ca037, PINS) };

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

/* Steps up and down, so an offset or slow hum cancels out. The result is up minus down. */
static int measure(uint32_t drive, uint32_t sense, uint32_t period, int change[CYCLES])
{
	uint32_t interrupts;
	uint32_t start;

	/* Nothing else may start the ADC meanwhile. */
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
	start = DWT->CYCCNT;
	for (int i = 0; i < CYCLES; i++) {
		unsigned int key;

		/* Interrupts wait for the gap between cycles, so they do not shift the timing */
		while (DWT->CYCCNT - start < i * period) {
		}
		key = irq_lock();
		change[i] = -step(drive, sense, false);
		change[i] += step(drive, sense, true);
		irq_unlock(key);
	}
	nrf_saadc_disable(NRF_SAADC);
	nrf_saadc_int_enable(NRF_SAADC, interrupts);
	k_sched_unlock();
	return 0;
}

static bool is_noisy(const int change[CYCLES])
{
	float mean = 0.0f;
	float squares = 0.0f;
	float neighbours = 0.0f;
	float last = 0.0f;

	for (int i = 0; i < CYCLES; i++) {
		mean += (float)change[i] / CYCLES;
	}
	for (int i = 0; i < CYCLES; i++) {
		const float off = change[i] - mean;

		squares += off * off;
		neighbours += off * last;
		last = off;
	}
	if (squares > CYCLES * NOISE_STRONG * NOISE_STRONG) {
		return true;
	}
	return squares > CYCLES * NOISE_LIMIT * NOISE_LIMIT &&
	       (neighbours > NOISE_SLOW * squares || neighbours < NOISE_FLIP * squares);
}

int pressure_read(enum pad_side side, bool a_to_b, float *share)
{
	const uint32_t drive = pins[side][a_to_b ? 0 : 1];
	const uint32_t sense = pins[side][a_to_b ? 1 : 0];
	uint8_t *const used = &period_used[side][a_to_b];
	int change[CYCLES];
	float sum = 0.0f;
	float weights = 0.0f;
	bool noisy = true;

	for (int tries = 0; noisy && tries < ARRAY_SIZE(periods); tries++) {
		const int err = measure(drive, sense, periods[*used], change);

		if (err != 0) {
			return err;
		}
		noisy = is_noisy(change);
		if (noisy) {
			*used = !*used;
		}
	}
	if (noisy) {
		return -EAGAIN;
	}
	for (int i = 0; i < CYCLES; i++) {
		const float weight = 1.0f - cosf(6.2831853f * (i + 1) / (CYCLES + 1));

		sum += weight * change[i];
		weights += weight;
	}
	*share = (sum / weights + ADC_FULL) * (100000.0f / (2 * ADC_FULL));
	return 0;
}

int pressure_init(enum pad_side side)
{
	const uint32_t a = pins[side][0];
	const uint32_t b = pins[side][1];
	bool ok;

	/* The cycle counter times the waits */
	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

	nrf_gpio_cfg_input(a, NRF_GPIO_PIN_PULLUP);
	nrf_gpio_cfg_input(b, NRF_GPIO_PIN_PULLUP);
	k_busy_wait(1000);
	ok = nrf_gpio_pin_read(a) && nrf_gpio_pin_read(b);
	if (ok) {
		nrf_gpio_pin_clear(b);
		nrf_gpio_cfg_output(b);
		k_busy_wait(1000);
		ok = nrf_gpio_pin_read(a);
	}
	return ok ? 0 : -EIO;
}
