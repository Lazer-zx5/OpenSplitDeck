"""Pairs the controller with an OpenPuck and changes its settings. Needs: pip install hidapi pyserial

  python pair.py            pair with the OpenPuck on this PC, in its first free slot
  python pair.py unpair     undo that on both sides
  python pair.py status
  python pair.py players 2  each half is a controller of its own (1: both halves are one)
  python pair.py turn 0     how the pad is mounted, 0 to 3 quarter turns

A puck from Valve is never written to.
"""
import os
import sys
import time

BOARD = (0x2FE3, 0x0004)
VALVE = 0x28DE
OPENPUCK_SERIAL = "FXB99602"  # OpenPuck/identity.cpp gives every OpenPuck a number like this
PUCK_REPORT = 2  # feature report for the puck itself
READ_SERIAL, WRITE_SLOT, READ_SLOT = 0xAE, 0xA2, 0xA3
EMPTY = bytes(24)


def record(key, serial):
    """What each side stores: the common key and the serial number of the other side."""
    assert len(key) == 8 and len(serial) < 16
    return key + serial.encode().ljust(16, b"\0")


def owner(slot_record):
    return slot_record[8:].split(b"\0")[0].decode("ascii", "replace")


def choose_slot(records, serial):
    """The slot this controller already has, else the first free one, else None."""
    for wanted in (lambda r: owner(r) == serial, lambda r: r == EMPTY):
        for number, slot_record in enumerate(records):
            if wanted(slot_record):
                return number
    return None


def openpuck_slots(devices):
    """Paths of the slots of the only OpenPuck, in slot order."""
    slots = [d for d in devices if d["usage_page"] == 0xFF00 and d["usage"] == 1
             and d["serial_number"].startswith(OPENPUCK_SERIAL)]
    pucks = {d["serial_number"] for d in slots}
    if len(pucks) != 1:
        raise SystemExit(f"Expected one OpenPuck in Steam mode on this PC, found {len(pucks)}")
    return [d["path"] for d in sorted(slots, key=lambda d: d["interface_number"])]


class Slot:
    def __init__(self, path):
        import hid
        self.device = hid.device()
        self.device.open_path(path)

    def ask(self, command, data=b""):
        """Steam talks to the puck too, so an answer to another question is asked for again."""
        for _ in range(20):
            self.device.send_feature_report(
                bytes([PUCK_REPORT, command, len(data)]) + data.ljust(61, b"\0"))
            answer = bytes(self.device.get_feature_report(PUCK_REPORT, 64))
            if len(answer) >= 3 and answer[1] == command:
                return answer[3:3 + answer[2]]
            time.sleep(0.02)
        raise SystemExit("The OpenPuck does not answer")

    def read(self):
        data = self.ask(READ_SLOT)
        if len(data) != 24:
            raise SystemExit("The OpenPuck sent a slot of the wrong size")
        return data

    def write(self, slot_record):
        self.ask(WRITE_SLOT, slot_record)
        if self.read() != slot_record:
            raise SystemExit("The OpenPuck did not store the pairing")


class Board:
    def __init__(self):
        import serial
        from serial.tools import list_ports
        ports = [p.device for p in list_ports.comports() if (p.vid, p.pid) == BOARD]
        if len(ports) != 1:
            raise SystemExit(f"Expected one controller on USB, found {ports or 'none'}")
        self.port = serial.Serial(ports[0], 115200, timeout=2, write_timeout=2)

    def ask(self, command):
        self.port.reset_input_buffer()
        self.port.write(command.encode() + b"\n")
        for _ in range(20):
            line = self.port.readline().decode("ascii", "replace").strip()
            if line.startswith("serial "):
                words = line.split()
                return dict(zip(words[::2], words[1::2]))
            if line.startswith("!"):
                raise SystemExit(f"The controller says: {line[1:]}")
        raise SystemExit("The controller does not answer. Is steam-controller loaded on it?")


def find_slots():
    import hid
    slots = [Slot(path) for path in openpuck_slots(hid.enumerate(VALVE))]
    name = slots[0].ask(READ_SERIAL, b"\1")[1:].split(b"\0")[0].decode("ascii", "replace")
    if not name.startswith(OPENPUCK_SERIAL):
        raise SystemExit(f"{name} is not an OpenPuck, nothing was changed")
    return name, slots


def pair():
    board = Board()
    serial = board.ask("status")["serial"]
    puck, slots = find_slots()
    records = [slot.read() for slot in slots]
    number = choose_slot(records, serial)
    if number is None:
        raise SystemExit("All slots are taken: " + ", ".join(map(owner, records)))
    key = os.urandom(8)
    slots[number].write(record(key, serial))
    try:
        board.ask("pair " + record(key, puck).hex())
    except BaseException:
        slots[number].write(records[number])
        raise
    print(f"Paired {serial} with {puck}, slot {number + 1}")
    for _ in range(20):
        time.sleep(0.5)
        if board.ask("status")["link"] == "up":
            print("Connected")
            return
    print("Not connected yet. Bring them close together and check: python pair.py status")


def unpair():
    board = Board()
    serial = board.ask("status")["serial"]
    _, slots = find_slots()
    for slot in slots:
        if owner(slot.read()) == serial:
            slot.write(EMPTY)
    board.ask("unpair")
    print("Unpaired")


def main(words):
    if not words or words == ["pair"]:
        pair()
    elif words == ["unpair"]:
        unpair()
    elif words == ["status"] or (len(words) == 2 and words[0] in ("players", "turn")):
        for name, value in Board().ask(" ".join(words)).items():
            print(f"{name:9}{value}")
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
