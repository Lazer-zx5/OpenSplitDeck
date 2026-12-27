"""See the pad's pressure signal live and run a guided pressing test.

    python press.py          needs pad-press.uf2 on the XIAO and pyserial
    python press.py --test   check the calculation and the window with made-up data
"""
import collections
import statistics
import sys
import time
import tkinter as tk
from pathlib import Path

import serial
from serial.tools import list_ports

USB_ID = (0x2FE3, 0x0004)
FULL = 524288  # same as in main.c
LOG = Path(__file__).with_name("press-log.txt")
WIDTH, HEIGHT, SECONDS = 900, 360, 15
BACK, PANEL, TEXT, DIM, LINE = "#14171d", "#1e222b", "#eef0f4", "#8a92a0", "#55ff99"
ACTIVE = "#ffa040"
SKIP = 3  # seconds to react at the start of each step
REST = "Don't touch the pad"
STEPS = [(REST, 8), ("Press GENTLY with a plastic pen and hold", 8), (REST, 8),
         ("Press FIRMLY with the plastic pen and hold", 8), (REST, 8),
         ("Lay a FINGER on the pad, do not press", 8), (REST, 8)]
NAMES = {1: "Gentle press", 3: "Firm press", 5: "Finger, no press"}


def report(samples):
    """samples: one list of values per step. Each press is compared with the rest around it."""
    if any(len(s) < 10 for s in samples):
        return "Too few readings, please repeat"
    rest = statistics.mean(samples[0])
    noise = statistics.stdev(samples[0])
    middle = [statistics.median(s) for s in samples]
    lines = [f"At rest {rest:.3f} %, noise {noise:.4f}"]
    for i, name in NAMES.items():
        change = middle[i] - (middle[i - 1] + middle[i + 1]) / 2
        lines.append(f"{name}: {change:+.4f}, {abs(change) / max(noise, 1e-9):.0f} x noise")
    lines.append(f"Rest moved by {middle[-1] - middle[0]:+.4f} during the test")
    return "\n".join(lines)


class Window:
    def __init__(self, root, port, log):
        self.root, self.port, self.log = root, port, log
        self.pending = b""
        self.points = collections.deque()  # (time, share in %)
        self.stage, self.stage_at, self.samples = None, 0, []

        root.title("Pad pressure test")
        root.configure(bg=BACK, padx=24, pady=20)
        root.resizable(False, False)
        self.title = tk.Label(root, font=("Segoe UI", 20, "bold"), bg=BACK, fg=TEXT,
                              text="Press the pad with something plastic")
        self.title.pack(anchor="w")
        self.value = tk.Label(root, font=("Segoe UI", 14), bg=BACK, fg=DIM, text="Waiting")
        self.value.pack(anchor="w", pady=(4, 12))
        self.canvas = tk.Canvas(root, width=WIDTH, height=HEIGHT, bg=PANEL, highlightthickness=0)
        self.canvas.pack()
        self.line = self.canvas.create_line(0, 0, 0, 0, fill=LINE, width=2)
        self.scale = self.canvas.create_text(12, 12, anchor="nw", fill=DIM, font=("Segoe UI", 12))
        self.button = tk.Button(root, text="Start test", font=("Segoe UI", 14), command=self.begin)
        self.button.pack(anchor="w", pady=12)
        self.result = tk.Label(root, font=("Consolas", 13), bg=BACK, fg=TEXT, justify="left")
        self.result.pack(anchor="w")

    def begin(self):
        self.samples = [[] for _ in STEPS]
        self.result["text"] = ""
        self.button["state"] = "disabled"
        self.go(0)

    def go(self, stage):
        self.stage, self.stage_at = stage, time.monotonic()
        self.log.write(f"# {STEPS[stage][0]}\n")

    def stop(self, text):
        self.stage = None
        self.button["state"] = "normal"
        self.title["text"] = "Press the pad with something plastic"
        self.title["fg"] = TEXT
        self.result["text"] = text
        self.log.write("# " + text.replace("\n", "\n# ") + "\n")
        self.log.flush()

    def handle(self, text, now):
        """One line from the XIAO."""
        if text.startswith("!"):
            self.value["text"] = f"XIAO says: {text[1:]}"
            if self.stage is not None:
                self.stop(f"Stopped: {text[1:]}")
            return
        parts = text.split()
        if len(parts) != 2 or not all(p.isdigit() for p in parts):
            return
        ab, ba = (int(p) / FULL * 100 for p in parts)
        self.log.write(f"{now:.3f} {parts[0]} {parts[1]}\n")
        self.points.append((now, ba))  # A to B jumps about once a second, cause unknown
        self.value["text"] = f"Signal {ba:.3f} %   (other direction {ab:.3f} %)"
        if self.stage is not None and now - self.stage_at > SKIP:
            self.samples[self.stage].append(ba)

    def advance(self, now):
        if self.stage is None:
            return
        text, seconds = STEPS[self.stage]
        left = seconds - (now - self.stage_at)
        self.title["text"] = f"{text}  ({max(left, 0):.0f})"
        self.title["fg"] = TEXT if text == REST else ACTIVE
        if left > 0:
            return
        if self.stage + 1 < len(STEPS):
            self.go(self.stage + 1)
        else:
            self.stop(report(self.samples))

    def draw(self, now):
        while self.points and now - self.points[0][0] > SECONDS:
            self.points.popleft()
        if len(self.points) < 2:
            return
        values = [v for _, v in self.points]
        low, high = min(values), max(values)
        span = max(high - low, 0.02)  # so plain noise does not fill the window
        self.canvas.coords(self.line, *(c for t, v in self.points for c in (
            WIDTH - (now - t) / SECONDS * WIDTH, HEIGHT - 20 - (v - low) / span * (HEIGHT - 60))))
        self.canvas.itemconfigure(self.scale, text=f"{low:.3f} to {high:.3f} %")

    def step(self):
        *lines, self.pending = (self.pending + self.port.read(4096)).split(b"\n")
        now = time.monotonic()
        for line in lines:
            self.handle(line.decode(errors="replace").strip(), now)
        self.advance(now)
        self.draw(now)

    def run(self):
        try:
            self.step()
        except serial.SerialException:
            self.stop("Connection lost. Close this window and start again.")
            return
        self.root.after(20, self.run)


def self_test():
    import io
    rest, gentle, firm = [10.0, 10.01] * 10, [9.5] * 20, [8.0] * 20
    text = report([rest, gentle, rest, firm, rest, rest, rest])
    assert "Gentle press: -0.5050" in text and "Firm press: -2.0050" in text, text
    assert "Finger, no press: +0.0000" in text, text
    assert "Too few" in report([[]] + [rest] * 6)

    port = io.BytesIO(b"52429 52429\n104858 10485")
    root = tk.Tk()
    window = Window(root, port, io.StringIO())
    window.step()
    assert len(window.points) == 1 and abs(window.points[0][1] - 10) < 0.001
    window.port = io.BytesIO(b"8\n")  # the rest of a line cut in half
    window.step()
    assert abs(window.points[1][1] - 20) < 0.001
    window.begin()
    for _ in STEPS:
        window.samples[window.stage] = list(rest)
        window.stage_at -= 60
        window.step()
    assert window.stage is None and "At rest 10.005" in window.result["text"]
    window.begin()
    window.handle("!A (D0) touches ground", 0)
    assert window.stage is None and "Stopped" in window.result["text"]
    root.destroy()
    print("All checks passed")


def main():
    ports = [p.device for p in list_ports.comports() if (p.vid, p.pid) == USB_ID]
    if len(ports) != 1:
        raise SystemExit(f"Expected one XIAO running pad-press, found {ports or 'none'}")
    root = tk.Tk()
    with LOG.open("w", encoding="utf-8") as log:
        Window(root, serial.Serial(ports[0], 115200, timeout=0), log).run()
        root.mainloop()


if __name__ == "__main__":
    self_test() if "--test" in sys.argv else main()
