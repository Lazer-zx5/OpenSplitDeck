/* Checks haptics.c on the PC: gcc -Wall -I../include -I../src haptics_test.c ../src/haptics.c -lm -o t && ./t */
#include "haptics.h"
#include "haptics_output.h"

#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static float sound[HAPTICS_RATE_HZ];

int haptics_output_init(void) { return 0; }
void haptics_output_start(void) { }
unsigned int haptics_output_lock(void) { return 0; }
void haptics_output_unlock(unsigned int key) { (void)key; }

/* Renders up to a second and returns how many samples were played, in blocks of 4. */
static int listen(float *peak)
{
	int n = 0;

	*peak = 0.0f;
	while (n + 4 <= HAPTICS_RATE_HZ && haptics_render(&sound[n], 4)) {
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

#define REPORT(right, id, ...) \
	haptics_report(right, id, (const uint8_t[]){ __VA_ARGS__ }, sizeof((uint8_t[]){ __VA_ARGS__ }))

int main(void)
{
	const struct haptics_effect tick = { .type = HAPTICS_TICK };
	const struct haptics_effect click = { .type = HAPTICS_CLICK, .gain_db = 6 };
	float peak;
	int n;

	assert(!haptics_active() && listen(&peak) == 0);

	haptics_play(&tick);
	n = listen(&peak);
	assert(n == 72 && peak > 0.6f && peak < 0.71f); /* 70 samples at -3 dB */
	haptics_play(&click);
	n = listen(&peak);
	assert(n == 96 && peak == 1.0f); /* limited, not wrapped */

	haptics_play(&tick);
	haptics_render(sound, 40);
	haptics_play(&tick); /* does not start again */
	assert(listen(&peak) == 32);

	/* Tone 160 Hz for 500 ms at 0 dB, then half as loud */
	assert(REPORT(true, 0x83, 1, 0, 0xA0, 0, 0xF4, 1, 0, 0, 0) == 0);
	n = listen(&peak);
	assert(n == 2000 && abs(waves(n) - 80) <= 1 && fabsf(peak - 0.708f) < 0.01f);
	haptics_set_volume(-9);
	assert(REPORT(true, 0x83, 1, 0, 0xA0, 0, 0xF4, 1, 0, 0, 0) == 0);
	listen(&peak);
	assert(fabsf(peak - 0.355f) < 0.01f);
	haptics_set_volume(-3);

	/* Until stopped, then sweep 60 to 400 Hz: 340 / ln(400 / 60) = 179 waves */
	assert(REPORT(true, 0x83, 1, 0, 0xA0, 0, 0, 0, 0, 0, 0) == 0);
	assert(listen(&peak) == HAPTICS_RATE_HZ && haptics_active());
	assert(REPORT(true, 0x82, 1, 0, 0) == 0 && !haptics_active());
	assert(REPORT(true, 0x84, 1, 0, 0xE8, 3, 60, 0, 0x90, 1) == 0);
	n = listen(&peak);
	assert(n == 4000 && abs(waves(n) - 179) <= 2);

	/* Sides: in 0x82 the right pad is 1, in 0x81 it is 0 */
	assert(REPORT(false, 0x82, 1, 1, 0) == 0 && !haptics_active());
	assert(REPORT(true, 0x82, 4, 1, 0) == 0 && !haptics_active());
	assert(REPORT(true, 0x81, 1, 100, 0, 0, 0, 1, 0) == 0 && !haptics_active());
	assert(REPORT(true, 0x81, 0, 100, 0, 0, 0, 1, 0) == 0 && listen(&peak) == 72);
	assert(REPORT(false, 0x81, 1, 100, 0, 100, 0, 3, 0) == 0 && listen(&peak) == 96);
	assert(REPORT(true, 0x81, 2, 0xE8, 3, 0xE8, 3, 10, 0) == 0); /* 10 x 1 ms on, 1 ms off */
	n = listen(&peak);
	assert(n == 80 && waves(n) == 9);
	assert(REPORT(true, 0x81, 0, 100, 0, 100, 0, 9, 0) == 0 && !haptics_active());

	assert(REPORT(true, 0x81, 0, 0) == -EINVAL);
	assert(REPORT(true, 0x82, 1, 9, 0) == -EINVAL);
	assert(REPORT(true, 0x83, 1, 0, 0, 0, 1, 0, 0, 0, 0) == -EINVAL);
	assert(REPORT(true, 0x80, 0) == -ENOTSUP && REPORT(true, 0x85, 0) == -ENOTSUP);
	puts("All checks passed");
	return 0;
}
