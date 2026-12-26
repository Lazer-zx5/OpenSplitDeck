"""Show the trackpad's touch grid live.

    python scan.py [frames.npy]   measure untouched, then show changes for 2 minutes
    python scan.py --test         check this script against a simulated chip, no hardware

Needs pad-scan.uf2 on the XIAO, plus pyserial and numpy. Chip reference: Cirque IC-DS-110811.
"""
import sys
import time

import numpy as np

# Right pad, found by measuring every line against every other. Neighbours couple most, which
# gives the order. Lines 0-3 couple to each other but not to the columns, purpose unknown; the other 12 look unconnected.
ROWS = [4, 5, 6, 7, 8, 9, 10, 16]
COLS = [21, 22, 23, 27, 28, 29, 30, 31]
USB_ID = (0x2FE3, 0x0004)
FULL_SCALE = 20000  # keep readings below this so a touch cannot overflow 16 bits

# Register block 0x3A..0x50, written in one go. Fixed values follow sections 6.5.7 to 6.5.11.
FIRST_REG = 0x3A
MUTUAL = 0x10                      # ADTestConfig: steady 50% reference
START = 0x80 | 0x10 | 0x04 | 0x02  # start, ADC on, stay active, 256 samples

# Reads the results away. An unread result makes every later answer one measurement late.
CLEAR = "a2" + "00" * 8

# (ADOffset, ADGain) from most to least sensitive: feedback clocks, then extra feedback current
GAINS = [(0x00, 0x10 | n) for n in (1, 2, 4, 8, 15)] + [(0x00, 0x9F), (0x80, 0x9F)]


def request(gain, sense, drive):
    """Build a measurement. sense: up to 4 lines, one per ADC. drive: the line that toggles."""
    sense_en = sel1 = sel0 = 0
    for adc, line in enumerate(sense):
        sense_en |= 1 << line
        sel1 |= (adc >> 1) << line
        sel0 |= (adc & 1) << line
    sel1 |= 1 << drive
    offset, adgain = gain
    regs = bytes([MUTUAL, 0x04, 0x35, 0x35, 0, 0, 0, 0, adgain, offset])
    for word in (sense_en, sel1, sel0):
        regs += word.to_bytes(4, "big")
    regs += bytes([START])
    # Read-control byte with the write bit set, then the write-control byte
    return "m" + (bytes([FIRST_REG << 1 | 1, FIRST_REG << 1]) + regs).hex()


class Pad:
    def __init__(self, port):
        self.port = port

    def ask(self, text):
        self.port.write((text + "\n").encode())
        reply = self.port.readline().decode(errors="replace").strip()
        if not reply or reply.startswith("!"):
            raise RuntimeError(f"XIAO replied {reply!r} to {text!r}")
        return bytes.fromhex(reply)

    def check(self):
        version = self.ask("0a00")[1] & 0x7F
        if version != 0x5A:
            raise RuntimeError(f"Pad chip ID is {version:02X}, expected 5A. Check the wiring.")

    def measure(self, *args):
        self.ask(CLEAR)
        return np.frombuffer(self.ask(request(*args)), dtype=">i2").astype(int)

    def scan(self, gain):
        """[row][column]: how strongly each column picks up each row."""
        return np.array([np.concatenate([self.measure(gain, COLS[i:i + 4], row)
                                         for i in range(0, len(COLS), 4)]) for row in ROWS])


def pick_gain(scan):
    """Most sensitive setting that leaves headroom."""
    for gain in GAINS:
        if np.abs(scan(gain)).max() < FULL_SCALE:
            return gain
    print("Warning: readings are near the limit even at the lowest sensitivity")
    return GAINS[-1]


def draw(change, limit):
    out = ["\x1b[H\x1b[J  Change from untouched. Highlighted = touch.\n",
           "row\\col" + "".join(f"{c:7d}" for c in COLS)]
    for row, values, limits in zip(ROWS, change, limit):
        out.append(f"{row:7d}" + "".join(
            f"\x1b[30;42m{v:7.0f}\x1b[0m" if abs(v) > lim else f"{v:7.0f}"
            for v, lim in zip(values, limits)))
    print("\n".join(out), flush=True)


def live(pad, save=None, seconds=120):
    print("Keep your hands off the pad...", flush=True)
    gain = pick_gain(pad.scan)
    rest = np.array([pad.scan(gain) for _ in range(30)])
    base = rest.mean(0)
    limit = np.maximum(8 * rest.std(0), 100)
    frames = [base]
    end = time.monotonic() + seconds
    try:
        while (left := end - time.monotonic()) > 0:
            frames.append(pad.scan(gain))
            draw(frames[-1] - base, limit)
            print(f"\n  Touch the pad now. {left:.0f} s left, Ctrl+C to stop.", flush=True)
    except KeyboardInterrupt:
        pass
    if save:
        np.save(save, frames)  # the first frame is the untouched average
    draw(max((f - base for f in frames), key=lambda c: np.abs(c).max()), limit)
    print(f"\n  Finished: {len(frames) - 1} frames. Above is the strongest touch seen.")


def open_pad():
    import serial
    from serial.tools import list_ports
    ports = [p.device for p in list_ports.comports() if (p.vid, p.pid) == USB_ID]
    if len(ports) != 1:
        raise SystemExit(f"Expected one XIAO running pad-scan, found {ports or 'none'}")
    port = serial.Serial(ports[0], 115200, timeout=1)
    port.write(b"0a00\n")  # the XIAO's startup message may only arrive with the first reply
    time.sleep(0.3)
    port.reset_input_buffer()
    pad = Pad(port)
    pad.check()
    return pad


class FakeChip:
    """Decodes requests with the spec's Table 22, independently of request()."""

    def __init__(self):
        self.touched = set()
        self.unread = ["0000" * 4]  # left over from before the script started

    def write(self, data):
        text = data.decode().strip()
        raw = bytes.fromhex(text.lstrip("m"))
        if text == "0a00":
            self.reply = "005a"
            return
        if text == CLEAR:
            self.unread.clear()
            self.reply = "00" * 9
            return
        assert text[0] == "m" and raw[0] == 0x3A * 2 + 1 and raw[1] == 0x3A * 2 and len(raw) == 25
        reg = dict(zip(range(0x3A, 0x51), raw[2:]))
        assert reg[0x50] & 0x90 == 0x90 and reg[0x3C] & 0x0F and not reg[0x3A] & 1
        bit = lambda top, n: reg[top - n // 8] >> (n % 8) & 1
        out = [0, 0, 0, 0]
        toggling = [n for n in range(32) if not bit(0x47, n) and bit(0x4B, n)]
        for n in range(32):
            if bit(0x47, n):
                adc = bit(0x4B, n) * 2 + bit(0x4F, n)
                assert reg[0x3A] == 0x10
                out[adc] += sum(100 * d + n for d in toggling) - 500 * (n in self.touched)
        self.unread.append(b"".join(v.to_bytes(2, "big", signed=True) for v in out).hex())
        self.reply = self.unread.pop(0)

    def readline(self):
        return (self.reply + "\n").encode()


def self_test():
    chip = FakeChip()
    pad = Pad(chip)
    pad.check()
    want = np.add.outer(100 * np.array(ROWS), COLS)
    assert (pad.scan(GAINS[0]) == want).all()
    chip.touched = {23}
    assert ((pad.scan(GAINS[0]) - want) == [-500 * (c == 23) for c in COLS]).all()
    assert pick_gain(lambda g: np.array([30000 // (g[1] & 15)])) == GAINS[1]
    print("All checks passed")


if __name__ == "__main__":
    if "--test" in sys.argv:
        self_test()
    else:
        live(open_pad(), *sys.argv[1:2])
