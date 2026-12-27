/*
 * Prints the finger position on the right Steam Deck trackpad over USB, one line per scan:
 * "x y" while touched, "-" while not, "!" and a reason on errors. view.py draws it.
 */
#include "touchpad.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

int main(void)
{
	int err;

	while (true) {
		err = touchpad_init(PAD_RIGHT);
		while (err == 0) {
			bool touched;
			uint16_t x;
			uint16_t y;

			err = touchpad_read(PAD_RIGHT, &touched, &x, &y);
			if (err != 0) {
				break;
			}
			if (touched) {
				printk("%u %u\n", x, y);
			} else {
				printk("-\n");
			}
		}
		printk("!pad error %d, retrying\n", err);
		k_msleep(500);
	}
}
