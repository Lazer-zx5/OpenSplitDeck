"""PC checks of pair.py, without hardware: python pair_test.py"""
import pathlib
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, str(pathlib.Path(__file__).parent.parent))
import pair  # noqa: E402

MINE = pair.record(bytes(range(8)), "FXA9960212345")
OTHER = pair.record(bytes(range(8)), "FXA9960254321")


def device(serial, interface, usage=1):
    return {"usage_page": 0xFF00, "usage": usage, "serial_number": serial,
            "interface_number": interface, "path": f"{serial}/{interface}"}


def refused(devices):
    try:
        pair.openpuck_slots(devices)
    except SystemExit:
        return True
    return False


assert len(MINE) == 24 and MINE[:8] == bytes(range(8)) and pair.owner(MINE) == "FXA9960212345"
assert pair.choose_slot([OTHER, pair.EMPTY, MINE, pair.EMPTY], "FXA9960212345") == 2
assert pair.choose_slot([OTHER, pair.EMPTY], "FXA9960212345") == 1
assert pair.choose_slot([OTHER, OTHER], "FXA9960212345") is None

LEFT = pair.record(b"leftleft", "FXA9960200001")
RIGHT = pair.record(b"rightkey", "FXA9960200002")
VALVES = pair.record(b"valvekey", "FXA9912345678")
assert pair.key_for(RIGHT, "FXA9960200002") == b"rightkey"
assert len(pair.key_for(pair.EMPTY, "FXA9960200002")) == 8
assert pair.right_key([VALVES, RIGHT, LEFT, pair.EMPTY], "FXA9960200001") == b"rightkey"
assert pair.right_key([VALVES, LEFT, pair.EMPTY], "FXA9960200001") is None
assert pair.right_key([RIGHT, MINE, LEFT], "FXA9960200001") is None  # which one is it?

valve = [device("FXB9912345678", i) for i in range(2, 6)]
open_one = [device("FXB99602ABCDE", i) for i in (3, 2, 5, 4)] + [device("FXB99602ABCDE", 6, 2)]
assert refused([]) and refused(valve)
assert refused(open_one + [device("FXB9960200000", 2)])
assert pair.openpuck_slots(valve + open_one) == [f"FXB99602ABCDE/{i}" for i in range(2, 6)]
print("all passed")
