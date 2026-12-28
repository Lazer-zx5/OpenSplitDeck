"""Show the finger on the trackpad as a live dot, 0 to 1023 on each axis.

    python dot.py                       live dot
    python dot.py --corners             find the pad's directions first, from three corner touches
    python dot.py --test                check the maths, no hardware
    Add a file name to record the raw frames, for example frames.npy
"""
import sys
import tkinter as tk

import numpy as np

import scan

TOUCH = 800        # drop that counts as a finger: untouched wander is below 500, a finger over 1000
ORIENT = (True, True, True)  # right pad: x comes from rows, x reversed, y reversed. From --corners.
EDGES = 0.2, 6.7   # grid positions a fingertip reaches at the edges, measured
SIZE, PAD = 512, 20
CORNERS = ["TOP-LEFT", "TOP-RIGHT", "BOTTOM-LEFT"]


def finger(drop):
    """Finger position in grid units (column, row), or None. shortcut: one finger only."""
    row, col = np.unravel_index(drop.argmax(), drop.shape)
    if drop[row, col] < TOUCH:
        return None

    def centre(profile, peak):
        near = np.arange(max(0, peak - 2), min(len(profile), peak + 3))
        weight = profile[near].clip(0)
        return (weight * near).sum() / weight.sum()

    drop = drop.clip(0)  # a finger also raises far-away crossings
    return np.array([centre(drop[max(0, row - 1):row + 2].sum(0), col),
                     centre(drop[:, max(0, col - 1):col + 2].sum(1), row)])


def near_corner(pos):
    return bool((np.abs(pos - 3.5) > 2).all())


def is_new(pos, found):
    return all(np.abs(pos - other).max() > 3 for other in found)


def orientation(top_left, top_right, bottom_left):
    """Work out ORIENT from three corner touches, or None if they do not fit together."""
    right, down = top_right - top_left, bottom_left - top_left
    x, y = np.abs(right).argmax(), np.abs(down).argmax()
    if x == y or abs(right[x]) < 3 or abs(down[y]) < 3:
        return None
    return bool(x), bool(right[x] < 0), bool(down[y] < 0)


def to_pad(pos, orient):
    """Grid units to 0..1023, x to the right and y down."""
    swap, flip_x, flip_y = orient
    low, high = EDGES
    x, y = ((np.array(pos[::-1] if swap else pos) - low) / (high - low)).clip(0, 1) * 1023
    return round(1023 - x if flip_x else x), round(1023 - y if flip_y else y)


def run(pad, corners, save):
    root = tk.Tk()
    root.title("Trackpad")
    label = tk.Label(root, font=("Segoe UI", 16), text="Keep your hands off the pad...")
    label.pack(pady=8)
    canvas = tk.Canvas(root, width=SIZE + 2 * PAD, height=SIZE + 2 * PAD, bg="#111")
    canvas.pack()
    canvas.create_rectangle(PAD, PAD, PAD + SIZE, PAD + SIZE, outline="#666")
    root.attributes("-topmost", True)
    is_open = [True]
    root.protocol("WM_DELETE_WINDOW", lambda: is_open.clear())
    root.update()

    gain = scan.pick_gain(pad.scan)
    base = np.mean([pad.scan(gain) for _ in range(20)], axis=0)
    frames, held, found, orient, last = [base], [], [], ORIENT, None
    note = ""

    while is_open:
        if corners and len(found) < 3:
            name = CORNERS[len(found)]
            label["text"] = f"{note}\n{len(found) + 1} of 3: " + (
                f"touch the {name} corner" if not held else
                "keep holding..." if len(held) < 5 else "got it, now LIFT your finger")
            x, y = PAD + SIZE * ("RIGHT" in name), PAD + SIZE * ("BOTTOM" in name)
            canvas.delete("target")
            canvas.create_oval(x - 70, y - 70, x + 70, y + 70, tags="target",
                               fill="#fd5" if not held else "#5f9", outline="")
        elif not held:
            label["text"] = "Move your finger on the pad"
        frame = pad.scan(gain)
        frames.append(frame)
        pos = finger(base - frame)
        if pos is None:
            base = base + 0.05 * (frame - base)  # follow slow drift while untouched
            if held and corners and len(found) < 3 and len(held) >= 5:
                spot = np.median(held, axis=0)
                if not near_corner(spot):
                    note = "That was not close enough to a corner"
                elif not is_new(spot, found):
                    note = "Same corner as before, go to the marked one"
                else:
                    note = f"{CORNERS[len(found)]} saved"
                    found.append(spot)
                print(note, spot.round(2), flush=True)
                if len(found) == 3:
                    orient = orientation(*found) or orient
                    if orientation(*found) is None:
                        note = "Those corners do not fit together, starting again"
                        print(note, flush=True)
                        found = []
                    else:
                        canvas.delete("target")
                        print("ORIENT =", orient, flush=True)
            if held and save:
                np.save(save, frames)
            held, last = [], None
            canvas.delete("dot")
        else:
            if not held:
                canvas.delete("trail")
            held.append(pos)
            if not corners or len(found) == 3:
                x, y = to_pad(pos, orient)
                label["text"] = f"x {x}   y {y}"
                point = PAD + x / 1023 * SIZE, PAD + y / 1023 * SIZE
                if last:
                    canvas.create_line(*last, *point, fill="#2a7", width=2, tags="trail")
                last = point
                canvas.delete("dot")
                canvas.create_oval(point[0] - 10, point[1] - 10, point[0] + 10, point[1] + 10,
                                   fill="#5f9", outline="", tags="dot")
        root.update()
    root.destroy()


def self_test():
    assert finger(np.full((8, 8), 300)) is None
    rows, cols = np.mgrid[0:8, 0:8]
    for col, row in [(3, 4), (2.5, 5.2), (0, 0), (7, 7), (6.6, 0.4)]:
        drop = 2500 * np.exp(-((cols - col) ** 2 + (rows - row) ** 2) / 1.5) - 200
        assert np.abs(finger(drop) - (col, row)).max() < 0.4, (col, row, finger(drop))
    # Every way the pad can be turned or mirrored must put the corners in the right place
    for swap in (False, True):
        for flip_x in (False, True):
            for flip_y in (False, True):
                def grid(x, y):
                    x, y = 7 - x if flip_x else x, 7 - y if flip_y else y
                    return np.array([y, x] if swap else [x, y])
                orient = orientation(grid(0, 0), grid(7, 0), grid(0, 7))
                assert orient == (swap, flip_x, flip_y)
                assert to_pad(grid(7, 0), orient) == (1023, 0)
                assert to_pad(grid(0, 7), orient) == (0, 1023)
    assert near_corner(np.array([0.9, 6.2])) and not near_corner(np.array([4.07, 3.75]))
    assert not near_corner(np.array([0, 3]))
    assert is_new(np.array([0.9, 0.8]), [np.array([6.1, 1.5])])
    assert not is_new(np.array([6.3, 1.2]), [np.array([6.1, 1.5])])
    assert orientation(np.zeros(2), np.array([6, 0]), np.array([6, 1])) is None
    print("All checks passed")


if __name__ == "__main__":
    args = sys.argv[1:]
    if "--test" in args:
        self_test()
    else:
        files = [a for a in args if not a.startswith("--")]
        run(scan.open_pad(), "--corners" in args, files[0] if files else None)
