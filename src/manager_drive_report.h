#pragma once
// DRIVE's report on a board that follows a handheld's recording and writes files of its own (manager_record.h,
// manager_drive_files.h): what a handheld's own page is told of its own drive (drive_app.h, DriveReport), made
// from what the board's card task says of its files and what the followed handheld says of itself.
//   While that handheld is heard and says it records: RECOVERING when the card went from under the drive,
//   WAIT GPS and WAIT DATE while the handheld has no fix or no date (this board writes no row without its
//   place and time), WAIT CARD with no card in, COLLECTING until bytes of this drive's rows are on the
//   card, then RECORDING.
//   Once it no longer says so: FINISHING while this board's files are still open, or UNAVAILABLE if it is the
//   handheld that has gone quiet (the files wait thirty seconds for its word). With the files closed, the
//   finished drive: SAVED, SAVED WITH GAPS when a file is missing or anything was lost, NO FILES SAVED.
//   A drive's file numbers are its folder's, as FILES names a folder (card_folders.h).
//   One recording of the handheld's is one drive here even when the card went and came back under it and the
//   rows are in two folders: the page is given the last, and what was lost over the whole of it.
//   SCAN PLAN in force, and whether the drive itself made it BALANCE (manager_pace.h), is said at every stage.
// Pure: no card, no clock, no page. One caller, about once a second. Counts only.
#include "card_folders.h"
#include "drive_app.h"
#include "manager_drive.h"
#include "manager_drive_files.h"
#include "manager_figures.h"
#include <cstdint>
namespace lookout::manager {

class DriveReporter {
public:
    struct In {
        bool hand=false,says=false;            // A handheld is heard; it says it records.
        bool asking=false,askingRecord=false;  // This board asked it to start or to stop and waits for its word (manager_drive.h).
        bool waiting=false;                    // The page waits for a drive to finish (DriveApp::waitingForFinish).
        bool fixed=false,dated=false;          // That handheld's fix and date.
        int8_t card=-1;                        // 1 a card is in, 0 none, -1 not known.
        uint32_t cardNow=0;                    // Which card is in now.
        uint8_t pace=255;bool paceAuto=false;  // SCAN PLAN in force for the nodes (wifi_dwell.h; 255 not known), and whether the drive's speed made it so.
    };
    // A drive has been followed and the page has not been told how it ended.
    bool owed() const {return started_;}
    DriveReport step(const In& in,const DriveCard& files,const Figures::Shown& shown) {
        using Stage=DriveReport;
        DriveReport r;
        r.fixed=in.fixed;r.dated=in.dated;r.card=in.card;r.pace=in.pace;r.paceAuto=in.paceAuto;
        r.elapsed=shown.seconds;r.metres=shown.metres;r.wifiRows=shown.wifiRows;r.bleRows=shown.bleRows;
        const bool active=in.hand && in.says;
        if(active && !started_){started_=true;rowsBefore_=files.rowsLost;pointsBefore_=files.pointsLost;closedBefore_=files.closed;}
        if(started_){r.dropped=files.rowsLost-rowsBefore_;r.trackDropped=files.pointsLost-pointsBefore_;}
        if(in.asking)r.stage=in.askingRecord?Stage::Starting:Stage::Finishing;
        else if(active)
            r.stage=files.lost?Stage::Recovering:!in.fixed?Stage::WaitFix:!in.dated?Stage::WaitDate:in.card==0?Stage::WaitCard:
                    files.open && files.reached?Stage::Writing:Stage::Collecting;
        else if(started_ && files.open)r.stage=in.hand?Stage::Finishing:Stage::Unavailable;
        else if(started_ || in.waiting) {
            // Over. A drive no file was closed for (no card, or stopped before one was begun) has no numbers.
            if(started_ && files.closed!=closedBefore_) {
                if(files.rows)r.csv=files.number+folders::firstFolderId;
                if(files.track)r.track=files.number+folders::firstFolderId;
            }
            r.stage=r.csv<0 && r.track<0?Stage::Empty:r.csv<0 || r.track<0 || r.dropped || r.trackDropped?Stage::Partial:Stage::Saved;
            savedRows_=r.csv>=0;savedClosed_=files.closed;savedCard_=files.card;started_=false;
        }
        else r.stage=in.hand?Stage::Ready:Stage::Unavailable;
        // The saved drive's rows are on the card that is in now: the page says CHECK CARD of any other. The same card put
        // back counts as another until that drive was found on it.
        if(files.closed==savedClosed_)savedCard_=files.card;
        r.uploadable=savedRows_ && in.card==1 && in.cardNow==savedCard_;
        return r;
    }
private:
    bool started_=false,savedRows_=false;
    uint32_t rowsBefore_=0,pointsBefore_=0,closedBefore_=0,savedCard_=0,savedClosed_=0;
};
// What the page is told when the asking says to follow the handheld (manager_drive.h). As it was, but for a
// recording that has ended with a drive of this board's own still to be told of: the page then waits for it.
template<class App> void follow(App& app,const DriveAsker::Step& ask,const DriveReporter& reporter) {
    if(!ask.follow)return;
    if(!ask.recording && reporter.owed())app.driveFinishing();else app.driveFollows(ask.recording);
}

}
