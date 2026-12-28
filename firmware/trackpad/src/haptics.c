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

/* Effects of different kinds play together, as on the controller. In the order of haptics_type. */
enum { VOICE_TICK, VOICE_CLICK, VOICE_TONE, VOICE_SWEEP, VOICE_PULSE, VOICES };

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

/*
 * Steam's scripts: the effects a pad plays one after another, each `after_ms` after the one before.
 * The notes are the ones sc26re found in the controller's firmware.
 */
struct script_step {
	uint16_t after_ms;
	bool fixed_gain; /* the gain in the report does not change this one */
	struct haptics_effect effect;
};

#define NOTE(after, hz, ms, db)                                                                    \
	{ after, false, { .type = HAPTICS_TONE, .frequency_hz = hz, .duration_ms = ms, .gain_db = db } }
#define SLIDE(after, from, to, ms, db, fixed)                                                      \
	{ after, fixed, { .type = HAPTICS_SWEEP, .frequency_hz = from, .end_frequency_hz = to,     \
			  .duration_ms = ms, .gain_db = db } }
#define PUSH_4_MS { 0, false, { .type = HAPTICS_PULSE, .on_us = 4000, .repeats = 1 } }
#define BUZZ(after)                                                                                \
	{ after, false, { .type = HAPTICS_TONE, .frequency_hz = 50, .duration_ms = 500,            \
			  .lfo_hz = 100, .lfo_depth = 100 } }
#define END(after) { after, false, { .type = HAPTICS_STOP } }

#define STEPS(...) ((const struct script_step[]){ __VA_ARGS__ })

static const struct script_step *const scripts[] = {
	[1] = STEPS(PUSH_4_MS, NOTE(30, 588, 80, 0), NOTE(81, 699, 80, -3), NOTE(81, 882, 80, -3),
		    END(81)),
	[2] = STEPS(PUSH_4_MS, NOTE(30, 588, 80, 0), NOTE(81, 699, 80, -3), NOTE(81, 882, 80, -3),
		    NOTE(81, 1176, 160, -22), END(160)),
	[3] = STEPS(NOTE(0, 900, 80, 0), NOTE(120, 985, 80, 0), NOTE(120, 900, 80, 0),
		    NOTE(120, 985, 80, 0), END(120)),
	[4] = STEPS(NOTE(0, 985, 80, 0), NOTE(120, 900, 80, 0), NOTE(120, 985, 80, 0),
		    NOTE(120, 900, 80, 0), END(120)),
	[5] = STEPS(NOTE(0, 882, 80, -3), NOTE(81, 699, 80, -3), NOTE(81, 588, 80, 0), END(81)),
	[6] = STEPS(NOTE(0, 588, 80, 0), NOTE(81, 882, 80, -3), END(81)),
	[7] = STEPS(NOTE(0, 882, 80, -3), NOTE(81, 588, 80, 0), END(81)),
	[8] = STEPS(NOTE(0, 588, 75, 0), NOTE(150, 785, 75, 0), NOTE(150, 882, 75, 0),
		    NOTE(150, 935, 75, 0), END(150)),
	[9] = STEPS(NOTE(0, 588, 75, 0), NOTE(150, 935, 75, 0), NOTE(150, 882, 75, 0),
		    NOTE(150, 785, 75, 0), END(150)),
	[10] = STEPS(SLIDE(0, 400, 1000, 300, 0, false), SLIDE(300, 400, 1000, 300, 0, false),
		     SLIDE(300, 400, 1000, 300, 0, false), END(300)),
	[11] = STEPS(SLIDE(0, 935, 588, 250, -6, true), BUZZ(250), END(500)),
	[12] = STEPS(NOTE(0, 65, 200, -3), NOTE(30, 699, 80, -3), NOTE(61, 588, 80, 0),
		     NOTE(61, 699, 80, -3), NOTE(61, 588, 80, 0), NOTE(61, 699, 80, -3),
		     NOTE(61, 588, 80, 0), NOTE(61, 65, 200, -3), NOTE(120, 699, 80, -3),
		     NOTE(61, 588, 80, 0), NOTE(61, 699, 80, -3), NOTE(61, 588, 80, 0),
		     NOTE(61, 699, 80, -3), NOTE(61, 588, 80, 0), NOTE(61, 65, 200, -3), END(81)),
	/* Its two other tones are for a grip motor. */
	[13] = STEPS(NOTE(0, 65, 200, -3), END(3030)),
	[14] = STEPS(NOTE(0, 65, 200, -3), NOTE(30, 620, 700, -6), NOTE(70, 500, 700, -6),
		     NOTE(70, 620, 700, -6), NOTE(70, 500, 700, -6), NOTE(70, 620, 700, -6),
		     NOTE(70, 500, 700, -6), NOTE(70, 620, 700, -6), NOTE(70, 500, 700, -6),
		     NOTE(70, 620, 700, -6), NOTE(70, 500, 700, -6), NOTE(70, 620, 700, -6),
		     NOTE(70, 500, 700, -6), NOTE(70, 620, 700, -6), NOTE(70, 500, 700, -6),
		     NOTE(70, 620, 700, -6), NOTE(70, 65, 200, -3), END(81)),
	[15] = STEPS(NOTE(0, 65, 200, -3), NOTE(70, 1000, 70, -8), NOTE(70, 1200, 70, -8),
		     NOTE(70, 1000, 70, -8), NOTE(70, 1200, 70, -8), NOTE(70, 1000, 70, -8),
		     NOTE(70, 1200, 70, -8), NOTE(70, 1000, 70, -8), NOTE(70, 1200, 70, -8),
		     NOTE(70, 1000, 70, -8), NOTE(70, 1200, 70, -8), NOTE(70, 1000, 70, -8),
		     END(70)),
	/* The controller plays a recorded scream. This only imitates its pitch and strength. */
	[16] = STEPS(SLIDE(0, 1100, 1600, 320, -7, true), SLIDE(320, 1440, 1490, 320, -5, true),
		     SLIDE(320, 1430, 1290, 240, -10, true), END(240)),
};

struct script {
	const struct script_step *next; /* NULL when none plays */
	uint32_t wait;                  /* samples until then */
	int8_t gain_db;
};

/* Sound that Steam sends in pieces. */
struct stream {
	uint8_t bytes[512];
	size_t first;
	size_t count;
	uint8_t format; /* 0 = Steam has not said yet */
	bool playing;
	int between; /* samples played since `now` */
	float now;
	float next;
};

static struct voice voices[PAD_SIDES][VOICES];
static struct script playing_scripts[PAD_SIDES];
static struct stream streams[PAD_SIDES];
static bool ready[PAD_SIDES];
static enum pad_side roles[PAD_SIDES] = { [PAD_LEFT] = PAD_LEFT, [PAD_RIGHT] = PAD_RIGHT };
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
	const float in = v->at / fminf(SWEEP_FADE_IN, v->samples / 2);
	const float out = (float)(v->samples - 1 - v->at) / (SWEEP_FADE_OUT - 1);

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

/*
 * Formats 1..3: 16 bit, 5..7: 8 bit, 9..11: 8 bit mu-law, each with 4000, 2000 and 1000 samples a
 * second. The controller's pads do not play 0, 4 and 8 with 8000 either.
 */
static size_t sample_size(const struct stream *s)
{
	return s->format < 4 ? 2 : 1;
}

/* Reads the oldest sample without removing it. */
static bool peek(const struct stream *s, float *sample)
{
	const uint8_t low = s->bytes[s->first];
	const uint8_t high = s->bytes[(s->first + 1) % sizeof(s->bytes)];

	if (s->count < sample_size(s)) {
		return false;
	}
	if (s->format < 4) {
		*sample = (int16_t)(low | high << 8) / 32768.0f;
	} else if (s->format < 8) {
		*sample = (int8_t)low / 128.0f;
	} else {
		const uint8_t code = ~low;
		const int size = (((code & 0x0F) << 3) + 132) << (code >> 4 & 7);

		*sample = (code & 0x80 ? 132 - size : size - 132) / 32768.0f;
	}
	return true;
}

static float next_stream_sample(struct stream *s)
{
	int spread; /* our samples per sample of the stream */
	float sample;

	if (!s->playing) {
		return 0.0f;
	}
	spread = 1 << ((s->format & 3) - 1);
	if (s->between == 0) {
		if (!peek(s, &s->now)) {
			s->playing = false; /* ran dry: collects a little again before going on */
			s->count = 0;
			return 0.0f;
		}
		s->first = (s->first + sample_size(s)) % sizeof(s->bytes);
		s->count -= sample_size(s);
		if (!peek(s, &s->next)) {
			s->next = s->now;
		}
	}
	sample = s->now + (s->next - s->now) * s->between / spread;
	s->between = (s->between + 1) % spread;
	return sample;
}

static void clear_stream(struct stream *s)
{
	s->playing = false;
	s->count = 0;
	s->between = 0;
}

static int set_voice(enum pad_side side, const struct haptics_effect *effect);

/* Call once per sample. */
static void run_script(enum pad_side side)
{
	struct script *const s = &playing_scripts[side];

	while (s->next != NULL && s->wait == 0) {
		struct haptics_effect effect = s->next->effect;

		if (effect.type == HAPTICS_STOP) {
			s->next = NULL;
			return;
		}
		if (!s->next->fixed_gain) {
			effect.gain_db += s->gain_db;
		}
		set_voice(side, &effect);
		s->next++;
		s->wait = s->next->after_ms * (HAPTICS_RATE_HZ / 1000);
	}
	if (s->next != NULL) {
		s->wait--;
	}
}

bool haptics_render(enum pad_side side, float *samples, size_t count)
{
	const bool playing = haptics_active(side);

	for (size_t i = 0; i < count; i++) {
		float sum = next_stream_sample(&streams[side]);

		run_script(side);
		for (int v = 0; v < VOICES; v++) {
			sum += next_sample(&voices[side][v]);
		}
		samples[i] = fmaxf(-1.0f, fminf(1.0f, sum * volume));
	}
	return playing;
}

bool haptics_active(enum pad_side side)
{
	for (int v = 0; v < VOICES; v++) {
		if (voices[side][v].type != HAPTICS_STOP) {
			return true;
		}
	}
	return playing_scripts[side].next != NULL || streams[side].playing;
}

int haptics_init(enum pad_side side)
{
	const int err = haptics_output_init(side);

	ready[side] = err == 0;
	return err;
}

void haptics_set_volume(int8_t db)
{
	volume = from_db(db < -24 ? -24 : db > 6 ? 6 : db);
}

static int set_voice(enum pad_side side, const struct haptics_effect *effect)
{
	const int gain_db = effect->gain_db < -24 ? -24 : effect->gain_db > 24 ? 24 : effect->gain_db;
	const int slot = effect->type - HAPTICS_TICK;
	struct voice v = { .type = effect->type, .gain = from_db(gain_db), .growth = 1.0f };
	unsigned int key;

	switch (effect->type) {
	case HAPTICS_STOP:
		key = haptics_output_lock();
		for (int i = VOICE_TONE; i < VOICES; i++) { /* ticks and clicks play to their end */
			voices[side][i].type = HAPTICS_STOP;
		}
		playing_scripts[side].next = NULL;
		clear_stream(&streams[side]);
		haptics_output_unlock(key);
		return 0;
	case HAPTICS_TICK:
		v.gain = 1.0f; /* the controller ignores the gain of ticks and clicks */
		v.samples = TICK_SAMPLES;
		break;
	case HAPTICS_CLICK:
		v.gain = 1.0f;
		v.samples = CLICK_SAMPLES;
		break;
	case HAPTICS_SWEEP:
		if (effect->frequency_hz == 0 || effect->end_frequency_hz == 0 || effect->duration_ms == 0 ||
		    effect->end_frequency_hz > HAPTICS_RATE_HZ / 2) {
			return -EINVAL;
		}
		__attribute__((fallthrough));
	case HAPTICS_TONE:
		if (effect->frequency_hz > HAPTICS_RATE_HZ / 2) {
			return -EINVAL;
		}
		if (effect->frequency_hz == 0) {
			v.type = HAPTICS_STOP; /* silence instead of the last tone */
		}
		v.samples = effect->duration_ms * (HAPTICS_RATE_HZ / 1000);
		v.step = (float)effect->frequency_hz / HAPTICS_RATE_HZ;
		if (effect->type == HAPTICS_SWEEP) {
			v.growth = powf((float)effect->end_frequency_hz / effect->frequency_hz,
					1.0f / v.samples);
		} else if (effect->lfo_hz != 0) {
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

	v.lfo_phase = -0.125f;
	key = haptics_output_lock();
	if (effect->type == HAPTICS_TONE && voices[side][slot].type == HAPTICS_TONE) {
		v.phase = voices[side][slot].phase; /* without a crack */
		v.lfo_phase = voices[side][slot].lfo_phase;
	}
	if (slot > VOICE_CLICK || voices[side][slot].type == HAPTICS_STOP) {
		voices[side][slot] = v;
	}
	haptics_output_unlock(key);
	return 0;
}

int haptics_play(enum pad_side side, const struct haptics_effect *effect)
{
	int err;

	if (!ready[side]) {
		return -ENODEV;
	}
	err = set_voice(side, effect);
	if (haptics_active(side)) {
		haptics_output_start(side);
	}
	return err;
}

static uint16_t le16(const uint8_t *p)
{
	return p[0] | p[1] << 8;
}

/* Side codes 0 left pad, 1 right pad, 2 and 6 both. 3, 4, 5 and 7 are the grip motors. */
static bool is_for(enum pad_side side, uint8_t code)
{
	code &= 0x7F;
	return code == (roles[side] == PAD_RIGHT ? 1 : 0) || code == 2 || code == 6;
}

static int pulse_report(enum pad_side side, const uint8_t *data)
{
	struct haptics_effect effect = {
		.type = HAPTICS_PULSE,
		.on_us = le16(&data[1]),
		.off_us = le16(&data[3]),
		.repeats = le16(&data[5]),
	};

	/* Only in this report, 0 means right and 1 left. */
	if (!is_for(side, data[0] < 2 ? !data[0] : data[0])) {
		return 0;
	}
	if (effect.on_us == 0) {
		effect.type = HAPTICS_STOP;
	} else if (effect.off_us == 0) {
		effect.type = HAPTICS_TICK;
	} else if (effect.repeats == 3 || effect.repeats == 4) {
		effect.type = HAPTICS_CLICK;
	}
	return haptics_play(side, &effect);
}

static int script_report(enum pad_side side, uint8_t id, int8_t gain_db)
{
	struct script *const s = &playing_scripts[side];
	unsigned int key;

	if (id == 0 || id >= sizeof(scripts) / sizeof(scripts[0])) {
		return -EINVAL;
	}
	key = haptics_output_lock();
	if (s->next == NULL) { /* one that already plays goes on, as on the controller */
		s->wait = 0;
		s->gain_db = gain_db < -24 ? -24 : gain_db > 24 ? 24 : gain_db;
		s->next = scripts[id];
	}
	haptics_output_unlock(key);
	haptics_output_start(side);
	return 0;
}

/* Side codes 3 left pad, 5 both. The others are for the grip motors, except 4 in report 0x86. */
static int stream_report(enum pad_side side, uint8_t report_id, const uint8_t *data, size_t len)
{
	struct stream *const s = &streams[side];
	const bool control = report_id == 0x86;
	uint8_t code = data[0];
	unsigned int key;

	if (control) {
		code = data[1];
	} else if (report_id == 0x89) {
		if (data[0] + 2u > len) {
			return -EINVAL;
		}
		code = data[1];
		len = data[0] + 1u;
		data++;
	}
	if (code != 5 && !(code == 3 && roles[side] == PAD_LEFT) &&
	    !(code == 4 && roles[side] == PAD_RIGHT && control)) {
		return 0;
	}
	if (control && data[0] == 2 && (data[2] > 11 || (data[2] & 3) == 0)) {
		return -EINVAL;
	}

	key = haptics_output_lock();
	if (control) {
		if (data[0] == 1 || data[0] == 2) {
			clear_stream(s);
		}
		if (data[0] == 2) {
			s->format = data[2];
		}
	} else {
		/* Starts once more than 8 ms (4000 a second) are waiting, so that it does not run dry */
		if (s->format != 0 && !s->playing && s->count > 64 * sample_size(s) >> (s->format & 3)) {
			s->playing = true;
			s->between = 0;
		}
		for (size_t i = 1; i < len && s->count < sizeof(s->bytes); i++) {
			s->bytes[(s->first + s->count++) % sizeof(s->bytes)] = data[i];
		}
	}
	haptics_output_unlock(key);
	if (s->playing) {
		haptics_output_start(side);
	}
	return 0;
}

static int play_report(enum pad_side side, uint8_t report_id, const uint8_t *data, size_t len)
{
	static const uint8_t length[] = { 7, 3, 9, 8, 3, 3, 1, 0, 2 }; /* reports 0x81..0x89 */
	struct haptics_effect effect = { 0 };

	if (report_id < 0x81 || report_id > 0x89 || report_id == 0x88) {
		return -ENOTSUP;
	}
	if (len < length[report_id - 0x81]) {
		return -EINVAL;
	}
	if (report_id == 0x81) {
		return pulse_report(side, data);
	}
	if (report_id >= 0x86) {
		return stream_report(side, report_id, data, len);
	}
	if (!is_for(side, data[0])) {
		return 0;
	}
	switch (report_id) {
	case 0x85:
		return script_report(side, data[1], (int8_t)data[2]);
	case 0x82:
		if (data[1] > 2) {
			return -EINVAL;
		}
		effect.type = data[1] == 0 ? HAPTICS_STOP : data[1] == 1 ? HAPTICS_TICK : HAPTICS_CLICK;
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
	return haptics_play(side, &effect);
}

void haptics_set_role(enum pad_side side, enum pad_side role)
{
	roles[side] = role;
}

int haptics_report(uint8_t report_id, const uint8_t *data, size_t len)
{
	int result = 0;

	for (int side = 0; side < PAD_SIDES; side++) {
		const int err = ready[side] ? play_report(side, report_id, data, len) : 0;

		result = err != 0 ? err : result;
	}
	return result;
}
