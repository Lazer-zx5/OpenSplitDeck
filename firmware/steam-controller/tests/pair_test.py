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

valve = [device("FXB9912345678", i) for i in range(2, 6)]
open_one = [device("FXB99602ABCDE", i) for i in (3, 2, 5, 4)] + [device("FXB99602ABCDE", 6, 2)]
assert refused([]) and refused(valve)
assert refused(open_one + [device("FXB9960200000", 2)])
assert pair.openpuck_slots(valve + open_one) == [f"FXB99602ABCDE/{i}" for i in range(2, 6)]
print("all passed")
