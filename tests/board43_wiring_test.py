"""Check that the 4.3" board's firmware does what the handheld does by the rules both share, read from the two sources: a
desk test cannot link either without its SDK. The board's firmware is not in every copy of this repository."""
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[1]
folder = root / "firmware/s31_43c_manager/main"
if not (folder / "manager.cpp").exists():
    print("4.3\" board wiring: its firmware is not in this copy")
    sys.exit(0)
board = (folder / "manager.cpp").read_text()


def ordered(text, *parts):
    at = -1
    for part in parts:
        assert text.count(part) == 1, "expected once: " + part
        assert text.index(part) > at, "out of order: " + part
        at = text.index(part)


# FIND on a Bluetooth device: who is followed is known before the reports are taken, each is offered to it, and the ear is
# whole while it is, but for when nodes are given an image or a drive is sent.
own = board.split("\nnamespace ownble {\n", 1)[1].split("\nstatic uint32_t told=0,last=0;", 1)[0]
ordered(own, "blefind::step(now,*pages::app);", "?0:blefind::window(S31_BLE_WINDOW));", "BleListen::step();", "BleListen::next(one)", "blefind::heard(one,now,*pages::app);")
# What each of the three does is the shared BleFind's, which tests/ble_follow_test.cpp runs, and the interval it takes the whole of is
# the one the listener was asked for.
find = (folder / "manager_blefind_run.h").read_text()
ordered(find, "static lookout::BleFind find;", "if(!find.step(now,app))return;", "{find.heard(one,now,app);}", "{return find.window(usual);}")
assert board.count("BleListen::begin(") == 1 and ",256,lookout::BleFind::interval,S31_BLE_WINDOW);" in board, "the listener's interval is the shared one"

# FILES: what is not listed, and the marks that go with a recording, are one rule (src/card_hidden.h) and no board's own.
handheld = (root / "firmware/ws_c5_35/src/main.cpp").read_text()
card = (root / "src/manager_card.h").read_text()
for name, text in (("the handheld", handheld), ("the 4.3\" board", card)):
    assert text.count("cardfiles::hidden(name)") == 1, name + " lists by the shared rule"
    assert text.count("cardfiles::marksOf(path)") == 1, name + " deletes a recording's marks by the shared rule"
    for own in ("lookout_upload.", "lookout_watch.", '".upl"'):
        assert own not in text, name + " has a rule of its own for " + own

# DELETE OLD LOGS: the folders and the names are one list (src/old_logs.h).
for name, text in (("the handheld", handheld), ("the 4.3\" board", card)):
    assert text.count("oldlogs::folders)") == 1 and text.count("oldlogs::named") == 1, name + " clears by the shared list"
# And each asks first whether a log is being written, the clients and the channels logs with the rest, recording or not: the
# handheld of every writer that has a file, the 4.3" board of its clients file and of the four logs of src/manager_logs.h.
for writer in ('clientsSink("lookout_clients",lookout::ClientRecord::header,6);', 'channelsSink("lookout_channels",lookout::NodeChannels::header,7);'):
    assert handheld.count("static RecoverableCsvSink " + writer) == 1, "the handheld's writer: " + writer
assert "bool protectsFile() const override {return path[0]!=0;}" in handheld, "a writer's file is its own while it has one"
asks = handheld.split("static bool openNow(const char* name) {", 1)[1].split("\n}\n", 1)[0]
ordered(asks, "for(Sink* each:Sink::all)if(each && each->protectsFile()){", "folders::logFolders[each->healthSlot],each->stem,each->number,each->extension);", "if(!strcasecmp(path,name))return true;")
assert "oldlogs::named(name) && folders::join(path,sizeof path,dir,name) && !openNow(path)" in handheld, "the handheld asks before it clears"
asks = board.split("static bool openNow(const char* page) {", 1)[1].split("\n}\n", 1)[0]
ordered(asks, "if(clientNumber.load()>=0 && cf::logPage(mine,sizeof mine,cf::clients,cf::clientsStem,clientNumber.load()) && !strcasecmp(mine,page))return true;", "if(logs::openNow(page))return true;")
assert board.count("old.step(cardRoot,openNow)") == 1 and "cf::purge(" not in board, "the 4.3\" board asks before it clears, and clears a few files a turn"

# DRIVE after STOP: the flag before the arrow and the dot, on both, and the same distance to leave it by.
assert "pages::way.end(h.finished()?End::Flag:way<0?End::Dot:End::Arrow," in board, "the 4.3\" board's flag"
assert "driven->finished()?-2:heading.way()" in (root / "firmware/ws_c5_35/src/map_run.h").read_text(), "the handheld's flag"
assert "<drives::DrivenWay::leftM)" in (root / "src/manager_page.h").read_text(), "one distance for both"

# MAPPED ALPR and MAPPED CITY CAMS: both ask the one rule and show the one bar, each with both switches and the whole list. The 4.3" board goes by the place DRIVE's map is drawn from, is told of each
# card's list, and has the handheld's notes (src/manager_sound.h).
ahead = (folder / "manager_ahead_run.h").read_text()
maps = (root / "firmware/ws_c5_35/src/map_run.h").read_text()
assert "theScreen().mappedAhead(a->rule.city(),telling==lookout::ReaderAhead::Here,a->rule.toneDue());" in maps, "the handheld tells, with its tone"
ordered(ahead, "ReaderAhead rule{told,lookout::manager::aheadFreshMs};", "room->readers.card(header);", "lookout::manager::aheadFix(hand,now)", "{app.settings().mappedReaders(),app.settings().mappedCityCams()}", "app.mappedAhead(room->rule.city(),telling==ReaderAhead::Here,room->rule.toneDue());", "lights=lights || room->rule.toneDue();")
assert "    if(!room)return;\n    const auto telling=" in ahead, "neither switch alone stops the other's"
assert "wanted{list && list->cameras && set.mappedReaders(),list && list->police && set.mappedCityCams()};" in maps and "a->readers.card(readers?*readers:" in maps, "the handheld's two switches, and its whole list"
ordered(board, "aheadrun::list(card::cameras);", "aheadrun::begin();", "aheadrun::forget();", "aheadrun::step(*pages::app,page.heard(),millis());", "if(aheadrun::light())lamp.wake(millis());")
assert "way.from(&page.heard().route(),maps);" in board, "the map's place is the handheld's that is heard"
ordered(board, "told.readers=pages::app->mappedTones();told.cities=pages::app->mappedCityTones();", "falling[]={{1175,120},{0,60},{880,180}},low[]={{880,120}};",
        "case Tone::Reader: play({falling,3},told.volume);break;", "case Tone::City: play({low,1},told.volume);break;")
# A dimmed screen lights for the bar on both, the handheld's with the sound off or the volume at nothing too: by the loop, and not where
# the tones are played.
loop = handheld.split("\nvoid loop() {\n", 1)[1]
assert loop.count("if(const uint32_t mapped=theScreen().mappedTones()+theScreen().mappedCityTones();mapped!=mappedSeen){mappedSeen=mapped;backlight.wake(millis());}") == 1, "the handheld lights for the bar"
sounds = handheld.split("\nstatic void soundStep(bool tapped) {\n", 1)[1].split("\n}\n", 1)[0]
assert "mappedTones()" in sounds and "mappedCityTones()" in sounds and "backlight" not in sounds, "the handheld's light waits for no sound"
# Two notes falling for a plate reader, one low one for a city camera, a reader's first, and none with SOUND off or the volume at nothing.
ordered(sounds, "falling[]={{1175,120},{0,60},{880,180}},low[]={{880,120}};", "if(tones!=tonesHeard || city!=cityHeard) {", "const bool reader=tones!=tonesHeard;",
        "owed=!s.sound() || !volume?skateboard::core::TonePattern{}:reader?skateboard::core::TonePattern{falling,3}:skateboard::core::TonePattern{low,1};",
        "if(owed.count && alerts==alertsHeard && warns==warnsHeard && !c5::ToneOut::playing()){c5::ToneOut::play(owed,volume);owed={};}")
# And both have the list with no map on the card: the 4.3" board reads it whatever was found, the handheld by handheld_maps_test.cpp.
assert "static void mapsRead() {\n    if(keptCameras)keptCameras->card(card::cameras);" in board and "\n    aheadrun::list(card::cameras);\n" in board, "the 4.3\" board's list needs no map"

# The holder's own list and CLIENTS (src/told_things.h): the table itself is tried against no list on either board, the pages hold it against
# his, and each board writes such a one to its match log by the same call as one of PROBES.
assert "clientTrackerAt->watch(" not in handheld and "clients->watch(" not in board, "Lookout's own list is not tried against CLIENTS"
assert "feeds.clients=&clientTrackerAt->store();" in handheld and "feeds.clients=&clients->store();" in board, "the pages have the table"
ordered(handheld, "probeTrackerAt->onMarked(matchlog::prober,nullptr);", "theScreen().onOwnClient(matchlog::prober,nullptr);")
ordered(board, "probers->onMarked(clientMatch,nullptr);", "app->onOwnClient(clientMatch,nullptr);")
# What the board overhears has passed no lock: with a key it takes none of it, before anything reads it.
heard = board.split("static void overheard(", 1)[1].split("\n}\n", 1)[0]
assert heard.index("if(Radio::door().hasKey() || Radio::door().isClosed())return;") < min(heard.index(w) for w in ("watched(frame", "managed(frame", "taken(frame"))
lent = (folder / "manager_lend_run.h").read_text()
assert "stranger=keyed && nodes[i].live && !Radio::door().knowsNode(nodes[i].id)" in lent and lent.index(".stranger=") < lent.index("follow.step("), "a node without the key is not told what is being found"
print("4.3\" board wiring: pass")
