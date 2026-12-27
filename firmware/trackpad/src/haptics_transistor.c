/*
 * Plays the haptics through one transistor, which can only push the motor one way. So only one
 * half of each wave is played: about half as strong as the controller's own amplifier.
 */
#include "haptics.h"
#include "haptics_output.h"

#include <errno.h>
#include <nrfx_pwm.h>
#include <zephyr/devicetree.h>
#include <zephyr/irq.h>
#include <zephyr/sys/util.h>

#define TOP       500 /* of 16 MHz: 32 kHz, too high to hear */
#define PER_VALUE (16000000 / TOP / HAPTICS_RATE_HZ)
#define BLOCK     16 /* samples, 4 ms */
#define ACTIVE_HIGH 0x8000

BUILD_ASSERT(!DT_NODE_HAS_STATUS(DT_NODELABEL(pwm1), okay), "The trackpad motor uses PWM1");

static nrfx_pwm_t pwm = NRFX_PWM_INSTANCE(NRF_PWM1);
static nrf_pwm_values_common_t blocks[2][BLOCK];
static bool running;
static int silent_blocks;

static void fill(nrf_pwm_values_common_t *block)
{
	float samples[BLOCK];

	silent_blocks = haptics_render(samples, BLOCK) ? 0 : silent_blocks + 1;
	for (int i = 0; i < BLOCK; i++) {
		/* The negative half holds the strongest swing of a click */
		block[i] = ACTIVE_HIGH | (samples[i] < 0.0f ? (uint16_t)(-samples[i] * TOP) : 0);
	}
}

/* Call with interrupts locked. */
static void start(void)
{
	const nrf_pwm_sequence_t sequences[2] = {
		{ .values.p_common = blocks[0], .length = BLOCK, .repeats = PER_VALUE - 1 },
		{ .values.p_common = blocks[1], .length = BLOCK, .repeats = PER_VALUE - 1 },
	};

	silent_blocks = 0;
	fill(blocks[0]);
	fill(blocks[1]);
	running = true;
	nrfx_pwm_complex_playback(&pwm, &sequences[0], &sequences[1], 1,
				  NRFX_PWM_FLAG_LOOP | NRFX_PWM_FLAG_SIGNAL_END_SEQ0 |
					  NRFX_PWM_FLAG_SIGNAL_END_SEQ1 |
					  NRFX_PWM_FLAG_NO_EVT_FINISHED);
}

static void on_event(nrfx_pwm_event_type_t event, void *context)
{
	const unsigned int key = irq_lock();

	ARG_UNUSED(context);
	if (event == NRFX_PWM_EVENT_STOPPED) {
		running = false;
		if (haptics_active()) {
			start();
		}
	} else if (event == NRFX_PWM_EVENT_END_SEQ0 || event == NRFX_PWM_EVENT_END_SEQ1) {
		fill(blocks[event == NRFX_PWM_EVENT_END_SEQ0 ? 0 : 1]);
		if (silent_blocks == 3) { /* both blocks are silent and the last sound is out */
			nrfx_pwm_stop(&pwm, false);
		}
	}
	irq_unlock(key);
}

int haptics_output_init(void)
{
	nrfx_pwm_config_t config = NRFX_PWM_DEFAULT_CONFIG(
		NRF_DT_GPIOS_TO_PSEL(DT_COMPAT_GET_ANY_STATUS_OKAY(opensplitdeck_pad_motor), gpios),
		NRF_PWM_PIN_NOT_CONNECTED, NRF_PWM_PIN_NOT_CONNECTED, NRF_PWM_PIN_NOT_CONNECTED);
	int err;

	config.base_clock = NRF_PWM_CLK_16MHz;
	config.top_value = TOP;
	config.irq_priority = IRQ_PRIO_LOWEST;
	IRQ_CONNECT(DT_IRQN(DT_NODELABEL(pwm1)), IRQ_PRIO_LOWEST, nrfx_pwm_irq_handler, &pwm, 0);
	err = nrfx_pwm_init(&pwm, &config, on_event, NULL);
	return err == -EALREADY ? 0 : err;
}

void haptics_output_start(void)
{
	const unsigned int key = irq_lock();

	if (!running) {
		start();
	}
	irq_unlock(key);
}

unsigned int haptics_output_lock(void)
{
	return irq_lock();
}

void haptics_output_unlock(unsigned int key)
{
	irq_unlock(key);
}
