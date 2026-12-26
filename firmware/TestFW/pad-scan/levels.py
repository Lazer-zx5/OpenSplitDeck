"""Record how strongly the pad reacts to hovering, light and normal touches, to set touch limits.

    python levels.py levels.npz    needs pad-scan.uf2 on the XIAO, pyserial and numpy
"""
import sys
import time

import numpy as np

from scan import GAINS, open_pad

STEPS = [
    ("away", 4, "Keep both hands away from the pad."),
    ("hover", 12, "Hover one finger about 1 mm above the pad, moving slowly around. Do NOT touch."),
    ("light", 12, "Touch as lightly as you can, moving slowly around the whole pad."),
    ("normal", 12, "Touch normally, moving around the whole pad including edges and corners."),
    ("slow", 20, "Lower a finger very slowly until it touches, hold, lift. Repeat until it stops."),
]


def record(pad, ask=input):
    frames = {}
    for number, (name, seconds, text) in enumerate(STEPS, 1):
        ask(f"\n{number}/{len(STEPS)}  {text}\n     Get ready, then press Enter ({seconds} s): ")
        time.sleep(0.5)
        end = time.monotonic() + seconds
        frames[name] = []
        while time.monotonic() < end:
            frames[name].append(pad.scan(GAINS[0]))
        print("     Stop.", flush=True)
    return frames


def report(frames):
    rest = np.median(frames["away"], axis=0)
    print("\nStrongest reaction per reading:   weak 5%   middle   strong 5%")
    for name, seen in frames.items():
        peak = (rest - np.array(seen)).max(axis=(1, 2))
        print(f"{name:>30}: " + "".join(f"{v:9.0f}" for v in np.percentile(peak, [5, 50, 95])))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    recorded = record(open_pad())
    np.savez(sys.argv[1], **recorded)
    report(recorded)
    print("\nDone, saved.")
