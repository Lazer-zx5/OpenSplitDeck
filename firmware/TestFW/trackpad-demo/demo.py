"""See and feel the whole trackpad: touch, pressure, click, haptics and the cursor.

    python demo.py          needs trackpad-demo.uf2 on the XIAO and pyserial
    python demo.py --log    also writes every line to demo-log.txt
    python demo.py --test   check this window against a simulated XIAO
"""
import collections
import math
import sys
import time
import tkinter as tk

import serial
from serial.tools import list_ports

USB_ID = (0x2FE3, 0x0004)
SIZE, EDGE, FULL = 480, 24, 32767
SCREEN, SCALE = (1920, 1080), 0.2
BAR = 384
BACK, PANEL, TEXT, DIM = "#14171d", "#1e222b", "#eef0f4", "#8a92a0"
CALM, CLICKED, BUZZ = "#55ff99", "#4db3ff", "#ffa040"
PLAY = 0.08  # the firmware's play around the click pressure
# Haptic reports in the format Steam uses, for the right pad
REPORTS = [("Tick", "82 01 01 00"), ("Click", "82 01 02 00"),
           ("Tone", "83 01 00 a0 00 f4 01 00 00 00"),
           ("Sweep", "84 01 00 e8 03 3c 00 90 01")]
# 1.5 s of rising notes as 8 bit samples, 4000 a second, to stream like Steam does
SOUND = bytes(round(100 * math.sin(2 * math.pi * (160 + 40 * (i // 1000)) * i / 4000)) & 0xFF
              for i in range(6000))
PIECE = 60  # samples per report


class Demo:
    def __init__(self, root, port, log=None):
        self.root, self.port, self.log = root, port, log
        self.pending = b""
        self.confirmed = None  # settings the XIAO last answered with
        self.sent_at = 0
        self.trail = collections.deque(maxlen=60)
        self.pointer = [SCREEN[0] / 2, SCREEN[1] / 2]
        self.pressure, self.touched, self.clicked = 0, False, False
        self.clicks, self.buzzed_at = 0, 0
        self.times = collections.deque(maxlen=50)

        root.title("Trackpad demo")
        root.configure(bg=BACK)
        root.resizable(False, False)
        side = SIZE + 2 * EDGE
        self.pad = tk.Canvas(root, width=side, height=side, bg=BACK, highlightthickness=0)
        self.pad.pack(side="left", anchor="n")
        self.frame = self.pad.create_rectangle(EDGE, EDGE, EDGE + SIZE, EDGE + SIZE, fill=PANEL,
                                               outline="#444b58", width=3)
        self.line = self.pad.create_line(0, 0, 0, 0, fill="#2a9d6a", width=4, smooth=True,
                                         capstyle="round", state="hidden")
        self.ring = self.pad.create_oval(0, 0, 0, 0, outline=BUZZ, width=4, state="hidden")
        self.dot = self.pad.create_oval(0, 0, 0, 0, outline="", state="hidden")

        panel = tk.Frame(root, bg=BACK, padx=12, pady=EDGE)
        panel.pack(side="left", fill="y")
        self.heading(panel, "Pressure", first=True)
        self.bar = tk.Canvas(panel, width=BAR, height=28, bg=PANEL, highlightthickness=0)
        self.bar.pack(anchor="w")
        self.fill = self.bar.create_rectangle(0, 0, 0, 28, fill=CALM, outline="")
        self.marks = [self.bar.create_line(0, 0, 0, 28, fill=TEXT, width=2, dash=dash)
                      for dash in ((), (3, 3))]
        self.heading(panel, "Cursor, as without Steam")
        width, height = (int(v * SCALE) for v in SCREEN)
        self.screen = tk.Canvas(panel, width=width, height=height, bg=PANEL, highlightthickness=0)
        self.screen.pack(anchor="w")
        self.arrow = self.screen.create_polygon(0, 0, 0, 0, 0, 0, fill=TEXT)

        self.click = tk.IntVar(value=40)
        self.travel = tk.IntVar(value=5500)
        self.volume = tk.IntVar(value=-3)
        self.full = tk.IntVar(value=480)
        self.local = tk.IntVar(value=1)
        self.turns = tk.IntVar(value=0)
        self.slider(panel, "Click pressure (%)", self.click, 0, 100)
        self.slider(panel, "Travel per tick", self.travel, 1500, 15000, 500)
        self.slider(panel, "Haptic volume (dB)", self.volume, -24, 6)
        self.slider(panel, "Full press (raise it if a click is too easy)", self.full, 50, 2000, 10)
        self.finger = tk.IntVar(value=1)
        for text, variable in (("The pad's own ticks and clicks", self.local),
                               ("Pressure needs a finger (turn off with nothing on the pad)",
                                self.finger)):
            tk.Checkbutton(panel, text=text, variable=variable, font=("Segoe UI", 11), bg=BACK,
                           fg=TEXT, selectcolor=PANEL, activebackground=BACK,
                           activeforeground=TEXT).pack(anchor="w", pady=(4, 0))
        row = tk.Frame(panel, bg=BACK)
        row.pack(anchor="w", pady=(8, 0))
        tk.Label(row, text="Play as Steam:", font=("Segoe UI", 11), bg=BACK, fg=TEXT).pack(
            side="left")
        for text, report in REPORTS:
            tk.Button(row, text=text, font=("Segoe UI", 11), bg=PANEL, fg=TEXT, relief="flat",
                      activebackground=BUZZ, padx=10,
                      command=lambda r=report: self.port.write(f"r {r}\n".encode())).pack(
                side="left", padx=(8, 0))
        row = tk.Frame(panel, bg=BACK)
        row.pack(anchor="w", pady=(8, 0))
        self.script = tk.IntVar(value=1)
        tk.Label(row, text="Steam script", font=("Segoe UI", 11), bg=BACK, fg=TEXT).pack(
            side="left")
        tk.Spinbox(row, from_=1, to=16, width=3, textvariable=self.script, state="readonly",
                   font=("Segoe UI", 11)).pack(side="left", padx=(8, 0))
        for text, command in (("Play", self.play_script), ("Streamed sound", self.play_sound)):
            tk.Button(row, text=text, font=("Segoe UI", 11), bg=PANEL, fg=TEXT, relief="flat",
                      activebackground=BUZZ, padx=10, command=command).pack(
                side="left", padx=(8, 0))
        self.sound_at, self.sound_sent = 0, len(SOUND)
        self.state = tk.Label(root, font=("Segoe UI", 12), bg=BACK, fg=DIM, justify="left",
                              anchor="nw")
        self.state.place(x=EDGE, y=side)
        self.turn_button = tk.Button(root, font=("Segoe UI", 12), bg=PANEL, fg=TEXT, relief="flat",
                                     activebackground=BUZZ, padx=14, pady=6, command=self.turn)
        self.turn_button.place(x=EDGE, y=side + 70)
        self.turn(0)

    def play_script(self):
        self.port.write(f"r 85 1 {self.script.get():x} 0\n".encode())

    def play_sound(self):
        self.port.write(b"r 86 2 5 5\n")
        self.sound_at, self.sound_sent = time.monotonic(), 0

    def stream(self):
        """Sends the sound as fast as it plays, 40 ms ahead."""
        due = (time.monotonic() - self.sound_at + 0.04) * 4000
        while self.sound_sent < min(due, len(SOUND)):
            piece = SOUND[self.sound_sent:self.sound_sent + PIECE]
            self.port.write(f"r 89 {len(piece):x} 5 {piece.hex(' ')}\n".encode())
            self.sound_sent += len(piece)

    @staticmethod
    def heading(panel, text, first=False):
        tk.Label(panel, text=text, font=("Segoe UI", 11, "bold"), bg=BACK, fg=TEXT).pack(
            anchor="w", pady=(0 if first else 8, 0))

    def slider(self, panel, text, variable, low, high, step=1):
        self.heading(panel, text)
        tk.Scale(panel, from_=low, to=high, resolution=step, variable=variable,
                 orient="horizontal", length=BAR, font=("Segoe UI", 10), bg=BACK, fg=TEXT,
                 troughcolor=PANEL, highlightthickness=0, activebackground=BUZZ).pack(anchor="w")

    def turn(self, by=1):
        self.turns.set((self.turns.get() + by) % 4)
        self.turn_button["text"] = f"Turn the pad 90° (now {self.turns.get() * 90}°)"
        self.trail.clear()

    def wanted(self):
        return " ".join(str(v.get()) for v in (self.click, self.travel, self.local, self.full,
                                               self.volume, self.turns, self.finger))

    def handle(self, text):
        """One line from the XIAO."""
        if text.startswith("set "):
            self.confirmed = text[4:]
            return
        if text.startswith("!"):
            self.state["text"] = f"XIAO says: {text[1:]}"
            return
        try:
            x, y, self.pressure, touched, clicked, mouse_x, mouse_y, haptics, *_ = map(
                int, text.split())
        except ValueError:
            return  # the first line can be cut off
        now = time.monotonic()
        self.times.append(now)
        if touched:
            self.trail.append(((x + FULL) / (2 * FULL), (FULL - y) / (2 * FULL)))
        else:
            self.trail.clear()
        self.clicks += clicked and not self.clicked
        self.touched, self.clicked = bool(touched), bool(clicked)
        for axis, move in enumerate((mouse_x, mouse_y)):
            self.pointer[axis] = min(max(self.pointer[axis] + move, 0), SCREEN[axis])
        if haptics:
            self.buzzed_at = now
        span = self.times[-1] - self.times[0]
        rate = f"{(len(self.times) - 1) / span:.0f} readings a second" if span else ""
        self.state["text"] = (f"x {x}   y {y}   pressure {self.pressure * 100 // FULL} %\n"
                              f"{'Clicked' if clicked else 'Touched' if touched else 'Not touched'}"
                              f"   clicks {self.clicks}   {rate}")

    def draw(self):
        colour = CLICKED if self.clicked else CALM
        self.pad.itemconfigure(self.frame, outline=CLICKED if self.clicked else "#444b58")
        shown = "normal" if self.trail else "hidden"
        buzzing = time.monotonic() - self.buzzed_at < 0.08  # long enough to see a tick
        for item in (self.line, self.dot):
            self.pad.itemconfigure(item, state=shown)
        self.pad.itemconfigure(self.ring, state=shown if buzzing else "hidden")
        if self.trail:
            points = [EDGE + v * SIZE for point in self.trail for v in point]
            x, y = points[-2:]
            size = 12 + 22 * self.pressure / FULL
            self.pad.coords(self.line, *(points if len(points) > 2 else points * 2))
            self.pad.coords(self.dot, x - size, y - size, x + size, y + size)
            size += 9
            self.pad.coords(self.ring, x - size, y - size, x + size, y + size)
            self.pad.itemconfigure(self.dot, fill=colour)

        self.bar.coords(self.fill, 0, 0, BAR * self.pressure / FULL, 28)
        self.bar.itemconfigure(self.fill, fill=colour)
        for mark, play in zip(self.marks, (PLAY, -PLAY)):  # clicks at the solid line, ends at the other
            at = BAR * min(max(self.click.get() / 100 + play, 0), 1)
            self.bar.coords(mark, at, 0, at, 28)
        x, y = (v * SCALE for v in self.pointer)
        self.screen.coords(self.arrow, x, y, x, y + 17, x + 12, y + 12)
        self.screen.itemconfigure(self.arrow, fill=CLICKED if self.clicked else TEXT)

    def step(self):
        *lines, self.pending = (self.pending + self.port.read(4096)).split(b"\n")
        for line in lines:
            text = line.decode(errors="replace").strip()
            if self.log:
                self.log.write(f"{time.monotonic():.3f} {text}\n")
            self.handle(text)
        # Repeat until the XIAO confirms
        if self.confirmed != self.wanted() and time.monotonic() - self.sent_at > 0.2:
            self.port.write(f"s {self.wanted()}\n".encode())
            self.sent_at = time.monotonic()
        self.stream()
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


class FakePort:
    """Answers settings like the XIAO and plays back given lines."""

    def __init__(self):
        self.out, self.got = b"", []

    def write(self, data):
        self.got.append(data)
        if data.startswith(b"s "):
            self.out += b"set " + data[2:]

    def read(self, _):
        data, self.out = self.out, b""
        return data


def self_test():
    port = FakePort()
    root = tk.Tk()
    demo = Demo(root, port)
    demo.step()
    demo.step()
    assert port.got == [b"s 40 5500 1 480 -3 0 1\n"] and demo.confirmed == "40 5500 1 480 -3 0 1"
    demo.click.set(60)
    demo.finger.set(0)
    demo.turn_button.invoke()
    demo.sent_at = 0
    demo.step()
    assert port.got[-1] == b"s 60 5500 1 480 -3 1 0\n"
    port.out += b"7 1 0\n-32767 32767 0 1 0 10 -20 0 5 5\n0 0 327"  # cut at both ends
    demo.step()
    assert list(demo.trail) == [(0, 0)] and demo.pointer == [970, 520] and not demo.buzzed_at
    port.out = b"67 1 1 0 0 1\n0 0 32767 1 1 0 0 0\n"
    demo.step()
    assert demo.trail[-1] == (0.5, 0.5) and demo.clicks == 1 and demo.buzzed_at
    assert demo.bar.coords(demo.fill)[2] == BAR
    port.out = b"0 0 0 0 0 9999 0 0 5 5\n"
    demo.step()
    assert demo.pad.itemcget(demo.dot, "state") == "hidden" and demo.pointer[0] == SCREEN[0]
    demo.play_script()
    assert port.got[-1] == b"r 85 1 1 0\n"
    demo.play_sound()
    demo.stream()
    assert port.got[-4] == b"r 86 2 5 5\n" and port.got[-1].startswith(b"r 89 3c 5 ")
    demo.sound_at -= 2
    demo.stream()
    sent = [bytes.fromhex(line[9:].decode()) for line in port.got if line.startswith(b"r 89")]
    assert b"".join(sent) == SOUND and max(map(len, port.got)) < 200
    root.destroy()
    print("All checks passed")


def main():
    ports = [p.device for p in list_ports.comports() if (p.vid, p.pid) == USB_ID]
    if len(ports) != 1:
        raise SystemExit(f"Expected one XIAO running trackpad-demo, found {ports or 'none'}")
    root = tk.Tk()
    log = open("demo-log.txt", "w", 1, "utf-8") if "--log" in sys.argv else None
    Demo(root, serial.Serial(ports[0], 115200, timeout=0, write_timeout=1), log).run()
    root.mainloop()
    if log:
        log.close()


if __name__ == "__main__":
    self_test() if "--test" in sys.argv else main()
