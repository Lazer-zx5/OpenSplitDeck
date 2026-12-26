/*
 * Does the Steam Deck trackpad's Cirque 1CA037 answer over SPI?
 * Read-only. Registers and protocol: Cirque IC-DS-110811, sections 4.4 and 5.4.
 */
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/sys/printk.h>

#define REG_COUNT   7    /* 0x00..0x06 */
#define REG_VERSION 0x05
#define VERSION_ID  0x5A /* bits 6:0; bit 7 is a clock status flag */
#define READS       100

static const struct spi_dt_spec pad =
	SPI_DT_SPEC_GET(DT_NODELABEL(pad), SPI_WORD_SET(8) | SPI_TRANSFER_MSB, 2);

/* First byte is address << 1 with bit 0 clear for read; data follows, address auto-increments. */
static int read_regs(uint8_t regs[REG_COUNT])
{
	uint8_t tx[1 + REG_COUNT] = { 0x00 << 1 };
	uint8_t rx[1 + REG_COUNT];
	const struct spi_buf tx_buf = { .buf = tx, .len = sizeof(tx) };
	const struct spi_buf rx_buf = { .buf = rx, .len = sizeof(rx) };
	const struct spi_buf_set tx_set = { .buffers = &tx_buf, .count = 1 };
	const struct spi_buf_set rx_set = { .buffers = &rx_buf, .count = 1 };
	int err = spi_transceive_dt(&pad, &tx_set, &rx_set);

	if (err == 0) {
		memcpy(regs, &rx[1], REG_COUNT);
	}
	return err;
}

static bool all_equal(const uint8_t regs[REG_COUNT], uint8_t value)
{
	for (int i = 0; i < REG_COUNT; i++) {
		if (regs[i] != value) {
			return false;
		}
	}
	return true;
}

int main(void)
{
	uint8_t regs[REG_COUNT];

	if (!spi_is_ready_dt(&pad)) {
		while (true) {
			printk("XIAO problem: SPI did not start\n");
			k_msleep(1000);
		}
	}

	while (true) {
		int good = 0;
		int err = 0;

		/* Also covers the 2 ms the chip needs after power-up. */
		k_msleep(1000);

		for (int i = 0; i < READS && err == 0; i++) {
			err = read_regs(regs);
			if (err == 0 && (regs[REG_VERSION] & 0x7F) == VERSION_ID) {
				good++;
			}
		}
		if (err != 0) {
			printk("XIAO problem: SPI error %d\n", err);
			continue;
		}

		printk("regs 00-06:");
		for (int i = 0; i < REG_COUNT; i++) {
			printk(" %02X", regs[i]);
		}
		printk(" | %d/%d good | ", good, READS);

		if (good == READS) {
			printk("PASS: the pad chip answers\n");
		} else if (good > 0) {
			printk("UNSTABLE: it answers sometimes, check for a loose wire\n");
		} else if (all_equal(regs, 0xFF)) {
			printk("NO ANSWER: nothing is driving MISO\n");
		} else if (all_equal(regs, 0x00)) {
			printk("NO ANSWER: MISO is held low, check pad power and shorts\n");
		} else {
			printk("WRONG ANSWER: check clock, MOSI and MISO wires\n");
		}
	}
}
