"""Draw the finger position that pad-position sends. python view.py [log.txt] also saves the lines."""
import sys
import time
import tkinter as tk

import serial
from serial.tools import list_ports

SIZE, PAD, PAD_MAX = 512, 20, 1023
USB_ID = (0x2FE3, 0x0004)

ports = [p.device for p in list_ports.comports() if (p.vid, p.pid) == USB_ID]
if len(ports) != 1:
    raise SystemExit(f"Expected one XIAO running pad-position, found {ports or 'none'}")
port = serial.Serial(ports[0], 115200, timeout=0)
log = open(sys.argv[1], "w") if len(sys.argv) > 1 else None

root = tk.Tk()
root.title("Trackpad, position from the XIAO")
root.attributes("-topmost", True)
label = tk.Label(root, font=("Segoe UI", 16), text="Waiting for the XIAO...")
label.pack(pady=8)
canvas = tk.Canvas(root, width=SIZE + 2 * PAD, height=SIZE + 2 * PAD, bg="#111")
canvas.pack()
canvas.create_rectangle(PAD, PAD, PAD + SIZE, PAD + SIZE, outline="#666")

pending, last, count, rate, since = b"", None, 0, 0, time.monotonic()


def update():
    global pending, last, count, rate, since
    *lines, pending = (pending + port.read(4096)).split(b"\n")
    for line in lines:
        text = line.decode(errors="replace").strip()
        if log:
            print(f"{time.monotonic():.3f} {text}", file=log, flush=True)
        parts = text.split()
        if len(parts) == 2 and all(p.isdigit() for p in parts):
            count += 1
            x, y = map(int, parts)
            point = PAD + x / PAD_MAX * SIZE, PAD + y / PAD_MAX * SIZE
            if last:
                canvas.create_line(*last, *point, fill="#2a7", width=2, tags="trail")
            else:
                canvas.delete("trail")
            last = point
            label["text"] = f"x {x}   y {y}   ({rate:.0f} per second)"
        elif text == "-":
            count += 1
            last = None
            label["text"] = f"Not touched   ({rate:.0f} per second)"
        elif text.startswith("!"):
            label["text"] = text
    canvas.delete("dot")
    if last:
        canvas.create_oval(last[0] - 10, last[1] - 10, last[0] + 10, last[1] + 10,
                           fill="#5f9", outline="", tags="dot")
    if (now := time.monotonic()) - since > 1:
        rate, count, since = count / (now - since), 0, now
    root.after(10, update)


update()
root.mainloop()
