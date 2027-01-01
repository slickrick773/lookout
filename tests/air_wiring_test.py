"""Check the firmware wiring that host C++ tests cannot link without the board SDK."""
from pathlib import Path

source = (Path(__file__).resolve().parents[1] / "firmware/ws_c5_35/src/main.cpp").read_text()
writer = source.split("static void recordAir() {", 1)[1].split("\n#ifdef LOOKOUT_ALERT_TIMING_BENCH", 1)[0]
assert "recTold->add(e.address,lookout::airalert::byClassic(e.key))" in writer, "air alerts must reach the drive's distinct alert count"
assert "duringDrive(e.heardAtMs,recBegan,recEnded,recording)" in writer, "count the drive that heard the event"
assert writer.index("recTold->add(e.address,lookout::airalert::byClassic(e.key))") < writer.index("owner->append(text,length)"), "a card refusal must not erase a heard alert"
assert "place::columns" not in writer, "a delayed record must not use the position at drain time"
assert "airFound.logDropped()" in source, "air queue loss must appear in the card diagnostics"
assert "log_dropped=" in source, "air queue loss must have a counts-only serial line"
assert "sum.atLeast=recThings->full() || airFound.logDropped()!=recAirDroppedBefore" in source, "a drive with lost air episodes is only a floor"
drive = source.split("static void driveStep(", 1)[1].split("namespace drivefacts", 1)[0]
assert drive.index("setRecording(screen.recording() || bench);") < drive.index("recordAir();") < drive.index("sum.alerts="), "drain before finishing the drive"
wifi_pass = source.split("static void wifiAfterPass(", 1)[1].split("static void", 1)[0]
assert "matchlog::recordAir()" not in wifi_pass, "the episode log must have only one reader"
frames = source.split("if(header.kind==link::Classic) {", 1)[1].split("\n    }\n", 1)[0]
assert "airFound.classic(one,now)" in frames and "bluenode::takeClassic(one)" in frames, "a node's Classic devices must be weighed and listed"
assert "c5::BleScan::moreClassic(bluenode::giveClassic)" in source, "the Bluetooth pass must take them"
assert "inquires.store(set.values().skimmers" in source and "plan.inquire=inquires.load(" in source, "SKIMMER SEARCH must reach the node's plan"
# Heard by Bluetooth Classic alone it is never given out as low energy: its own row on the card, and to a phone that asked.
bodies = {name: source.split(f"static void {name}(const lookout::DeviceTracker::Sighting* heard,size_t kept) {{", 1)[1].split("\n}\n", 1)[0]
          for name in ("captureDevices", "recordDevices")}
phone, card = bodies["captureDevices"], bodies["recordDevices"]
assert "classicOnly() && !classicAsked.load())continue;" in phone and "b.classic=heard[i].classicOnly();" in phone
assert phone.index("!classicAsked.load())continue;") < phone.index("devices->observe(b)")
assert "classic=heard[i].classicOnly();" in card and "classic?skateboard::core::wigle::classicRow(" in card
assert "classicAsked.store(link.connected && link.classicAsked)" in source and "BleBridge::classic(nodes::classicNow(millis()))" in source
# The evil twin's memory: each board gives it before its first pass, from the large memory, and its line says when it was refused.
manager = (Path(__file__).resolve().parents[1] / "firmware/s31_43c_manager/main/manager.cpp").read_text()
for name, text, air in (("handheld", source, "airFound"), ("4.3-inch board", manager, "air")):
    body = text.split("static void airNetworks(", 1)[1].split("\n}\n", 1)[0]
    assert "sizeof(lookout::airalert::TwinWatch::Room),MALLOC_CAP_SPIRAM" in body, f"{name}: the memory must be external"
    assert body.index(f"{air}.twinRoom(room)") < body.index(f"{air}.networks(nets"), f"{name}: no evil twin without its memory"
    assert "twins_pushed_out=%lu,twin_memory=%d" in text and f"{air}.twinsPushedOut()" in text and f"{air}.twinsWatched()" in text, f"{name}: names forgotten for room must be counted"
line = source.split("static size_t takeDevicesAndAir(", 1)[1].split("\n}\n", 1)[0].split("if(now!=told)", 1)[0]
assert "airFound.twinsPushedOut()" in line.rsplit("const uint32_t now=", 1)[1], "the handheld prints its AIR line when a count in it moves: this one too"
# Upload keys are kept off the stack, which a crash writes to the flash.
upload = (Path(__file__).resolve().parents[1] / "firmware/ws_c5_35/src/upload_run.h").read_text()
assert "heap_caps_malloc(sizeof(Secrets),MALLOC_CAP_SPIRAM)" in upload and "    up::Keys keys;" not in upload and "up::Request request=" not in upload
print("air wiring: drive count, event position, queue loss and a node's Bluetooth Classic are connected")
