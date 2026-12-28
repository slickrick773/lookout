#pragma once
// What a saved drive came to, for its page in FILES on a manager: the handheld's own page, answered the
// handheld's own way (its firmware's `drivefacts`), from this board's card. The drive's small file is read
// when there is a whole one; for a drive without, or when its TRACK is wanted, its track and its rows are read
// through a piece at a time (drive_summary.h, Reader), the track first, so the time and the distance are on
// the page at once. A drive being written now is not read: the page says it is being recorded.
//
// The card's task calls step() once a turn, so its writers have the card between pieces. What the page shows
// is handed over by copy (facts(), route()): the page's task draws from its own.
// No clock of its own and no radio. One caller: the card's task.
#include "manager_card.h"
#include "drive_summary.h"
#include <fcntl.h>
namespace lookout::manager {
// Which of the page's askings has been answered, and from which mount of the card (CardGate::generation()).
// The drive on show is read again when the page asks anew, and when another mount is in: the same number on
// another card is another drive, and on the same card put back its files may have been changed.
class DriveAsked {
public:
    bool due(uint32_t asking,uint32_t card) const {return asking!=asking_ || card!=card_;}
    void answering(uint32_t asking,uint32_t card) {asking_=asking;card_=card;}
    uint32_t asking() const {return asking_;}
private:
    uint32_t asking_=0,card_=0;
};
class DriveRead {
public:
    using Facts=FilesApp::DriveFacts;
    static constexpr std::size_t pieceBytes=16384;
    // Drives asked about; of them answered from the small file alone, read through, and failed. Pieces read.
    struct Counts {uint32_t asked=0,fromSummary=0,readThrough=0,failed=0,pieces=0,bytes=0;};
    // `things`, `route` and `piece` (pieceBytes of it) are the caller's, in external memory on the board.
    DriveRead(const char* root,drives::Distinct* things,drives::Route* route,char* piece)
        : root_(root),route_(route),piece_(piece),none_(nullptr,0),reader_(things?*things:none_),able_(things && things->ready() && route && piece) {}
    // The page asks about a drive. `track`: its files are wanted read whatever its small file says.
    // `recording`: the drive being written now, or -1. `list`: what the marks on its way are told by.
    void start(int number,bool track,int recording,const skateboard::core::Watchlist* list) {
        stop();
        ++counts_.asked;own_={};routed_=false;
        if(number==recording){tell(Facts::BeingRecorded);return;}
        char path[cardfiles::pathRoom];
        if(cardfiles::drivePath(path,sizeof path,root_,number,"Summary.csv")) {
            const int file=::open(path,O_RDONLY);
            if(file>=0) {
                char text[drives::Summary::formatRoom+64];
                const ssize_t got=::read(file,text,sizeof text);
                ::close(file);
                if(got>0 && own_.parse(text,static_cast<std::size_t>(got)) && !track){++counts_.fromSummary;tell(Facts::Ready,100,&own_);return;}
            }
        }
        total_=done_=0;found_=0;
        for(int i=0;i<2;++i) {
            struct stat facts{};
            if(!cardfiles::drivePath(path,sizeof path,root_,number,leaf(i))){fail();return;}
            if(stat(path,&facts)==0){if(S_ISREG(facts.st_mode)){found_|=static_cast<uint8_t>(1<<i);total_+=static_cast<uint64_t>(facts.st_size);}}
            else if(errno!=ENOENT && errno!=ENOTDIR){fail();return;}
        }
        if(!found_){tell(Facts::NoFiles);return;}
        if(!able_){fail();return;}
        reader_.route(route_,list);reader_.clear();
        number_=number;part_=0;reading_=true;routed_=true;toldAt_=0;
        tell(Facts::Reading,0,&own_);
    }
    // One piece of the drive being read. `nowMs` is the caller's clock: the page is told once a second.
    void step(uint32_t nowMs) {
        if(!reading_)return;
        if(file_<0) {
            while(part_<2 && !(found_&(1<<part_)))++part_;
            if(part_==2){const auto known=figures();reading_=false;++counts_.readThrough;tell(Facts::Ready,100,&known,true);return;}
            char path[cardfiles::pathRoom];
            if(cardfiles::drivePath(path,sizeof path,root_,number_,leaf(part_)))file_=::open(path,O_RDONLY);
            if(file_<0)fail();
            return;
        }
        const ssize_t got=::read(file_,piece_,pieceBytes);
        if(got<0){fail();return;}
        ++counts_.pieces;counts_.bytes+=static_cast<uint32_t>(got);done_+=static_cast<uint64_t>(got);
        if(part_)reader_.sightings(piece_,static_cast<std::size_t>(got));else reader_.track(piece_,static_cast<std::size_t>(got));
        if(static_cast<std::size_t>(got)<pieceBytes){::close(file_);file_=-1;reader_.fileDone();++part_;}
        if(nowMs-toldAt_>=1000 || !toldAt_) {
            toldAt_=nowMs?nowMs:1;
            const auto known=figures();
            tell(Facts::Reading,total_?static_cast<uint8_t>(std::min<uint64_t>(99,done_*100/total_)):0,&known);
        }
    }
    // The page has left, with the card in: no file of this is left open.
    void stop() {if(file_>=0)::close(file_);file_=-1;reading_=false;}
    // The card has gone from under it: its file is forgotten, not closed (the unmount frees it, the number may
    // be another file's by then, and a lost card is sent nothing more). What was read is of a card no longer
    // in, so the page is told there is none; the drive is asked about again on the next mount (DriveAsked).
    void forget() {file_=-1;reading_=false;routed_=false;own_={};tell(Facts::NoCard);}
    bool reading() const {return reading_;}
    // What is known now; the way driven goes with it when routed(). moved() goes up with each change.
    const Facts& facts() const {return facts_;}
    bool routed() const {return routed_ && (facts_.state==Facts::Reading || facts_.state==Facts::Ready);}
    const drives::Route& route() const {return *route_;}
    uint32_t moved() const {return moved_;}
    const drives::Reader& reader() const {return reader_;}
    const Counts& counts() const {return counts_;}
private:
    static const char* leaf(int part) {return part?"Sightings.csv":"Track.gpx";}
    // The figures to show: the drive's own when it left some, or else what has been counted so far.
    drives::Summary figures() const {return own_.recorded?own_:reader_.summary();}
    void fail() {stop();++counts_.failed;tell(Facts::Failed);}
    void tell(Facts::State state,uint8_t percent=0,const drives::Summary* summary=nullptr,bool whole=false) {
        facts_.state=state;facts_.percent=percent;facts_.summary=summary?*summary:drives::Summary{};facts_.whole=whole;facts_.route=nullptr;
        ++moved_;
    }
    const char* root_;drives::Route* route_;char* piece_;
    drives::Distinct none_;drives::Reader reader_;bool able_;
    drives::Summary own_{};Facts facts_{};uint32_t moved_=0,toldAt_=0;Counts counts_;
    int number_=-1,file_=-1,part_=0;bool reading_=false,routed_=false;uint8_t found_=0;uint64_t total_=0,done_=0;
};
// With no card (lost just now, or out when the page was opened) the asking current now is the one answered, and
// with NoCard: one made just before the loss, which no read had begun for, is told so too. `card` is the last
// mount, so the next one is due.
inline void driveNoCard(DriveRead& read,DriveAsked& asked,uint32_t asking,uint32_t card) {asked.answering(asking,card);read.forget();}
}
