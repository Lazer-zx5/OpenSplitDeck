/*
 * USB-to-SPI bridge for exploring the Steam Deck trackpad's Cirque 1CA037 from a PC.
 *
 * One request per line, one reply per line:
 *   <hex>    send these bytes, reply with the bytes received
 *   m<hex>   same, then wait for the measurement and reply with the 4 results (0x51..0x58)
 * Errors reply with "!" and a reason. Registers and protocol: Cirque IC-DS-110811.
 */
#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/console/console.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#define REG_ADCONTROL     0x50
#define AD_RESULTS_UPDATED BIT(6)
#define RESULT_BYTES      8
#define MAX_BYTES         32
#define MEASURE_TIMEOUT_MS 50

static const struct spi_dt_spec pad =
	SPI_DT_SPEC_GET(DT_NODELABEL(pad), SPI_WORD_SET(8) | SPI_TRANSFER_MSB, 2);

static int transfer(const uint8_t *tx, uint8_t *rx, size_t len)
{
	const struct spi_buf tx_buf = { .buf = (void *)tx, .len = len };
	const struct spi_buf rx_buf = { .buf = rx, .len = len };
	const struct spi_buf_set tx_set = { .buffers = &tx_buf, .count = 1 };
	const struct spi_buf_set rx_set = { .buffers = &rx_buf, .count = 1 };

	return spi_transceive_dt(&pad, &tx_set, &rx_set);
}

static int wait_results(uint8_t results[RESULT_BYTES])
{
	const int64_t deadline = k_uptime_get() + MEASURE_TIMEOUT_MS;
	uint8_t tx[1 + RESULT_BYTES] = { REG_ADCONTROL << 1 };
	uint8_t rx[1 + RESULT_BYTES];
	int err;

	/* Poll the status byte alone: reading a result register clears the results. */
	do {
		err = transfer(tx, rx, 2);
		if (err != 0) {
			return err;
		}
		if (rx[1] & AD_RESULTS_UPDATED) {
			tx[0] = (REG_ADCONTROL + 1) << 1;
			err = transfer(tx, rx, sizeof(tx));
			memcpy(results, &rx[1], RESULT_BYTES);
			return err;
		}
	} while (k_uptime_get() < deadline);

	return -ETIMEDOUT;
}

/* Returns the length without the line ending, or -1 if the line was too long. */
static int read_line(char *line, size_t size)
{
	size_t len = 0;

	while (true) {
		int c = console_getchar();

		if (c == '\n') {
			break;
		}
		if (c < 0 || c == '\r') {
			continue;
		}
		if (len < size) {
			line[len] = (char)c;
		}
		len++;
	}
	return len <= size ? (int)len : -1;
}

static void handle(const char *line, size_t len)
{
	const bool measure = len > 0 && line[0] == 'm';
	uint8_t tx[MAX_BYTES];
	uint8_t rx[MAX_BYTES];
	size_t count;
	int err;

	if (measure) {
		line++;
		len--;
	}
	count = (len % 2 == 0) ? hex2bin(line, len, tx, sizeof(tx)) : 0;
	if (count == 0) {
		printk("!bad request\n");
		return;
	}

	err = transfer(tx, rx, count);
	if (err == 0 && measure) {
		count = RESULT_BYTES;
		err = wait_results(rx);
	}
	if (err != 0) {
		printk("!error %d\n", err);
		return;
	}
	for (size_t i = 0; i < count; i++) {
		printk("%02x", rx[i]);
	}
	printk("\n");
}

int main(void)
{
	char line[1 + 2 * MAX_BYTES];

	console_init();

	while (true) {
		int len = read_line(line, sizeof(line));

		if (!spi_is_ready_dt(&pad)) {
			printk("!SPI did not start\n");
		} else if (len < 0) {
			printk("!line too long\n");
		} else {
			handle(line, len);
		}
	}
}
