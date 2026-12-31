"""Check that both boards are wired to src/met_before.h, read from their firmware's source: a desk test cannot link that
without a board's SDK. The 4.3" board's own part is also run at the desk (tests/met_before_board_test.cpp); the handheld's is
read here alone. The 4.3" board's firmware is not in every copy of this repository."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]


def once(text, *parts):
    at = -1
    for part in parts:
        assert text.count(part) == 1, "expected once: " + part
        assert text.index(part) > at, "out of order: " + part
        at = text.index(part)


def between(text, begins, ends):
    assert text.count(begins) == 1, "expected once: " + begins
    return text.split(begins, 1)[1].split(ends, 1)[0]


main = (root / "firmware/ws_c5_35/src/main.cpp").read_text()
run = (root / "firmware/ws_c5_35/src/met_before_run.h").read_text()
# A recording begins with nothing remembered, under the lock its count of alerts is cleared under; it waits for the last one's to be written;
# its end is said before the recording is off.
begins = between(main, "static void setRecording(bool on) {", "\n}\n")
once(begins, "::metbefore::owing()", "recTold->clear();", "::metbefore::began();", "xSemaphoreGive(lock);", "::metbefore::ended();", "recording=false;")
# Each of the three places where the drive's own count takes a warning or an alert, and no other.
assert main.count("recTold->add(") == 3 and main.count("::metbefore::told(") == 3
once(main, "if(alert && recording && !lookout::met::leftOut(watchlist.label(which)))::metbefore::told(a,radio[0]=='B');", "if(recording && !lookout::met::leftOut(label))::metbefore::told(alert.address,", "!lookout::met::leftOut(e.label) &&")
# Where it is: each fix with its date that the track's own rule takes, before the card is asked to take it. When it began: once that is known.
once(between(main, "static void trackStep(const skateboard::gps::Position& p) {", "\n}\n"), "if(!recording || !trackOwner || !p.fix || !p.dated || !trackGate.worth(",
     "\n    ::metbefore::at(p.latitude,p.longitude);", "trackOwner->append(")
once(between(main, "static void driveStep(lookout::LookoutApp& screen,bool canPaint) {", "\n}\n"), "std::snprintf(recStarted,", "\n    if(active)::metbefore::known(recStarted);")
# Deleting is passed on for a file that is gone; the pages ask; its turn on the card comes after the recording's writers.
once(main, "if(ok)::metbefore::deleted(path);", "::metbefore::cardService();\n        ::maprun::cardService();", "feeds.metBefore=metbefore::ask;")
once(main, "lock=xSemaphoreCreateMutex();cardlist::guard", "::metbefore::begin();", 'xTaskCreate(task,"matchlog"')
# The file is added to, never emptied; read where it is asked for; and each call goes through to the shared part.
for part in ("f_open(maprun::theFile(),met::path,write?FA_WRITE|FA_OPEN_ALWAYS:FA_READ);",
             "return got==FR_OK?met::Opened::Yes:got==FR_NO_FILE || got==FR_NO_PATH?met::Opened::None:met::Opened::Failed;",
             "return f_lseek(maprun::theFile(),at)==FR_OK && f_read(maprun::theFile(),to,bytes,&got)==FR_OK && got==bytes;",
             "return f_lseek(maprun::theFile(),at)==FR_OK && f_write(maprun::theFile(),from,bytes,&put)==FR_OK && put==bytes;",
             "keeper(card,memory,told,table) {keeper.drive.room(keys);}", "if(at)held=new(at) Held(own);",
             "static void told(const uint8_t address[6],bool bluetooth) {if(held)held->keeper.drive.told(address,bluetooth);}",
             "static void began() {if(held)held->keeper.drive.began();}",
             "if(!held || !started[0] || !held->keeper.drive.wantsDate())return;\n    held->told.enter();held->keeper.drive.known(met::minutesOf(started));held->told.leave();\n}",
             "if(!held || !held->keeper.drive.wants(latitude,longitude))return;\n    held->told.enter();held->keeper.drive.at(latitude,longitude);held->told.leave();\n}",
             "if(!held)return;\n    held->told.enter();held->keeper.drive.ended(millis());held->told.leave();\n}",
             "held->told.enter();const bool owed=held->keeper.drive.owing(millis());held->told.leave();\n    return owed;",
             "if(!held){found.drives=0;return true;}\n    return held->keeper.ask(address,bluetooth,found);\n}",
             "static void deleted(const char* path) {if(held)held->keeper.deleted(path);}",
             "held->keeper.service(matchlog::cardMounted && !matchlog::cardLoss.lost(),matchlog::cardGeneration.load(),maprun::namesSettled() && !maprun::standBack(),began);",
             "static constexpr size_t most=2048;"):              # Records in the table at the most: 16 KB on this board.
    assert run.count(part) == 1, "expected once: " + part
# The map's shared file is never left open, and memory is taken only where the map and a recording keep theirs.
assert run.count("f_open(") == 1 and run.count("f_close(") == 1
take = between(run, "met::Record* take(size_t records) {", "\n    }")
once(take, "sizeof(maprun::Room)", "maprun::leaveFree", "maprun::recordingOwed()", "nullptr", "heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM)")
# DELETE OLD LOGS takes names that begin as a match log or an old alert log does: not this one.
for begins in ("skateboard_matches_", "alerts_"):
    assert begins in main and not "Met before.bin".startswith(begins)
assert "return xSemaphoreTake(handle,0)==pdTRUE;" in run       # The page never waits for the card's task.

folder = root / "firmware/s31_43c_manager/main"
if (folder / "manager.cpp").exists():
    board = (folder / "manager.cpp").read_text()
    met = (folder / "manager_met_run.h").read_text()
    once(board, "if(gone)metbefore::deleted(removeName);", "    metbefore::begin();\n",
         "        metbefore::cardGone();\n", "const bool followed=record.counts().places!=before;", "if(followed)metbefore::at(p);", "if(!lostUnder)metbefore::began();",
         "if(drive.open() || lostUnder){skateboard::core::wigle::Stamp at;if(record.stamp(now,at)){if(drive.open())drive.dated(at);metbefore::known(at);}}",
         "if(drive.open() || lostUnder)metbefore::told(a.text,length);", "if(drive.open() || lostUnder)metbefore::told(text,length);",
         "if(!wanted && file<0)metbefore::ended(now);",
         "metbefore::cardService(now,!reading && !cardput::active.load(std::memory_order_relaxed));", "feeds.metBefore=metbefore::ask;")
    assert board.count("drive.cardLost();lostUnder=true;") == 1 and board.count("metbefore::told(") == 2
    assert "return xSemaphoreTake(handle,0)==pdTRUE;" in met
for text in [run] + ([met] if (folder / "manager.cpp").exists() else []):
    said = [line for line in text.splitlines() if "printf(\"" in line and "EARLIER" in line]
    assert len(said) == 1 and "%s" not in said[0] and "%X" not in said[0]                 # Counts only.
print("met before wiring: pass")
