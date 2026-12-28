/* Checks haptics.c on the PC: gcc -Wall -I../include -I../src haptics_test.c ../src/haptics.c -lm -o t && ./t */
#include "haptics.h"
#include "haptics_output.h"

#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float sound[HAPTICS_RATE_HZ];

int haptics_output_init(enum pad_side side) { (void)side; return 0; }
void haptics_output_start(enum pad_side side) { (void)side; }
unsigned int haptics_output_lock(void) { return 0; }
void haptics_output_unlock(unsigned int key) { (void)key; }

/* Renders up to a second and returns how many samples were played, in blocks of 4. */
static int listen(enum pad_side side, float *peak)
{
	int n = 0;

	*peak = 0.0f;
	while (n + 4 <= HAPTICS_RATE_HZ && haptics_render(side, &sound[n], 4)) {
		for (int i = n; i < n + 4; i++) {
			*peak = fmaxf(*peak, fabsf(sound[i]));
		}
		n += 4;
	}
	return n;
}

static int waves(int samples)
{
	int count = 0;

	for (int i = 1; i < samples; i++) {
		count += sound[i - 1] < 0 && sound[i] >= 0;
	}
	return count;
}

/* Waves per second from `from` for 60 ms */
static int pitch(int from)
{
	int count = 0;

	for (int i = from + 1; i < from + 240; i++) {
		count += sound[i - 1] < 0 && sound[i] >= 0;
	}
	return count * 1000 / 60;
}

#define REPORT(id, ...) \
	haptics_report(id, (const uint8_t[]){ __VA_ARGS__ }, sizeof((uint8_t[]){ __VA_ARGS__ }))

static void check_scripts(void)
{
	float peak;
	int n;

	listen(PAD_LEFT, &peak); /* the rest of the pulses above */
	/* Script 3: 900, 985, 900 and 985 Hz, 80 ms each, 120 ms apart. Another one has to wait. */
	assert(REPORT(0x85, 1, 3, 0) == 0 && REPORT(0x85, 1, 10, 0) == 0);
	n = listen(PAD_RIGHT, &peak);
	assert(n >= 480 * 4 && n <= 480 * 4 + 4);
	for (int note = 0; note < 4; note++) {
		assert(abs(pitch(480 * note) - (note % 2 ? 985 : 900)) <= 20);
		assert(sound[480 * note + 330] == 0.0f);
	}
	assert(fabsf(peak - 0.708f) < 0.01f);
	assert(REPORT(0x85, 1, 3, (uint8_t)-6) == 0);
	listen(PAD_RIGHT, &peak);
	assert(fabsf(peak - 0.355f) < 0.01f);

	for (int id = 1; id <= 16; id++) { /* all end by themselves, none plays on the other pad */
		assert(REPORT(0x85, 1, id, 0) == 0 && haptics_active(PAD_RIGHT));
		assert(!haptics_active(PAD_LEFT));
		n = 0;
		while (haptics_active(PAD_RIGHT)) {
			assert((n += listen(PAD_RIGHT, &peak)) <= 4 * HAPTICS_RATE_HZ);
		}
		assert(peak > 0.0f || id == 13);
	}
	/* A left half that is a controller of its own plays what is meant for the right pad */
	haptics_set_role(PAD_LEFT, PAD_RIGHT);
	assert(REPORT(0x82, 0, 1, 0) == 0 && !haptics_active(PAD_LEFT));
	assert(REPORT(0x82, 1, 1, 0) == 0 && haptics_active(PAD_LEFT));
	haptics_set_role(PAD_LEFT, PAD_LEFT);
	listen(PAD_LEFT, &peak);
	listen(PAD_RIGHT, &peak);
	assert(REPORT(0x85, 1, 14, 0) == 0 && REPORT(0x82, 1, 0, 0) == 0);
	assert(!haptics_active(PAD_RIGHT)); /* off ends a script */
	assert(REPORT(0x85, 1, 0, 0) == -EINVAL && REPORT(0x85, 1, 17, 0) == -EINVAL);
	assert(REPORT(0x85, 4, 1, 0) == 0 && !haptics_active(PAD_RIGHT));
}

/* Sends 20 pieces of 32 bytes and returns how many samples came out. */
static int stream(uint8_t format, const uint8_t *piece, float *peak)
{
	uint8_t report[34] = { 32, 5 };
	int n = 0;

	assert(REPORT(0x86, 2, 5, format) == 0);
	memcpy(&report[2], piece, 32);
	for (int i = 0; i < 20; i++) {
		assert(haptics_report(0x89, report, sizeof(report)) == 0);
		if (i >= 6) { /* let some run in, then play as much as arrives or all of it */
			for (int k = 0; k < 8 && haptics_active(PAD_RIGHT); k++) {
				haptics_render(PAD_RIGHT, &sound[n], 4);
				n += 4;
			}
		}
	}
	while (haptics_active(PAD_RIGHT)) {
		haptics_render(PAD_RIGHT, &sound[n], 4);
		n += 4;
	}
	*peak = 0.0f;
	for (int i = 0; i < n; i++) {
		*peak = fmaxf(*peak, fabsf(sound[i]));
	}
	return n;
}

static void check_streams(void)
{
	uint8_t s8[32], s16[32], ulaw[32];
	float peak;
	int n;

	/* The same square wave of half strength in all formats, 16 samples long */
	for (int i = 0; i < 32; i++) {
		s8[i] = i % 16 < 8 ? 64 : -64;
		ulaw[i] = i % 16 < 8 ? 0x8F : 0x0F; /* 16764 of 32768 */
		s16[i] = i % 2 == 0 ? 0 : i < 16 ? 0x40 : 0xC0;
	}
	assert(REPORT(0x89, 1, 5, 64) == 0 && !haptics_active(PAD_RIGHT)); /* no format yet */
	n = stream(5, s8, &peak);
	assert(abs(n - 640) <= 8 && abs(waves(n) - 40) <= 1 && fabsf(peak - 0.354f) < 0.001f);
	n = stream(9, ulaw, &peak);
	assert(abs(n - 640) <= 8 && abs(waves(n) - 40) <= 1 && fabsf(peak - 0.362f) < 0.001f);
	n = stream(1, s16, &peak);
	assert(abs(n - 320) <= 8 && abs(waves(n) - 20) <= 1 && fabsf(peak - 0.354f) < 0.001f);
	/* 1000 a second: the rest that does not fit into 512 bytes is lost, as on the controller */
	n = stream(7, s8, &peak);
	assert(n > 512 * 4 && n <= 640 * 4 && abs(waves(n) - n / 64) <= 2);
	for (int i = 1; i < n - 4; i++) { /* no jumps between the slower samples */
		assert(fabsf(sound[i] - sound[i - 1]) <= 0.354f / 2 + 0.001f);
	}

	/* Waits for more than 32 bytes, stops at once when told to */
	assert(REPORT(0x86, 2, 5, 5) == 0);
	for (int i = 0; i < 33; i++) {
		assert(REPORT(0x87, 5, 64) == 0 && !haptics_active(PAD_RIGHT));
	}
	assert(REPORT(0x87, 5, 64) == 0 && haptics_active(PAD_RIGHT) && haptics_active(PAD_LEFT));
	assert(REPORT(0x86, 1, 4, 0) == 0 && !haptics_active(PAD_RIGHT) && haptics_active(PAD_LEFT));
	assert(REPORT(0x86, 1, 3, 0) == 0 && !haptics_active(PAD_LEFT));

	assert(REPORT(0x86, 2, 5, 0) == -EINVAL && REPORT(0x86, 2, 5, 12) == -EINVAL);
	assert(REPORT(0x86, 2, 0, 0) == 0); /* for a grip motor */
	assert(REPORT(0x89, 9, 5, 1) == -EINVAL && REPORT(0x89, 255, 5, 1) == -EINVAL);
	assert(REPORT(0x89, 1) == -EINVAL && REPORT(0x87, 5) == 0);
	assert(REPORT(0x88, 30) == -ENOTSUP);
}

int main(void)
{
	const struct haptics_effect tick = { .type = HAPTICS_TICK };
	const struct haptics_effect click = { .type = HAPTICS_CLICK, .gain_db = 6 }; /* no effect */
	float peak;
	int n;

	haptics_init(PAD_RIGHT);
	assert(!haptics_active(PAD_RIGHT) && listen(PAD_RIGHT, &peak) == 0);

	haptics_play(PAD_RIGHT, &tick);
	n = listen(PAD_RIGHT, &peak);
	assert(n == 72 && peak > 0.6f && peak < 0.71f); /* 70 samples at -3 dB */
	haptics_play(PAD_RIGHT, &click);
	n = listen(PAD_RIGHT, &peak);
	assert(n == 96 && peak > 0.6f && peak < 0.71f);

	haptics_play(PAD_RIGHT, &tick);
	haptics_render(PAD_RIGHT, sound, 40);
	haptics_play(PAD_RIGHT, &tick); /* does not start again */
	assert(listen(PAD_RIGHT, &peak) == 32);

	/* Tone 160 Hz for 500 ms at 0 dB, then half as loud */
	assert(REPORT(0x83, 1, 0, 0xA0, 0, 0xF4, 1, 0, 0, 0) == 0);
	n = listen(PAD_RIGHT, &peak);
	assert(n == 2000 && abs(waves(n) - 80) <= 1 && fabsf(peak - 0.708f) < 0.01f);
	haptics_set_volume(-9);
	assert(REPORT(0x83, 1, 0, 0xA0, 0, 0xF4, 1, 0, 0, 0) == 0);
	listen(PAD_RIGHT, &peak);
	assert(fabsf(peak - 0.355f) < 0.01f);
	haptics_set_volume(-3);

	/* Until stopped, then sweep 60 to 400 Hz: 340 / ln(400 / 60) = 179 waves */
	assert(REPORT(0x83, 1, 0, 0xA0, 0, 0, 0, 0, 0, 0) == 0);
	assert(listen(PAD_RIGHT, &peak) == HAPTICS_RATE_HZ && haptics_active(PAD_RIGHT));
	assert(REPORT(0x82, 1, 0, 0) == 0 && !haptics_active(PAD_RIGHT));
	assert(REPORT(0x84, 1, 0, 0xE8, 3, 60, 0, 0x90, 1) == 0);
	n = listen(PAD_RIGHT, &peak);
	assert(n == 4000 && abs(waves(n) - 179) <= 2);

	/* A tone and a sweep play together, limited, not wrapped. A stop spares the click. */
	assert(REPORT(0x83, 1, 6, 0xA0, 0, 0, 0, 0, 0, 0) == 0);
	assert(REPORT(0x84, 1, 6, 0xE8, 3, 60, 0, 0x90, 1) == 0);
	assert(listen(PAD_RIGHT, &peak) == HAPTICS_RATE_HZ && peak == 1.0f);
	assert(REPORT(0x83, 1, 0, 0, 0, 0, 0, 0, 0, 0) == 0); /* 0 Hz ends the tone */
	listen(PAD_RIGHT, &peak);
	assert(!haptics_active(PAD_RIGHT));
	haptics_play(PAD_RIGHT, &click);
	assert(REPORT(0x82, 1, 0, 0) == 0 && listen(PAD_RIGHT, &peak) == 96);

	/* A pad that is not started stays quiet */
	assert(haptics_play(PAD_LEFT, &tick) == -ENODEV && !haptics_active(PAD_LEFT));
	assert(REPORT(0x82, 0, 1, 0) == 0 && !haptics_active(PAD_LEFT));

	/* Sides: in 0x82 the right pad is 1, in 0x81 it is 0 */
	haptics_init(PAD_LEFT);
	assert(REPORT(0x82, 0, 1, 0) == 0 && !haptics_active(PAD_RIGHT));
	assert(listen(PAD_LEFT, &peak) == 72);
	assert(REPORT(0x82, 1, 1, 0) == 0 && !haptics_active(PAD_LEFT));
	assert(listen(PAD_RIGHT, &peak) == 72);
	assert(REPORT(0x82, 4, 1, 0) == 0);
	assert(!haptics_active(PAD_LEFT) && !haptics_active(PAD_RIGHT));
	assert(REPORT(0x81, 1, 100, 0, 100, 0, 3, 0) == 0 && !haptics_active(PAD_RIGHT));
	assert(listen(PAD_LEFT, &peak) == 96);
	assert(REPORT(0x81, 0, 100, 0, 0, 0, 1, 0) == 0 && !haptics_active(PAD_LEFT));
	assert(listen(PAD_RIGHT, &peak) == 72);
	assert(REPORT(0x82, 2, 1, 0) == 0); /* both, each with its own sound */
	assert(listen(PAD_LEFT, &peak) == 72 && listen(PAD_RIGHT, &peak) == 72);

	assert(REPORT(0x81, 2, 0xE8, 3, 0xE8, 3, 10, 0) == 0); /* 10 x 1 ms on, 1 ms off */
	n = listen(PAD_RIGHT, &peak);
	assert(n == 80 && waves(n) == 9);
	assert(REPORT(0x81, 0, 100, 0, 100, 0, 9, 0) == 0 && !haptics_active(PAD_RIGHT));

	assert(REPORT(0x81, 0, 0) == -EINVAL);
	assert(REPORT(0x82, 1, 9, 0) == -EINVAL);
	assert(REPORT(0x83, 1, 0, 0xFF, 0xFF, 1, 0, 0, 0, 0) == -EINVAL);
	assert(REPORT(0x80, 0) == -ENOTSUP && REPORT(0x8A, 0) == -ENOTSUP);
	check_scripts();
	check_streams();
	puts("All checks passed");
	return 0;
}
