"""The clock reader (tools/read_clock.py) on made-up GPS lines."""
from pathlib import Path
import importlib.util
import sys
sys.dont_write_bytecode = True

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("read_clock", root / "tools/read_clock.py")
clock = importlib.util.module_from_spec(spec)
spec.loader.exec_module(clock)

line = "t= 51.47s GPS,task_stack_left=3924,heard=1,fix=1,used=9,in_view=20,bytes=5,parsed=4,backlight_sets=1,clock_sets=3,clock=1800000000"
assert clock.read(line) == (1, 3, 1800000000)
assert clock.read("GPS,task_stack_left=3924,heard=1,fix=0,used=0,in_view=4,backlight_sets=1,clock_sets=0") is None   # an older build
assert clock.read("NODES,live=12,restarts=0") is None
assert clock.say((1, 1, 1800000000), 1800000000.4) == "the board's clock is level with the computer's (clock_sets=1, fix=1)"
assert clock.say((1, 1, 1800000000), 1800000310.2) == "the board's clock is 310 s behind the computer's (clock_sets=1, fix=1)"
assert clock.say((1, 2, 1800000012), 1800000000.0) == "the board's clock is 12 s ahead of the computer's (clock_sets=2, fix=1)"
assert clock.say((0, 0, 75), 1800000000.0) == "clock not set this start (clock_sets=0, fix=0)"
# The firmware prints the field this reads, last on the GPS line.
source = (root / "firmware/ws_c5_35/src/main.cpp").read_text()
assert "backlight_sets=%lu,clock_sets=%lu,clock=%lld\\n" in source
print("read clock: a GPS line's clock against the computer's, level, behind, ahead and not set")
