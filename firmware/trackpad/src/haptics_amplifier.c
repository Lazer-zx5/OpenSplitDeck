/*
 * Plays the haptics through a MAX98357A amplifier on the I2S unit. It wants 16000 samples a second,
 * so each of ours becomes 4. The left word of a frame is for the left pad, the right word for the
 * right one. With one pad both words are the same, so it does not matter which one the amplifier plays.
 */
#include "haptics.h"
#include "haptics_output.h"

#include <errno.h>
#include <nrfx_i2s.h>
#include <string.h>
#include <zephyr/devicetree.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#define AMP  DT_COMPAT_GET_ANY_STATUS_OKAY(opensplitdeck_pad_amplifier)
#define UNIT DT_PHANDLE(AMP, i2s)
#define PIN(name) NRF_DT_GPIOS_TO_PSEL(AMP, name)

BUILD_ASSERT(!DT_NODE_HAS_STATUS(UNIT, okay), "The trackpad amplifier uses this I2S unit");

#define BLOCK    8 /* our samples, 2 ms. Two blocks wait in line, so longer ones make clicks late */
#define REPEAT   4  /* 32 MHz / 63 / 32 / 4 = 3968 of our samples a second */
#define WAKE     4  /* blocks of silence: the amplifier needs up to 7.5 ms to turn on */
#define STAY_ON  500 /* blocks, 1 s: the next tick then plays without that delay */
#define PLAYED   3  /* silent blocks until the last sound is out */

/*
 * The strongest swing. With GAIN on Vin (6 dB) full scale is 3.6 V, so this is 1.8 V or 220 mA in
 * the 8.2 ohm motor. Its real limit is unknown: raise this only in small steps.
 */
#define STRONGEST 0.5f

static nrfx_i2s_t i2s = NRFX_I2S_INSTANCE(DT_REG_ADDR(UNIT));
static int16_t frames[2][BLOCK * REPEAT][2] __aligned(4);
static int next_block;
static int wake_blocks;
static bool used[PAD_SIDES];
static float last[PAD_SIDES];
static volatile int silent_blocks[PAD_SIDES];
static volatile bool running;
static volatile bool turn_off; /* without staying on */

static void fill(int16_t block[][2])
{
	float samples[BLOCK];

	if (wake_blocks > 0) {
		wake_blocks--;
		memset(block, 0, sizeof(frames[0]));
		return;
	}
	for (int side = 0; side < PAD_SIDES; side++) {
		if (!used[side]) {
			continue;
		}
		silent_blocks[side] = haptics_render(side, samples, BLOCK) ? 0 : silent_blocks[side] + 1;
		for (int i = 0; i < BLOCK * REPEAT; i++) {
			const float from = i < REPEAT ? last[side] : samples[i / REPEAT - 1];
			const float share = (i % REPEAT + 1) / (float)REPEAT;
			const float level = from + (samples[i / REPEAT] - from) * share;

			block[i][side] = (int16_t)(level * STRONGEST * INT16_MAX);
			if (!used[!side]) {
				block[i][!side] = block[i][side];
			}
		}
		last[side] = samples[BLOCK - 1];
	}
}

static nrfx_i2s_buffers_t next_buffer(void)
{
	const nrfx_i2s_buffers_t buffer = {
		.p_tx_buffer = (uint32_t *)frames[next_block],
		.buffer_size = BLOCK * REPEAT,
	};

	fill(frames[next_block]);
	next_block = !next_block;
	return buffer;
}

/* Call with interrupts locked. */
static void start(void)
{
	nrfx_i2s_buffers_t buffer;

	for (int side = 0; side < PAD_SIDES; side++) {
		silent_blocks[side] = 0;
		last[side] = 0.0f;
	}
	wake_blocks = WAKE;
	turn_off = false;
	buffer = next_buffer();
	running = nrfx_i2s_start(&i2s, &buffer, 0) == 0;
}

static bool is_silent_for(int blocks)
{
	for (int side = 0; side < PAD_SIDES; side++) {
		if (used[side] && silent_blocks[side] < blocks) {
			return false;
		}
	}
	return true;
}

static void on_event(nrfx_i2s_buffers_t const *released, uint32_t status)
{
	const unsigned int key = irq_lock();

	ARG_UNUSED(released);
	if (status & NRFX_I2S_STATUS_TRANSFER_STOPPED) {
		running = false;
		if (haptics_active(PAD_LEFT) || haptics_active(PAD_RIGHT)) {
			start();
		}
	} else if (status & NRFX_I2S_STATUS_NEXT_BUFFERS_NEEDED) {
		if (is_silent_for(turn_off ? PLAYED : STAY_ON)) {
			nrfx_i2s_stop(&i2s); /* the amplifier turns off without its clock */
		} else {
			const nrfx_i2s_buffers_t buffer = next_buffer();

			nrfx_i2s_next_buffers_set(&i2s, &buffer);
		}
	}
	irq_unlock(key);
}

int haptics_output_init(enum pad_side side)
{
	nrfx_i2s_config_t config = NRFX_I2S_DEFAULT_CONFIG(PIN(bclk_gpios), PIN(lrclk_gpios),
							   NRF_I2S_PIN_NOT_CONNECTED, PIN(din_gpios),
							   NRF_I2S_PIN_NOT_CONNECTED);
	int err;

	config.irq_priority = IRQ_PRIO_LOWEST;
	config.channels = NRF_I2S_CHANNELS_STEREO;
	config.prescalers.mck_setup = NRF_I2S_MCK_32MDIV63;
	config.prescalers.ratio = NRF_I2S_RATIO_32X;
	IRQ_CONNECT(DT_IRQN(UNIT), IRQ_PRIO_LOWEST, nrfx_i2s_irq_handler, &i2s, 0);
	err = nrfx_i2s_init(&i2s, &config, on_event);
	if (err != 0 && err != -EALREADY) {
		return err;
	}
	used[side] = true;
	return 0;
}

void haptics_output_start(enum pad_side side)
{
	const unsigned int key = irq_lock();

	silent_blocks[side] = 0;
	if (!running) {
		start();
	}
	irq_unlock(key);
}

void haptics_output_finish(enum pad_side side)
{
	turn_off = true;
	while (running && silent_blocks[side] < PLAYED) {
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
