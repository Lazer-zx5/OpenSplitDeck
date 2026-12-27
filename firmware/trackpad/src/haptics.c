#include "haptics.h"
#include "haptics_output.h"

#include <errno.h>
#include <math.h>

#define TWO_PI  6.2831853f
#define STEP_US (1000000 / HAPTICS_RATE_HZ)

#define TICK_SAMPLES  70
#define CLICK_SAMPLES 93

#define SWEEP_FADE_IN  (HAPTICS_RATE_HZ * 80 / 1000)
#define SWEEP_FADE_OUT (HAPTICS_RATE_HZ * 5 / 1000)

/* Gains the 2026 controller uses when a pulse report is really a tick or a click */
#define PULSE_TICK_DB  2
#define PULSE_CLICK_DB 4

enum { VOICE_TICK, VOICE_CLICK, VOICE_OTHER, VOICES };

struct voice {
	enum haptics_type type; /* HAPTICS_STOP when silent */
	float gain;
	uint32_t at;
	uint32_t samples; /* 0 = until stopped */
	float phase;      /* in waves */
	float step;       /* waves per sample */
	float growth;     /* sweep: change of step per sample */
	float lfo_phase;
	float lfo_step;
	float lfo_depth;
	uint32_t on;
	uint32_t period;
};

static struct voice voices[VOICES];
static float volume = 0.7079f; /* -3 dB */

static float from_db(int db)
{
	return powf(10.0f, db / 20.0f);
}

/*
 * Formulas that follow the controller's recorded pulses: they correlate 0.97 (tick) and 0.94
 * (click) with them. The recordings are Valve's, so they are not included here.
 */
static float tick_wave(float ms)
{
	const float t = (ms - 2.25f) / (ms < 2.25f ? 0.8f : 2.5f);

	return expf(-t * t / 2.0f) * sinf(TWO_PI * 0.42f * ms);
}

static float click_wave(float ms)
{
	const float t = ms - 2.5f;

	return expf(ms < 2.5f ? -t * t / 2.0f : -t / 4.0f) * sinf(TWO_PI * 0.28f * ms);
}

static float sweep_fade(const struct voice *v)
{
	const float in = (float)v->at / SWEEP_FADE_IN;
	const float out = (float)(v->samples - 1 - v->at) / SWEEP_FADE_OUT;

	return fminf(1.0f, fminf(in, out));
}

static float next_sample(struct voice *v)
{
	const float ms = v->at * 1000.0f / HAPTICS_RATE_HZ;
	float sample = 0.0f;

	switch (v->type) {
	case HAPTICS_TICK:
		sample = tick_wave(ms);
		break;
	case HAPTICS_CLICK:
		sample = click_wave(ms);
		break;
	case HAPTICS_PULSE:
		sample = v->at % v->period < v->on ? 1.0f : -1.0f;
		break;
	case HAPTICS_TONE:
	case HAPTICS_SWEEP:
		sample = sinf(TWO_PI * v->phase);
		if (v->type == HAPTICS_SWEEP) {
			sample *= sweep_fade(v);
		}
		sample *= 1.0f - v->lfo_depth + v->lfo_depth * sinf(TWO_PI * v->lfo_phase);
		v->phase += v->step;
		v->phase -= floorf(v->phase);
		v->step *= v->growth;
		v->lfo_phase += v->lfo_step;
		v->lfo_phase -= floorf(v->lfo_phase);
		break;
	default:
		return 0.0f;
	}
	v->at++;
	if (v->samples != 0 && v->at >= v->samples) {
		v->type = HAPTICS_STOP;
	}
	return sample * v->gain;
}

bool haptics_render(float *samples, size_t count)
{
	const bool playing = haptics_active();

	for (size_t i = 0; i < count; i++) {
		float sum = 0.0f;

		for (int v = 0; v < VOICES; v++) {
			sum += next_sample(&voices[v]);
		}
		samples[i] = fmaxf(-1.0f, fminf(1.0f, sum * volume));
	}
	return playing;
}

bool haptics_active(void)
{
	for (int v = 0; v < VOICES; v++) {
		if (voices[v].type != HAPTICS_STOP) {
			return true;
		}
	}
	return false;
}

int haptics_init(void)
{
	return haptics_output_init();
}

void haptics_set_volume(int8_t db)
{
	volume = from_db(db < -24 ? -24 : db > 6 ? 6 : db);
}

int haptics_play(const struct haptics_effect *effect)
{
	struct voice v = { .type = effect->type, .gain = from_db(effect->gain_db), .growth = 1.0f };
	int slot = VOICE_OTHER;
	unsigned int key;

	switch (effect->type) {
	case HAPTICS_STOP:
		key = haptics_output_lock();
		for (int i = 0; i < VOICES; i++) {
			voices[i].type = HAPTICS_STOP;
		}
		haptics_output_unlock(key);
		return 0;
	case HAPTICS_TICK:
		slot = VOICE_TICK;
		v.samples = TICK_SAMPLES;
		break;
	case HAPTICS_CLICK:
		slot = VOICE_CLICK;
		v.samples = CLICK_SAMPLES;
		break;
	case HAPTICS_SWEEP:
		if (effect->end_frequency_hz == 0 || effect->duration_ms == 0 ||
		    effect->end_frequency_hz > HAPTICS_RATE_HZ / 2) {
			return -EINVAL;
		}
		__attribute__((fallthrough));
	case HAPTICS_TONE:
		if (effect->frequency_hz == 0 || effect->frequency_hz > HAPTICS_RATE_HZ / 2) {
			return -EINVAL;
		}
		v.samples = effect->duration_ms * (HAPTICS_RATE_HZ / 1000);
		v.step = (float)effect->frequency_hz / HAPTICS_RATE_HZ;
		if (effect->type == HAPTICS_SWEEP) {
			v.growth = powf((float)effect->end_frequency_hz / effect->frequency_hz,
					1.0f / v.samples);
		} else if (effect->lfo_hz != 0) {
			v.lfo_phase = -0.125f;
			v.lfo_step = (float)effect->lfo_hz / HAPTICS_RATE_HZ;
			v.lfo_depth = fminf(effect->lfo_depth, 100.0f) / 200.0f;
		}
		break;
	case HAPTICS_PULSE:
		v.on = effect->on_us / STEP_US;
		v.period = ((uint32_t)effect->on_us + effect->off_us) / STEP_US;
		v.samples = v.period * effect->repeats;
		v.gain = 1.0f;
		if (v.on == 0 || effect->repeats == 0) {
			return 0; /* too short to be played, as on the controller */
		}
		break;
	default:
		return -EINVAL;
	}

	key = haptics_output_lock();
	if (slot == VOICE_OTHER || voices[slot].type == HAPTICS_STOP) {
		voices[slot] = v;
	}
	haptics_output_unlock(key);
	haptics_output_start();
	return 0;
}

static uint16_t le16(const uint8_t *p)
{
	return p[0] | p[1] << 8;
}

/* Side codes 0 left pad, 1 right pad, 2 and 6 both. 3, 4, 5 and 7 are the grip motors. */
static bool is_for(bool right_pad, uint8_t side)
{
	side &= 0x7F;
	return side == (right_pad ? 1 : 0) || side == 2 || side == 6;
}

static int pulse_report(bool right_pad, const uint8_t *data)
{
	struct haptics_effect effect = {
		.type = HAPTICS_PULSE,
		.on_us = le16(&data[1]),
		.off_us = le16(&data[3]),
		.repeats = le16(&data[5]),
	};

	/* Only in this report, 0 means right and 1 left. */
	if (!is_for(data[0] < 2 ? !right_pad : right_pad, data[0])) {
		return 0;
	}
	if (effect.on_us == 0) {
		effect.type = HAPTICS_STOP;
	} else if (effect.off_us == 0) {
		effect.type = HAPTICS_TICK;
		effect.gain_db = PULSE_TICK_DB;
	} else if (effect.repeats == 3 || effect.repeats == 4) {
		effect.type = HAPTICS_CLICK;
		effect.gain_db = PULSE_CLICK_DB;
	}
	return haptics_play(&effect);
}

int haptics_report(bool right_pad, uint8_t report_id, const uint8_t *data, size_t len)
{
	static const uint8_t length[] = { 7, 3, 9, 8 }; /* reports 0x81..0x84 */
	struct haptics_effect effect = { 0 };

	if (report_id < 0x81 || report_id > 0x84) {
		return -ENOTSUP;
	}
	if (len < length[report_id - 0x81]) {
		return -EINVAL;
	}
	if (report_id == 0x81) {
		return pulse_report(right_pad, data);
	}
	if (!is_for(right_pad, data[0])) {
		return 0;
	}
	switch (report_id) {
	case 0x82:
		if (data[1] > 2) {
			return -EINVAL;
		}
		effect.type = data[1] == 0 ? HAPTICS_STOP : data[1] == 1 ? HAPTICS_TICK : HAPTICS_CLICK;
		effect.gain_db = (int8_t)data[2];
		break;
	case 0x83:
		effect.type = HAPTICS_TONE;
		effect.gain_db = (int8_t)data[1];
		effect.frequency_hz = le16(&data[2]);
		effect.duration_ms = le16(&data[4]);
		effect.lfo_hz = le16(&data[6]);
		effect.lfo_depth = data[8];
		break;
	default:
		effect.type = HAPTICS_SWEEP;
		effect.gain_db = (int8_t)data[1];
		effect.duration_ms = le16(&data[2]);
		effect.frequency_hz = le16(&data[4]);
		effect.end_frequency_hz = le16(&data[6]);
		break;
	}
	return haptics_play(&effect);
}
