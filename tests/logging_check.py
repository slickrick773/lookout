"""Source-wiring regression checks; USB backpressure itself needs a board test."""
import json
import re
from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = (root / "firmware/ws_c5_35/src/main.cpp").read_text()
board = json.loads((root / "firmware/ws_c5_35/boards/ws-c5-35.json").read_text())
# The measured fix uses hardware USB CDC's timeout API, not a UART timeout.
assert "-DARDUINO_USB_MODE=1" in board["build"]["extra_flags"]
# Ignore comments so documentation alone cannot satisfy the check.
code = re.sub(r"/\*.*?\*/|//[^\n]*", "", source, flags=re.S)
assert re.search(
    r"void\s+setup\(\)\s*\{\s*Serial\.begin\(115200\);\s*"
    r"Serial\.setTxTimeoutMs\(0\);", code
), "Set zero TX wait before board startup or any task can log"
assert len(re.findall(r"Serial\.setTxTimeoutMs\s*\(", code)) == 1, "Do not restore blocking TX later"
assert not re.search(r"Serial\.flush\s*\(", code), "Do not wait for diagnostic output to drain"
print("logging: hardware CDC, zero TX wait at startup, no later timeout override or flush")

# Coverage and wardrive recording must use the same checked write/fsync path.
assert re.search(r'static\s+RecoverableCsvSink\s+coverageSink\("lookout_coverage",lookout::CoverageRecord::header,3\)', code)
assert "coverageOwner=make(coverageRing,coverageSink)" in code

# The sound codec is set up over the I2C bus before the GPS task starts reading that bus.
setup_body = code[code.index("void setup()"):code.index("void loop()")]
assert "startSound();" in setup_body and "place::begin();" in setup_body
assert setup_body.index("startSound();") < setup_body.index("place::begin();"), "Start the codec before the GPS task"

# One task waits for the I2C bus: the UI loop asks for the backlight through it and does not
# read the battery gauge itself while that task runs. Only the fallback may call the board.
assert len(re.findall(r"board\.brightness\s*\(", code)) == 2, "The backlight goes through place::backlight"
assert "if(!place::taskHandle)WsC5_35::Battery::refresh();" in code, "The UI loop must not wait for the bus to read the gauge"
assert len(re.findall(r"Battery::refresh\s*\(", code)) == 2
print("bus: the backlight and the battery gauge wait for the bus in the GPS task, not the UI loop")

