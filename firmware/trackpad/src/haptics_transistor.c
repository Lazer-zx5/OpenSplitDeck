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
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#define TOP       500 /* of 16 MHz: 32 kHz, too high to hear */
#define PER_VALUE (16000000 / TOP / HAPTICS_RATE_HZ)
#define BLOCK     16 /* samples, 4 ms */
#define ACTIVE_HIGH 0x8000

struct motor {
	nrfx_pwm_t pwm;
	uint32_t pin;
	nrf_pwm_values_common_t blocks[2][BLOCK];
	volatile bool running;
	int silent_blocks;
};

#define PWM(node) DT_PHANDLE(node, pwm)
#define CHECK(node)                                                                                \
	BUILD_ASSERT(!DT_NODE_HAS_STATUS(PWM(node), okay), "A trackpad motor uses this PWM unit");
#define MOTOR(node)                                                                                \
	[DT_ENUM_IDX(node, side)] = {                                                              \
		.pwm = NRFX_PWM_INSTANCE(DT_REG_ADDR(PWM(node))),                                  \
		.pin = NRF_DT_GPIOS_TO_PSEL(node, gpios),                                          \
	},
/* Two motors on one PWM unit do not build: the interrupt would be connected twice. */
#define CONNECT(node)                                                                              \
	IRQ_CONNECT(DT_IRQN(PWM(node)), IRQ_PRIO_LOWEST, nrfx_pwm_irq_handler,                     \
		    &motors[DT_ENUM_IDX(node, side)].pwm, 0);

DT_FOREACH_STATUS_OKAY(opensplitdeck_pad_motor, CHECK)

static struct motor motors[PAD_SIDES] = { DT_FOREACH_STATUS_OKAY(opensplitdeck_pad_motor, MOTOR) };

static void fill(struct motor *m, int index)
{
	nrf_pwm_values_common_t *const block = m->blocks[index];
	float samples[BLOCK];

	m->silent_blocks = haptics_render(m - motors, samples, BLOCK) ? 0 : m->silent_blocks + 1;
	for (int i = 0; i < BLOCK; i++) {
		/* The negative half holds the strongest swing of a click */
		block[i] = ACTIVE_HIGH | (samples[i] < 0.0f ? (uint16_t)(-samples[i] * TOP) : 0);
	}
}

/* Call with interrupts locked. */
static void start(struct motor *m)
{
	const nrf_pwm_sequence_t sequences[2] = {
		{ .values.p_common = m->blocks[0], .length = BLOCK, .repeats = PER_VALUE - 1 },
		{ .values.p_common = m->blocks[1], .length = BLOCK, .repeats = PER_VALUE - 1 },
	};

	m->silent_blocks = 0;
	fill(m, 0);
	fill(m, 1);
	m->running = true;
	nrfx_pwm_complex_playback(&m->pwm, &sequences[0], &sequences[1], 1,
				  NRFX_PWM_FLAG_LOOP | NRFX_PWM_FLAG_SIGNAL_END_SEQ0 |
					  NRFX_PWM_FLAG_SIGNAL_END_SEQ1 |
					  NRFX_PWM_FLAG_NO_EVT_FINISHED);
}

static void on_event(nrfx_pwm_event_type_t event, void *context)
{
	struct motor *const m = context;
	const unsigned int key = irq_lock();

	if (event == NRFX_PWM_EVENT_STOPPED) {
		m->running = false;
		if (haptics_active(m - motors)) {
			start(m);
		}
	} else if (event == NRFX_PWM_EVENT_END_SEQ0 || event == NRFX_PWM_EVENT_END_SEQ1) {
		fill(m, event == NRFX_PWM_EVENT_END_SEQ0 ? 0 : 1);
		if (m->silent_blocks == 3) { /* both blocks are silent and the last sound is out */
			nrfx_pwm_stop(&m->pwm, false);
		}
	}
	irq_unlock(key);
}

int haptics_output_init(enum pad_side side)
{
	struct motor *const m = &motors[side];
	nrfx_pwm_config_t config = NRFX_PWM_DEFAULT_CONFIG(
		m->pin, NRF_PWM_PIN_NOT_CONNECTED, NRF_PWM_PIN_NOT_CONNECTED, NRF_PWM_PIN_NOT_CONNECTED);
	int err;

	if (m->pwm.p_reg == NULL) {
		return -ENODEV; /* not in the devicetree */
	}
	config.base_clock = NRF_PWM_CLK_16MHz;
	config.top_value = TOP;
	config.irq_priority = IRQ_PRIO_LOWEST;
	DT_FOREACH_STATUS_OKAY(opensplitdeck_pad_motor, CONNECT)
	err = nrfx_pwm_init(&m->pwm, &config, on_event, m);
	return err == -EALREADY ? 0 : err;
}

void haptics_output_start(enum pad_side side)
{
	const unsigned int key = irq_lock();

	if (!motors[side].running) {
		start(&motors[side]);
	}
	irq_unlock(key);
}

void haptics_output_finish(enum pad_side side)
{
	while (motors[side].running) {
		k_msleep(1);
	}
}

unsigned int haptics_output_lock(void)
{
	return irq_lock();
}

void haptics_output_unlock(unsigned int key)
{
	irq_unlock(key);
}
