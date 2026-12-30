#pragma once
// The two files a manager leaves beside a drive's rows, in the drive's folder (manager_card.h): Track.gpx as
// the drive goes (manager_track.h) and Summary.csv once it is over (manager_tally.h). The rows themselves
// are the record's (manager_record.h) and are written by whoever owns it; this is told of each one kept.
//
// As the handheld: a track with no point makes no file; the closing line is written when the drive ends, so a
// track cut by a power loss lacks it, and each new drive gives the tracks before it their closing line
// (gpx_track.h, closeEarlier); the summary is tried once and a failed one is taken away, so that a drive has
// a whole summary or none, and FILES then reads the drive through.
// Points wait in `room` (external memory on the board) until flush(), which the caller makes with its own.
// A card that goes from under a drive (manager_mount.h): cardLost() forgets the track's file as it is and
// sends the card nothing more. The track then lacks its closing line, as one cut by a power loss does, and
// there is no summary.
// No clock and no radio. One caller: the card's task. Counts only.
#include "manager_card.h"
#include "manager_tally.h"
#include "manager_track.h"
#include <cerrno>
#include <fcntl.h>
namespace lookout::manager {
// What the card's task says of this board's own drive files, handed over whole to the task that draws
// (manager_drive_report.h makes DRIVE's report of it). The counts are since power on.
struct DriveCard {
    bool open=false;                       // A drive's rows file is open,
    bool reached=false;                    // and bytes of it are on the card.
    bool lost=false;                       // The card went from under an open drive and none has been opened since.
    int folder=-1;                         // The drive open now, or the last one.
    uint32_t metres=0;                     // Along that drive's track.
    uint32_t closed=0;                     // Drives closed.
    int number=-1;                         // Of the last closed: its folder,
    bool rows=false,track=false;           // whether rows of it are on the card and whether it has a track,
    uint32_t card=0;                       // and which card they are on (the count of mounts), as far as is known: one put back is looked at (saved_card.h).
    uint32_t rowsLost=0,pointsLost=0;      // Rows and track points that were not kept.
};
class DriveFiles {
public:
    // Track files made and bytes the card took of them; writes the card refused; earlier tracks given their
    // closing line; summaries written and not; points that did not reach the card, for want of room to wait in
    // or in a write the card refused; drives the card went from under.
    struct Counts {uint32_t tracks=0,trackBytes=0,trackErrors=0,closedEarlier=0,summaries=0,summariesFailed=0,pointsLost=0,cardsLost=0;};
    DriveFiles(const char* root,char* room,std::size_t size,drives::Distinct* things,drives::Distinct* told) : root_(root),room_(room),size_(room?size:0),tally_(things,told) {}
    bool open() const {return number_>=0;}
    int number() const {return number_;}
    // Whether the track's file is there and being written.
    bool trackOpen() const {return file_>=0;}
    // A drive's folder has been made and its rows begun. `outside`: see Tally.
    void began(int number,uint32_t nowMs,const Tally::Outside& outside) {
        number_=number;used_=0;waiting_=0;lost_=0;errorsBefore_=counts_.trackErrors;track_.began();tally_.began(nowMs,outside);
        // Back from the drive before this one: each track a power loss cut gets its ending.
        counts_.closedEarlier+=gpx::closeEarlier(static_cast<unsigned>(number),12,32,earlier_,[&](unsigned back) {
            char path[cardfiles::pathRoom];
            return cardfiles::drivePath(path,sizeof path,root_,number-static_cast<int>(back),"Track.gpx")?gpx::closeCut(path):gpx::Cut::Failed;
        });
    }
    // A Position frame the record took. `followed`: it is the handheld listened to (the record's `places`
    // moved); `recording`: it says it is recording.
    void position(const skateboard::core::nodelink::PositionNow& p,bool followed,uint32_t nowMs) {
        if(!open() || !followed)return;
        if(p.marks&skateboard::core::nodelink::Recording)tally_.word(nowMs);
        track_.said(p,nowMs,[&](const char* text,std::size_t length) {
            if(!room_ || used_+length>size_){++lost_;++counts_.pointsLost;return false;}
            std::memcpy(room_+used_,text,length);used_+=length;++waiting_;
            return true;
        });
    }
    void dated(const skateboard::core::wigle::Stamp& at) {tally_.dated(at);}
    void kept(const char* text,std::size_t length) {tally_.kept(text,length);}
    void matched(const char* text,std::size_t length) {tally_.matched(text,length);}
    // The points that wait, to the card; the file is made at the first. False when the card refused.
    bool flush() {
        refused_=false;
        if(!open() || !used_)return true;
        bool ok=true;errno=0;                                  // So that a write cut short for want of room reads as that.
        if(file_<0) {
            char path[cardfiles::pathRoom];
            if(cardfiles::drivePath(path,sizeof path,root_,number_,"Track.gpx"))file_=::open(path,O_WRONLY|O_CREAT|O_EXCL,0666);
            if(file_>=0){++counts_.tracks;ok=put(gpx::header,sizeof gpx::header-1);}
        }
        ok=file_>=0 && ok && put(room_,used_);
        if(file_>=0 && fsync(file_)!=0)ok=false;
        if(!ok){++counts_.trackErrors;counts_.pointsLost+=waiting_;refused_=file_>=0;}
        used_=0;waiting_=0;
        return ok;
    }
    // The last flush was refused by the card on a track that was open: a write or its sync, not a track that
    // could not be begun. The system's error number is the caller's to read at once.
    bool refused() const {return refused_;}
    // The card went from under the drive: nothing more is sent to it. The file is forgotten, not closed (the
    // unmount frees it), and the points that waited are lost.
    void cardLost() {
        if(!open())return;
        file_=-1;number_=-1;counts_.pointsLost+=waiting_;used_=0;waiting_=0;refused_=false;++counts_.cardsLost;
    }
    // The drive is over: the track closed, and what it came to written beside it when it can be told.
    // `outside`: as at began(), with the rows' own errors and losses added since.
    drives::Summary ended(const Tally::Outside& outside) {
        drives::Summary sum;
        if(!open())return sum;
        flush();
        if(file_>=0){if(!put(gpx::footer,sizeof gpx::footer-1))++counts_.trackErrors;fsync(file_);::close(file_);file_=-1;}
        Tally::Outside now=outside;now.cardErrors+=counts_.trackErrors-errorsBefore_;now.rowsLost+=lost_+track_.counts().notWritten;
        const int number=number_;number_=-1;
        if(!tally_.ready())return sum;
        sum=tally_.ended(track_.metres(),now);
        char text[drives::Summary::formatRoom],path[cardfiles::pathRoom];
        const std::size_t length=sum.format(text,sizeof text);
        bool written=false;
        if(length && cardfiles::drivePath(path,sizeof path,root_,number,"Summary.csv")) {
            const int file=::open(path,O_WRONLY|O_CREAT|O_EXCL,0666);
            if(file>=0) {
                written=::write(file,text,length)==static_cast<ssize_t>(length);
                written=fsync(file)==0 && written;
                written=::close(file)==0 && written;
                if(!written)unlink(path);
            }
        }
        ++(written?counts_.summaries:counts_.summariesFailed);
        return sum;
    }
    const Track& track() const {return track_;}
    const Tally& tally() const {return tally_;}
    const Counts& counts() const {return counts_;}
private:
    bool put(const char* text,std::size_t length) {
        if(::write(file_,text,length)!=static_cast<ssize_t>(length))return false;
        counts_.trackBytes+=static_cast<uint32_t>(length);
        return true;
    }
    const char* root_;char* room_;std::size_t size_,used_=0;
    Track track_;Tally tally_;gpx::EarlierWalk earlier_;
    int number_=-1,file_=-1;uint32_t lost_=0,waiting_=0,errorsBefore_=0;bool refused_=false;Counts counts_;
};
}
