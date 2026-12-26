"""Play clicks and buzzes and check whether they disturb the touch readings. Needs pyserial."""
import statistics
import time

import serial
from serial.tools import list_ports

USB_ID = (0x2FE3, 0x0004)
STEPS = [("click", "c"), ("80 Hz", "1"), ("120 Hz", "2"), ("160 Hz", "3"), ("200 Hz", "4"),
         ("250 Hz", "5")]
REPEATS = 4
LOG = "buzz-log.txt"  # every reading of the last run


def listen(port, command, seconds=0.5):
    """Send a command and collect the readings that follow."""
    port.reset_input_buffer()
    port.write(command.encode())
    port.readline()  # may be half a line
    lines = []
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        lines.append(port.readline().decode(errors="replace").strip())
    return lines


def why_stopped():
    """Reconnect after a freeze or restart and ask the board what happened."""
    time.sleep(5)
    try:
        with serial.Serial(find_port(), 115200, timeout=1, write_timeout=1) as port:
            time.sleep(0.3)
            port.reset_input_buffer()
            port.write(b"r")
            for _ in range(50):
                line = port.readline().decode(errors="replace").strip()
                if line.startswith("reset"):
                    return line
    except (serial.SerialException, SystemExit) as error:
        return f"no answer ({error})"
    return "no answer"


def find_port():
    ports = [p.device for p in list_ports.comports() if (p.vid, p.pid) == USB_ID]
    if len(ports) != 1:
        raise SystemExit(f"Expected one XIAO running pad-buzz, found {ports or 'none'}")
    return ports[0]


def summary(lines):
    errors = sum(not l or l.startswith("!") for l in lines)
    points = [tuple(map(int, l.split())) for l in lines if l[:1].isdigit()]
    wobble = "-"
    if len(points) > 1:
        wobble = "/".join(f"{statistics.pstdev(axis):.0f}" for axis in zip(*points))
    return (f"{len(points):3d}/{len(lines)} touched, {lines.count('~'):2d} held back, "
            f"{errors} errors, wobble {wobble:8}")


def run(port, log):
    """Play each step several times, each right after an equally long quiet moment."""
    for name, command in STEPS:
        heard = {"quiet": [], name: []}
        for _ in range(REPEATS):
            for part, send in (("quiet", ""), (name, command)):
                try:
                    lines = listen(port, send)
                except serial.SerialException as error:
                    lines = []
                    print(f"USB: {error}")
                if not any(lines):
                    raise SystemExit(f"STOPPED: the board went silent at '{name}'. Reading the "
                                     f"reason...\nBoard says: {why_stopped()}")
                heard[part] += lines
                log.writelines(f"{name},{part},{line}\n" for line in lines)
        print(f"{name:>7}: {summary(heard[name])} | quiet: {summary(heard['quiet'])}", flush=True)


def wait_for_finger(port):
    while not all(l[:1].isdigit() for l in listen(port, "", 1)):
        pass


with serial.Serial(find_port(), 115200, timeout=1, write_timeout=1) as port, open(LOG, "w") as log:
    input("1. Hold the pad by its edges, nothing touching the surface. Press Enter: ")
    log.write("untouched\n")
    run(port, log)
    print("2. Rest ONE finger still in the middle, nothing else touching. It starts by itself.")
    wait_for_finger(port)
    print("Finger seen. Keep it still until it says Done.")
    log.write("finger\n")
    run(port, log)
print("Done, you can let go.")
