#!/usr/bin/env python3
"""The handheld's charging rate is told in one place, early in every kind of start, and by whoever has the bus.

What each part does is run in battery_size_test.cpp. Here: that the board calls them, each on a line of its own or with
nothing in front of it that could keep it from running. So whole lines are compared, without their comments."""
from pathlib import Path

root = Path(__file__).resolve().parent.parent
src = root / "firmware/ws_c5_35/src"
main = (src / "main.cpp").read_text(encoding="utf-8")
run = (src / "battery_charge_run.h").read_text(encoding="utf-8")
charge = (src / "charge_mode.h").read_text(encoding="utf-8")


def body(text, opening):
    """The lines of one function, as they are indented, without comments."""
    at = text.index("\n" + opening) + 1
    return [line.split("//")[0].rstrip() for line in text[at:text.index("\n}\n", at)].splitlines()]


def has(lines, *wanted):
    """The lines are there, one straight after another."""
    return any(lines[i:i + len(wanted)] == list(wanted) for i in range(len(lines)))


for path in src.glob("*"):
    if path.suffix in (".h", ".cpp") and path.name != "battery_charge_run.h":
        text = path.read_text(encoding="utf-8")
        assert "setChargeCurrentMa" not in text, "%s sets the rate by itself" % path.name
        assert "Battery::begin(" not in text, "%s looks for the power chip by itself, with the bus not held" % path.name

setup = body(main, "void setup() {")
told = setup.index("    cellcharge::begin();")
first = {what: next(i for i, line in enumerate(setup) if what in line) for what in
         ("if(chargeOnly){if(!charge::begin())", "place::begin();", "if(!createLateObjects())")}
assert told < first["if(chargeOnly){if(!charge::begin())"], "CHARGE MODE starts before the rate is told"
assert told < first["place::begin();"], "the GPS task has the bus before the rate is told"
assert told < first["if(!createLateObjects())"], "a start that ends for want of memory leaves the rate as it was"
assert has(setup, "            cellcharge::begin();", '            Serial.println("board init failed five times: staying here");'), \
    "a board that stays dark leaves the rate as it was"

assert has(body(main, "static void step() {\n    const uint32_t now=millis();\n    {"), "        cellcharge::onBus(now);"), "a choice never reaches the chip"
loop = body(main, "void loop() {")
assert has(loop, "    if(chargeOnly){charge::step();return;}"), "CHARGE MODE's loop does not run"
dark = ["    if(!runtimeAt || !theRuntime().running()) {", "        if(!place::taskHandle)cellcharge::onBus(millis());", "        delay(10);return;", "    }"]
assert has(loop, *dark), "a board that stays dark never tells the chip again"
assert not any("return" in line for line in loop[2:loop.index(dark[0])]), "a board that stays dark leaves the loop before the chip is told"
assert has(loop, "    if(!place::taskHandle)place::step();"), "without its task nobody has the bus"
assert has(loop, "    keep::step();cellcharge::step();looptime::done(looptime::Keep);"), "a choice is never kept"

read = body(charge, "static void read() {")
assert has(read, "    cellcharge::onBus(millis());", "    app->rate(cellcharge::rate());"), "CHARGE MODE does not tell the chip again, or say the rate"
assert has(body(charge, "static void step() {"), "    if(now-readAt>=readEveryMs){readAt=now;read();}"), "CHARGE MODE looks only once"

bus = [line for f in ("static void tell(", "static bool look(", "static void onBus(") for line in body(run, f)]
assert not any(word in line for line in bus for word in ("Preferences", "nvs_", "save(")), "the bus task's stack is in external memory: it may not touch the flash"

# The guide says of the page what the page says, and neither calls a battery safe that nobody knows.
guide = (root / "docs/SETTINGS.md").read_text(encoding="utf-8")
guide = " ".join(guide[guide.index('## BATTERY, on the 3.5" handheld'):].split())
page = (root / "src/settings_app.h").read_text(encoding="utf-8") + (root / "src/charge_app.h").read_text(encoding="utf-8")
for words in ("RESTART MAY BRING 400 MA", "NOT SET", "UNPLUG USB", "TRYING AGAIN", "CHARGE RATE NOT SET"):
    assert words in guide and words in page, "%s is on the page or in the guide, not both" % words
assert "| SMALL | Any battery whose maker allows 200 mA. If you cannot find out what yours allows, do not charge it here |" in guide
assert "MAKER MUST ALLOW 200 MA" in page and "UNSURE" not in page, "the page vouches for a battery nobody knows"
print("battery charge wiring: one place, every start, told again wherever the board ends up, and no flash from the bus task")
