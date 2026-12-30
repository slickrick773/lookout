#!/usr/bin/env python3
"""Both boards look for the finished drive on a card put back (src/saved_card.h, whose rule saved_card_test.cpp runs).

Here: that each board calls it, from the card's task, with what it closed. Whole lines are compared, without comments."""
from pathlib import Path

root = Path(__file__).resolve().parent.parent


def lines(path):
    return [line.split("//")[0].strip() for line in (root / path).read_text(encoding="utf-8").splitlines()]


def follow(text, *wanted):
    """The lines are there once, one straight after another."""
    assert sum(text[i:i + len(wanted)] == list(wanted) for i in range(len(text))) == 1, wanted


hand = lines("firmware/ws_c5_35/src/main.cpp")
follow(hand, "return savedDriveCsv>=0 && savedDriveBytes && cardMounted && savedDrive.on(cardGeneration.load());")
follow(hand, "if(!cardMounted || recording.load() || recClosing.load())return;", "int64_t length=lookout::SavedCard::notThere;",
       "if(savedDrive.look(cardGeneration.load(),millis(),[&](int id) {")
follow(hand, "savedDriveCsv=report.csv;savedDriveBytes=report.csv>=0?recSink.closedBytes.load():0;",
       "savedDrive.closed(savedDriveCsv,savedDriveBytes,recSink.closedCard.load());")
follow(hand, "Sink::settleLoss();", "cardlist::service();", "::maprun::letGo();", "savedDriveLook();")

board = lines("firmware/s31_43c_manager/main/manager.cpp")
assert sum("savedDrive.closed(closedRows?closedNumber:-1,syncedLength,openedCard,triedLength);" in line for line in board) == 2     # Ended, and cut short.
follow(board, "const off_t end=lseek(file,0,SEEK_CUR);const uint32_t length=end>0?static_cast<uint32_t>(end):0;", "(safe?syncedLength:triedLength)=length;",
       "if(safe){rowsUnsynced=triedLength=0;cardmount::took(1,now);}")
follow(board, "triedLength=length;", "close(file);file=-1;drive.ended(outside());isOpen.store(false);")
assert sum("rowsUnsynced=syncedLength=triedLength=0;openedCard=cardmount::gate.generation();" in line for line in board) == 1
follow(board, "if(!wanted && file<0 && cardmount::usable() &&", "savedDrive.look(cardmount::gate.generation(),now,[](int n) {return cf::rowsLength(cardRoot,n);}))")
assert sum("says.card=savedDrive.where(cardmount::gate.generation());" in line for line in board) == 1
print("saved card wiring: both boards look once at a card put back, from the task that has the card")
