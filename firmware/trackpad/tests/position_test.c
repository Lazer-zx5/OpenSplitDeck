/* Checks position.c on the PC: gcc -Wall -I../src position_test.c ../src/position.c -lm -o t && ./t */
#include "position.h"

#include <assert.h>
#include <stdio.h>

static struct position pad;

/* A round touch centred on a crossing */
static bool touch(int row, int col, uint16_t *x, uint16_t *y)
{
	int32_t drop[PAD_ROWS][PAD_COLS];

	for (int r = 0; r < PAD_ROWS; r++) {
		for (int c = 0; c < PAD_COLS; c++) {
			int d2 = (r - row) * (r - row) + (c - col) * (c - col);

			drop[r][c] = d2 == 0 ? 2500 : d2 <= 2 ? 900 : -300;
		}
	}
	return position_find(&pad, drop, x, y);
}

/* Feeds one touched reading to the smoothing and returns the x it reports */
static int filtered(uint16_t x)
{
	uint16_t y = 500;

	position_smooth(&pad, true, 12, &x, &y);
	return x;
}

/* A finger jumps from 0 to 100: where the shown position is after this many readings */
static int after(int readings, int elapsed_ms)
{
	struct position p = { 0 };
	uint16_t x = 0, y = 0;

	position_smooth(&p, true, elapsed_ms, &x, &y);
	while (readings--) {
		x = y = 100;
		position_smooth(&p, true, elapsed_ms, &x, &y);
	}
	return x;
}

/* One crossing dropped by this much. Is it a touch? */
static bool peak(int32_t value)
{
	const int32_t drop[PAD_ROWS][PAD_COLS] = { [3] = { [3] = value } };
	uint16_t x, y;

	return position_find(&pad, drop, &x, &y);
}

/* A finger lowered over this many readings, down to a drop of 2000, held for 10 more */
static bool seen_after(int readings)
{
	int32_t rest[PAD_ROWS][PAD_COLS] = { [3] = { [3] = 14000 << REST_SHIFT } };
	bool seen = false;

	for (int i = 0; i < readings + 10 && !seen; i++) {
		const int real = 14000 - (i < readings ? 2000 * i / readings : 2000);
		const int32_t drop[PAD_ROWS][PAD_COLS] = {
			[3] = { [3] = rest[3][3] / (1 << REST_SHIFT) - real }
		};

		seen = peak(drop[3][3]);
		if (!seen) {
			position_learn_rest(rest, drop);
		}
	}
	assert(!peak(0));
	return seen;
}

/* Started with a finger on the pad, which is then lifted: usable again within 2 seconds */
static bool rest_recovers(void)
{
	int32_t rest[PAD_ROWS][PAD_COLS] = { [3] = { [3] = 12000 << REST_SHIFT } };
	int32_t drop[PAD_ROWS][PAD_COLS] = { 0 };

	for (int i = 0; i < 2 * 83; i++) {
		drop[3][3] = rest[3][3] / (1 << REST_SHIFT) - 14000;
		position_learn_rest(rest, drop);
	}
	return drop[3][3] > -700;
}

int main(void)
{
	const int32_t untouched[PAD_ROWS][PAD_COLS] = { { 500, -700 } };
	int wait = 0;
	uint16_t x, y;

	assert(!position_find(&pad, untouched, &x, &y));
	assert(touch(0, 0, &x, &y) && x > 950 && y > 950); /* both axes run backwards */
	assert(touch(7, 7, &x, &y) && x < 80 && y < 80);
	assert(touch(0, 7, &x, &y) && x > 950 && y < 80);
	assert(touch(3, 3, &x, &y) && x == y && x > 560 && x < 600);

	assert(filtered(20) == 20);   /* a new touch counts at once */
	assert(filtered(900) == 20);  /* one bad reading is hidden */
	assert(filtered(20) == 20);
	assert(filtered(20) == 20);
	assert(filtered(500) == 20);   /* a real move starts one reading later */
	assert(filtered(500) > 300);   /* and is followed quickly */
	for (int i = 0; i < 100; i++) {
		x = filtered(500);
	}
	assert(x == 500);              /* until it arrives */
	filtered(510);
	assert(filtered(510) < 505);   /* small movements are smoothed */
	position_smooth(&pad, false, 12, &x, &y);
	assert(filtered(20) == 20);   /* lifting and touching elsewhere is not a jump */

	/* As quick with half the readings, which is what two pads get */
	assert(after(16, 12) > 60 && after(16, 12) - after(8, 24) < 8);
	assert(after(8, 24) - after(16, 12) < 8);

	assert(!position_confirm(&wait, true, false)); /* a single reading is not a touch */
	assert(position_confirm(&wait, true, false));
	assert(position_confirm(&wait, true, true));   /* a touch is not lost when a buzz starts */
	assert(!position_confirm(&wait, false, true));
	for (int i = 0; i < 4; i++) {
		assert(!position_confirm(&wait, true, i < 2)); /* also when the buzz ends meanwhile */
	}
	assert(position_confirm(&wait, true, false));

	assert(seen_after(0) && seen_after(8 * 83)); /* fast and very slow fingers */
	assert(!peak(500));  /* hovering */
	assert(peak(1100));  /* the lightest touch */
	assert(peak(800));   /* does not flicker */
	assert(!peak(700));
	assert(!peak(800));
	assert(rest_recovers());
	puts("All checks passed");
	return 0;
}
