"""Feel and see the trackpad: set the vibration and watch the touch live.

    python demo.py          needs pad-demo.uf2 on the XIAO and pyserial
    python demo.py --test   check this window against a simulated XIAO
"""
import collections
import sys
import time
import tkinter as tk

import serial
from serial.tools import list_ports

USB_ID = (0x2FE3, 0x0004)
SIZE, EDGE, PAD_MAX = 520, 24, 1023
MODES = [("Buzz while touching", "b"), ("Ticks while sliding", "t"), ("Off", "o")]
BACK, PANEL, TEXT, DIM = "#14171d", "#1e222b", "#eef0f4", "#8a92a0"
CALM, ACTIVE = "#55ff99", "#ffa040"


class Demo:
    def __init__(self, root, port):
        self.root, self.port = root, port
        self.pending = b""
        self.confirmed = None  # settings the XIAO last answered with
        self.sent_at = 0
        self.trail = collections.deque(maxlen=60)
        self.vibrated_at = 0

        root.title("Trackpad haptic demo")
        root.configure(bg=BACK)
        root.resizable(False, False)
        side = SIZE + 2 * EDGE
        self.canvas = tk.Canvas(root, width=side, height=side, bg=BACK, highlightthickness=0)
        self.canvas.pack(side="left")
        self.canvas.create_rectangle(EDGE, EDGE, EDGE + SIZE, EDGE + SIZE, fill=PANEL,
                                     outline="#444b58", width=2)
        self.line = self.canvas.create_line(0, 0, 0, 0, fill="#2a9d6a", width=4, smooth=True,
                                            capstyle="round", state="hidden")
        self.ring = self.canvas.create_oval(0, 0, 0, 0, outline=ACTIVE, width=4, state="hidden")
        self.dot = self.canvas.create_oval(0, 0, 0, 0, outline="", state="hidden")

        panel = tk.Frame(root, bg=BACK, padx=24, pady=EDGE)
        panel.pack(side="left", fill="y")
        self.mode = tk.StringVar(value="b")
        self.hz = tk.IntVar(value=160)
        self.strength = tk.IntVar(value=50)
        self.heading(panel, "Vibration")
        for text, value in MODES:
            tk.Radiobutton(panel, text=text, value=value, variable=self.mode, font=("Segoe UI", 12),
                           bg=BACK, fg=TEXT, selectcolor=PANEL, activebackground=BACK,
                           activeforeground=TEXT).pack(anchor="w")
        self.slider(panel, "Frequency (Hz)", self.hz, 40, 400)
        self.slider(panel, "Strength (%)", self.strength, 0, 100)
        self.state = tk.Label(panel, font=("Segoe UI", 12), bg=BACK, fg=DIM, justify="left",
                              anchor="w", width=30)
        self.state.pack(anchor="w", pady=(28, 0))
        root.protocol("WM_DELETE_WINDOW", self.close)

    @staticmethod
    def heading(panel, text):
        tk.Label(panel, text=text, font=("Segoe UI", 14, "bold"), bg=BACK, fg=TEXT).pack(
            anchor="w", pady=(18, 2))

    def slider(self, panel, text, variable, low, high):
        self.heading(panel, text)
        tk.Scale(panel, from_=low, to=high, variable=variable, orient="horizontal", length=280,
                 font=("Segoe UI", 12), bg=BACK, fg=TEXT, troughcolor=PANEL, highlightthickness=0,
                 activebackground=ACTIVE).pack(anchor="w")

    def wanted(self):
        return f"{self.mode.get()} {self.hz.get()} {self.strength.get()}"

    def handle(self, text):
        """One line from the XIAO."""
        parts = text.split()
        if text.startswith("set "):
            self.confirmed = text[4:]
        elif text.startswith("!"):
            self.state["text"] = f"XIAO says: {text[1:]}"
        elif text == "-":
            self.trail.clear()
            self.state["text"] = "Not touched"
        elif len(parts) >= 2 and parts[0].isdigit() and parts[1].isdigit():
            self.trail.append((int(parts[0]), int(parts[1])))
            if parts[2:] == ["*"]:
                self.vibrated_at = time.monotonic()
            self.state["text"] = f"Touching at {parts[0]}, {parts[1]}"

    def draw(self):
        items = (self.line, self.ring, self.dot)
        if not self.trail:
            for item in items:
                self.canvas.itemconfigure(item, state="hidden")
            return
        points = [EDGE + v / PAD_MAX * SIZE for point in self.trail for v in point]
        x, y = points[-2:]
        vibrating = time.monotonic() - self.vibrated_at < 0.08  # long enough to see a tick
        self.canvas.coords(self.line, *(points if len(points) > 2 else points * 2))
        self.canvas.coords(self.ring, x - 24, y - 24, x + 24, y + 24)
        self.canvas.coords(self.dot, x - 13, y - 13, x + 13, y + 13)
        self.canvas.itemconfigure(self.line, state="normal")
        self.canvas.itemconfigure(self.ring, state="normal" if vibrating else "hidden")
        self.canvas.itemconfigure(self.dot, state="normal", fill=ACTIVE if vibrating else CALM)

    def step(self):
        *lines, self.pending = (self.pending + self.port.read(4096)).split(b"\n")
        for line in lines:
            self.handle(line.decode(errors="replace").strip())
        # Repeat until the XIAO confirms
        if self.confirmed != self.wanted() and time.monotonic() - self.sent_at > 0.1:
            self.port.write(f"{self.wanted()}\n".encode())
            self.sent_at = time.monotonic()
        self.draw()

    def run(self):
        try:
            self.step()
        except serial.SerialException:
            self.trail.clear()
            self.draw()
            self.state["text"] = "Connection lost.\nClose this window and start again."
            return
        self.root.after(10, self.run)

    def close(self):
        try:
            self.port.write(b"\no 160 0\n")  # no vibration without the window
            self.port.flush()
        except serial.SerialException:
            pass
        self.root.destroy()


class FakePort:
    """Answers settings like the XIAO and plays back given lines."""

    def __init__(self):
        self.out, self.got = b"", []

    def write(self, data):
        self.got.append(data)
        self.out += b"set " + data

    def read(self, _):
        data, self.out = self.out, b""
        return data

    def flush(self):
        pass


def self_test():
    port = FakePort()
    root = tk.Tk()
    demo = Demo(root, port)
    demo.step()
    demo.step()
    assert port.got == [b"b 160 50\n"] and demo.confirmed == "b 160 50"
    demo.hz.set(90)
    demo.sent_at = 0
    demo.step()
    assert port.got[-1] == b"b 90 50\n"
    port.out = b"~\n100 200\n110 2"  # split in the middle of a line
    demo.step()
    assert list(demo.trail) == [(100, 200)] and not demo.vibrated_at
    port.out = b"10 *\n"
    demo.step()
    assert demo.trail[-1] == (110, 210) and demo.vibrated_at
    assert demo.canvas.itemcget(demo.ring, "state") == "normal"
    port.out = b"-\n"
    demo.step()
    assert demo.canvas.itemcget(demo.dot, "state") == "hidden"
    demo.close()
    assert port.got[-1].endswith(b"o 160 0\n")
    print("All checks passed")


def main():
    ports = [p.device for p in list_ports.comports() if (p.vid, p.pid) == USB_ID]
    if len(ports) != 1:
        raise SystemExit(f"Expected one XIAO running pad-demo, found {ports or 'none'}")
    root = tk.Tk()
    Demo(root, serial.Serial(ports[0], 115200, timeout=0, write_timeout=1)).run()
    root.mainloop()


if __name__ == "__main__":
    self_test() if "--test" in sys.argv else main()
