"""Check that the board which manages the nodes is wired to src/manager_alerts.h, read from its firmware's
source: a desk test cannot link that without the board's SDK. Its firmware is not in every copy of this
repository; without it only the minutes are held to the handheld's."""
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[1]
rules = (root / "src/manager_alerts.h").read_text()
handheld = (root / "firmware/ws_c5_35/src/main.cpp").read_text()

# Told again after the handheld's own number of minutes, and the handheld on all three of its lists.
ours = int(re.search(r"inline constexpr uint16_t againMinutes=(\d+);", rules).group(1))
theirs = int(re.search(r"#ifndef LOOKOUT_ALERT_AGAIN_MINUTES\n#define LOOKOUT_ALERT_AGAIN_MINUTES (\d+)\n", handheld).group(1))
assert ours == theirs and ours > 0, "the board tells again after %d minutes, the handheld after %d" % (ours, theirs)
assert handheld.count("alertAgainAfter(LOOKOUT_ALERT_AGAIN_MINUTES)") == 3, "the handheld's three lists"

folder = root / "firmware/s31_43c_manager/main"
if not (folder / "manager.cpp").exists():
    print("manager alerts wiring: the minutes are the handheld's; the board's firmware is not in this copy")
    sys.exit(0)
board = (folder / "manager.cpp").read_text()
run = (folder / "manager_alerts_run.h").read_text()


def between(text, begins, ends):
    assert text.count(begins) == 1, "expected once: " + begins
    return text.split(begins, 1)[1].split(ends, 1)[0]


def ordered(text, *parts):
    at = -1
    for part in parts:
        assert text.count(part) == 1, "expected once: " + part
        assert text.index(part) > at, "out of order: " + part
        at = text.index(part)


# The header is there before the pages that call it, and after the clock it uses.
ordered(board, "static uint32_t millis() {", '#include "manager_alerts_run.h"', "\nnamespace pages {\n")

# All three lists tell again; a tag's places and a drone's words are given to the pages. The pages copy what
# they are given when they are made, so all of it is set before that, and before the first pass.
begin = between(run, "static void begin(", "\n}\n")
for call in ("wifi.alertAgainAfter(rules::againMinutes)", "ble.alertAgainAfter(rules::againMinutes)", "probers->alertAgainAfter(rules::againMinutes)",
             "feeds.tagPlaces=places", "feeds.cameAlong=cameAlong", "ble.onStaying(cameAlong,nullptr)", "feeds.drones=drones", "skateboard::core::remoteIdHeard()="):
    assert begin.count(call) == 1, "begin() must have " + call
start = between(board, "static bool start(lookout::manager::Squares* maps,lookout::manager::Packs* packs,lookout::manager::MappedCameras* cameras,const lookout::manager::cameras::Header& readers) {", "\n}\n")
ordered(start, "wifi=make<lookout::NetworkTracker>();ble=make<lookout::DeviceTracker>();", "probers=make<lookout::ProbeTracker>();",
        "alertrun::begin(feeds,*wifi,*ble,probers,page.heard());", "app=make<lookout::LookoutApp>(input,Board::initialScreen,feeds);",
        # The kept list is in before anything is painted or heard: one of the holder's own is never told at a start.
        "keepLoad();", "alertrun::mineLoad(app->alerts().mine());", "hosted=make<skateboard::Runtime>(")

# A tag is counted where the handheld followed is, by the clock that handheld's words are stamped with.
assert "rules::cameAlong(*places,*followed,row.address,millis())" in between(run, "static bool cameAlong(", "\n}\n")
assert "page.take(s.from,s.now,millis(),s.signal)" in board, "the followed handheld's words are stamped with the same clock"

# The radio is given its frames only once there is somewhere for a drone's words to go, and every management
# frame it hears is tried.
ordered(board, "pages::start(kept,card::packs,keptCameras,card::cameras)", "NodeRadio::management(pages::airFrame)")
assert "alertrun::frame(frame,length);" in between(board, "static void airFrame(", "\n}\n")
assert "rules::droneFrame(bytes,length)" in between(run, "static bool frame(", "\n}\n")

# The list is saved on every turn of the loop that finds it changed, not on the once-a-second part of the step.
step = between(board, "static void step(uint32_t now,bool carded,", "\nstatic void line() {")
ordered(step, "keepStep(now);", "alertrun::mineStep(app->alerts().mine(),now);", "if(told && now-told<1000)return;")
# One reader and one writer of the store, under the handheld's own name for the list, and the rules between them.
assert run.count('nvs_get_blob(handle,"mine"') == 1 and run.count('nvs_set_blob(handle,"mine"') == 1 and run.count("nvs_commit(handle)") == 1
assert run.count('nvs_open("lookout",') == 2 and "nvs_erase" not in run
assert "mineKeep.load(list,mineRead());" in run and "mineKeep.step(list,now,mineRead,mineWrite)" in run
assert 'putBytes("mine"' in handheld, "the handheld keeps its own under the same name"

# What is told from the air is given the board's place: a source at its making, set every turn before a row can go to the card.
assert "static lookout::airalert::Findings air{[]{return airPlace.now();}};" in board
ordered(step, "airPlace.set(lookout::manager::alerts::placeOf(page.heard(),now));", "airStep();")

# A new notice lights a dimmed screen: asked every turn, before the lamp's level is worked out.
ordered(board, "static skateboard::BacklightPolicy lamp;", "if(alertrun::newNotice(pages::app->noticesTold()))lamp.wake(millis());",
        "lamp.level(millis(),pages::app->brightness())")

# The cable gets counts only: no text, no address, no place.
ordered(board, "static void step(uint32_t now,bool carded,", "toldLine();\n    alertrun::line(*app);")
said = re.findall(r'std::printf\((.*?)\);', run, re.S)
assert len(said) == 3, "three lines to the cable"
for line in said:
    words = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', line))
    assert words.startswith(("S31MINE,", "S31ALERTS,")) and words.endswith("\\n")
    for given in re.findall(r"%[-0-9.]*[a-zA-Z]+", words):
        assert given in ("%d", "%u", "%lu", "%lld"), "the cable gets counts only: " + given
print("manager alerts wiring: told again, the holder's own kept, a tag's places, a notice's light, a drone's words and the place of what the air tells are connected")
