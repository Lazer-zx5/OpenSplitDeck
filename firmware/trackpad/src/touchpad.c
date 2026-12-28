/* Steam Deck trackpad: Cirque 1CA037 over SPI. Registers: Cirque IC-DS-110811. */
#include "touchpad.h"
#include "position.h"

#include <errno.h>
#include <limits.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#define REG_VERSION   0x05
#define REG_CONFIG    0x3A /* 0x3A..0x50 are written in one go */
#define REG_ADCONTROL 0x50
#define REG_RESULTS   0x51

#define CHIP_ID       0x5A
#define ADC_COUNT     4
#define CONFIG_BYTES  (REG_ADCONTROL - REG_CONFIG + 1)
#define RESULT_BYTES  (2 * ADC_COUNT)

#define AD_START           BIT(7)
#define AD_RESULTS_UPDATED BIT(6)
#define AD_ENABLE          BIT(4)
#define AD_FORCE_ACTIVE    BIT(2)
#define AD_256_SAMPLES     0x02

#define MEASURE_TIMEOUT_MS 10
#define BASELINE_SCANS     32

/* Chip lines in physical order, the same on both pads, see SteamDeckTrackPads/PINOUT.md */
static const uint8_t rows[PAD_ROWS] = { 4, 5, 6, 7, 8, 9, 10, 16 };
static const uint8_t cols[PAD_COLS] = { 21, 22, 23, 27, 28, 29, 30, 31 };

#define BUS(node)                                                                                  \
	[DT_ENUM_IDX(node, side)] = SPI_DT_SPEC_GET(node, SPI_WORD_SET(8) | SPI_TRANSFER_MSB, 2),

static const struct spi_dt_spec buses[PAD_SIDES] = { DT_FOREACH_STATUS_OKAY(cirque_1ca037, BUS) };

static struct {
	/* Untouched readings, times 1 << REST_SHIFT */
	int32_t baseline[PAD_ROWS][PAD_COLS];
	struct position position;
	int64_t read_at;
} pads[PAD_SIDES];

static int transfer(enum pad_side side, const uint8_t *tx, uint8_t *rx, size_t len)
{
	const struct spi_buf tx_buf = { .buf = (void *)tx, .len = len };
	const struct spi_buf rx_buf = { .buf = rx, .len = len };
	const struct spi_buf_set tx_set = { .buffers = &tx_buf, .count = 1 };
	const struct spi_buf_set rx_set = { .buffers = &rx_buf, .count = 1 };

	if (buses[side].bus == NULL) {
		return -ENODEV; /* not in the devicetree */
	}
	return spi_transceive_dt(&buses[side], &tx_set, &rx_set);
}

/* Reads len registers; the first received byte is not data, so rx needs len + 1 bytes. */
static int read_regs(enum pad_side side, uint8_t reg, uint8_t *rx, size_t len)
{
	const uint8_t tx[1 + RESULT_BYTES] = { reg << 1 };

	return transfer(side, tx, rx, len + 1);
}

/* Toggles one row and measures how strongly four columns pick it up. */
static int measure(enum pad_side side, uint8_t row, const uint8_t sense[ADC_COUNT],
		   int32_t out[ADC_COUNT])
{
	uint8_t tx[2 + CONFIG_BYTES] = {
		(REG_CONFIG << 1) | 1, /* read control byte, with the write bit */
		REG_CONFIG << 1,       /* write control byte */
		0x10,                  /* 0x3A: steady 50% reference */
		0x04, 0x35, 0x35,      /* 0x3B..0x3D: documented timing */
		0, 0, 0, 0,            /* 0x3E..0x41: reference capacitors off */
		0x11, 0x00,            /* 0x42..0x43: highest gain, no offset */
	};
	uint8_t rx[sizeof(tx)];
	uint8_t results[1 + RESULT_BYTES];
	uint32_t sense_en = 0;
	uint32_t sel1 = BIT(row);
	uint32_t sel0 = 0;
	int64_t deadline;
	int err;

	for (int adc = 0; adc < ADC_COUNT; adc++) {
		sense_en |= BIT(sense[adc]);
		sel1 |= (adc & 2) ? BIT(sense[adc]) : 0;
		sel0 |= (adc & 1) ? BIT(sense[adc]) : 0;
	}
	sys_put_be32(sense_en, &tx[12]);
	sys_put_be32(sel1, &tx[16]);
	sys_put_be32(sel0, &tx[20]);
	tx[24] = AD_START | AD_ENABLE | AD_FORCE_ACTIVE | AD_256_SAMPLES;

	/*
	 * Clear any unread result first. Otherwise the chip answers with the previous measurement
	 * from then on, which puts a finger in the middle at the edges.
	 */
	err = read_regs(side, REG_RESULTS, results, RESULT_BYTES);
	if (err != 0) {
		return err;
	}
	err = transfer(side, tx, rx, sizeof(tx));
	if (err != 0) {
		return err;
	}

	/* Poll the status byte alone: reading a result register clears the results. */
	deadline = k_uptime_get() + MEASURE_TIMEOUT_MS;
	do {
		if (k_uptime_get() > deadline) {
			return -ETIMEDOUT;
		}
		err = read_regs(side, REG_ADCONTROL, rx, 1);
		if (err != 0) {
			return err;
		}
	} while (!(rx[1] & AD_RESULTS_UPDATED));

	err = read_regs(side, REG_RESULTS, results, RESULT_BYTES);
	if (err != 0) {
		return err;
	}
	for (int adc = 0; adc < ADC_COUNT; adc++) {
		out[adc] = (int16_t)sys_get_be16(&results[1 + 2 * adc]);
	}
	return 0;
}

/* Measures the rows from first to last that are not in `done` yet, about 1.5 ms each. */
static int scan(enum pad_side side, int first, int last, uint32_t *done,
		int32_t out[PAD_ROWS][PAD_COLS])
{
	for (int r = MAX(first, 0); r <= MIN(last, PAD_ROWS - 1); r++) {
		if (*done & BIT(r)) {
			continue;
		}
		for (int c = 0; c < PAD_COLS; c += ADC_COUNT) {
			int err = measure(side, rows[r], &cols[c], &out[r][c]);

			if (err != 0) {
				return err;
			}
		}
		*done |= BIT(r);
	}
	return 0;
}

int touchpad_init(enum pad_side side)
{
	int32_t reading[PAD_ROWS][PAD_COLS];
	int32_t sum[PAD_ROWS][PAD_COLS] = { 0 };
	uint8_t rx[2];
	int err;

	if (buses[side].bus == NULL || !spi_is_ready_dt(&buses[side])) {
		return -ENODEV;
	}
	err = read_regs(side, REG_VERSION, rx, 1);
	if (err != 0) {
		return err;
	}
	if ((rx[1] & 0x7F) != CHIP_ID) {
		return -ENXIO;
	}

	/* The chip stays powered when the XIAO restarts: let a measurement in progress finish. */
	k_msleep(MEASURE_TIMEOUT_MS);

	for (int i = 0; i < BASELINE_SCANS; i++) {
		uint32_t done = 0;

		err = scan(side, 0, PAD_ROWS - 1, &done, reading);
		if (err != 0) {
			return err;
		}
		for (int r = 0; r < PAD_ROWS; r++) {
			for (int c = 0; c < PAD_COLS; c++) {
				sum[r][c] += reading[r][c];
			}
		}
	}
	for (int r = 0; r < PAD_ROWS; r++) {
		for (int c = 0; c < PAD_COLS; c++) {
			pads[side].baseline[r][c] = sum[r][c] / BASELINE_SCANS * (int32_t)BIT(REST_SHIFT);
		}
	}
	return 0;
}

int touchpad_read(enum pad_side side, bool *touched, uint16_t *x, uint16_t *y)
{
	struct position *const position = &pads[side].position;
	int32_t reading[PAD_ROWS][PAD_COLS];
	int32_t drop[PAD_ROWS][PAD_COLS] = { 0 };
	uint32_t done = 0;
	uint32_t before;
	int64_t elapsed_ms;

	/* A finger only needs the two rows on either side of it. Without one, read them all. */
	do {
		const int first = position->touched ? position->row - 2 : 0;
		const int last = position->touched ? position->row + 2 : PAD_ROWS - 1;
		int err;

		before = done;
		err = scan(side, first, last, &done, reading);
		if (err != 0) {
			return err;
		}
		for (int r = 0; r < PAD_ROWS; r++) {
			for (int c = 0; c < PAD_COLS && (done & BIT(r)); c++) {
				drop[r][c] = pads[side].baseline[r][c] / (int32_t)BIT(REST_SHIFT) -
					     reading[r][c];
			}
		}
		*touched = done == before ? position->touched : position_find(position, drop, x, y);
	} while (done != before);

	elapsed_ms = k_uptime_delta(&pads[side].read_at); /* not inside MIN, which runs it twice */
	position_smooth(position, *touched, (int)MIN(elapsed_ms, INT_MAX), x, y);
	if (!*touched) {
		position_learn_rest(pads[side].baseline, drop);
	}
	return 0;
}

int touchpad_sleep(enum pad_side side)
{
	const uint8_t tx[] = { (REG_ADCONTROL << 1) | 1, REG_ADCONTROL << 1, 0 };
	uint8_t rx[sizeof(tx)];

	return transfer(side, tx, rx, sizeof(tx));
}
