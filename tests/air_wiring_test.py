"""Check the firmware wiring that host C++ tests cannot link without the board SDK."""
from pathlib import Path

source = (Path(__file__).resolve().parents[1] / "firmware/ws_c5_35/src/main.cpp").read_text()
writer = source.split("static void recordAir() {", 1)[1].split("\n#ifdef LOOKOUT_ALERT_TIMING_BENCH", 1)[0]
assert "recTold->add(e.address,false)" in writer, "air alerts must reach the drive's distinct alert count"
assert "duringDrive(e.heardAtMs,recBegan,recEnded,recording)" in writer, "count the drive that heard the event"
assert writer.index("recTold->add(e.address,false)") < writer.index("owner->append(text,length)"), "a card refusal must not erase a heard alert"
assert "place::columns" not in writer, "a delayed record must not use the position at drain time"
assert "airFound.logDropped()" in source, "air queue loss must appear in the card diagnostics"
assert "log_dropped=" in source, "air queue loss must have a counts-only serial line"
assert "sum.atLeast=recThings->full() || airFound.logDropped()!=recAirDroppedBefore" in source, "a drive with lost air episodes is only a floor"
drive = source.split("static void driveStep(", 1)[1].split("namespace drivefacts", 1)[0]
assert drive.index("setRecording(screen.recording() || bench);") < drive.index("recordAir();") < drive.index("sum.alerts="), "drain before finishing the drive"
wifi_pass = source.split("static void wifiAfterPass(", 1)[1].split("static void", 1)[0]
assert "matchlog::recordAir()" not in wifi_pass, "the episode log must have only one reader"
print("air wiring: drive count, event position and queue loss are connected")
