#pragma once
// The card of a board that owns its slot (the 4.3" board's SD host), put in late, pulled or swapped while the
// board runs. The handheld's own rules (mount_backoff.h, card_loss.h, the kit's storage_health.h), for a slot
// with no card-detect line and no short question to ask an empty one:
//   - no card mounted: a whole mount attempt when the backoff says: at once after a start or a loss, then
//     one, two and four seconds on, and every five after that;
//   - a card mounted: the first write or sync it refuses marks it lost for every writer, and none sends it
//     anything more (card_loss.h). While nothing is written it is asked how it is every two seconds, and two
//     asks unanswered in a row mark it lost the same;
//   - lost: every file is let go and the card unmounted, and it is looked for again as above.
// Each mount is counted, and that count is which card is in: a file, a number or a name from one mount means
// nothing after the next, even when it is the same card put back.
// What the pages are told: a card is in or it is not, and an error (the header's card mark, as the handheld's)
// while a card that was in cannot be mounted, or while a writer that was refused has not been taken a write
// since. A new mount is a new start for every writer.
// CardWatch is the card task's alone. CardGate is how another task uses the card without the card being
// unmounted under it. Pure: no card, no clock. Counts only.
#include "card_loss.h"
#include "mount_backoff.h"
#include "skateboard/core/storage_health.h"
#include <atomic>
#include <cerrno>
#include <cstdint>
namespace lookout::manager {

// A task that is not the card's own asks to come in before it touches the card and goes out after. The card's
// task shuts the gate before it unmounts and waits until nobody is in. A file opened inside is closed inside:
// one kept across two visits is used again only while generation() is what it was at its opening, and after
// that is forgotten, not closed (the number may be another file's by then).
class CardGate {
public:
    bool enter() {
        inside_.fetch_add(1);
        if(open_.load())return true;
        inside_.fetch_sub(1);
        return false;
    }
    void leave() {inside_.fetch_sub(1);}
    // The card's task: a card has been mounted; no one else is to come in; whether anyone still is.
    void opened() {generation_.fetch_add(1);open_.store(true);}
    void shut() {open_.store(false);}
    bool empty() const {return inside_.load()==0;}
    bool isOpen() const {return open_.load();}
    uint32_t generation() const {return generation_.load();}
private:
    std::atomic<uint32_t> inside_{0},generation_{0};std::atomic<bool> open_{false};
};

// What a task read once from a card and keeps (the map packs' manifests, the makers' names): which mount it
// was read from. It is read again when another mount is in, the same card put back or another, and only by a
// task that is inside the gate: one that could not get in keeps what it has and asks at its next turn. Before
// any mount there is nothing to read. One task's own.
// A read that the card cut short while it was still mounted (an open it refused, not a file that is not there)
// is not a read of that mount: it is tried again, `retriesMost` times and `retryMs` apart, and after that what
// was read is kept as it is until another mount. Both are design figures, not measured. A read left because
// the card went is not counted: nothing is asked of a card that is out, and the next mount is another read.
class CardRead {
public:
    static constexpr uint32_t retriesMost=3,retryMs=2000;
    // An open that failed because the file or its folder is not there is an answer; any other is the card's fault.
    static bool absent(int error) {return error==ENOENT || error==ENOTDIR;}
    bool stale(uint32_t generation) const {return generation!=from_;}
    // Whether to read now: not read from this mount, and not tried of late nor too often.
    bool due(uint32_t generation,uint32_t nowMs) const {
        if(!stale(generation))return false;
        if(generation!=tried_ || !tries_)return true;
        return tries_<=retriesMost && nowMs-triedMs_>=retryMs;
    }
    void readFrom(uint32_t generation) {from_=generation;++reads_;}
    void cutShort(uint32_t generation,uint32_t nowMs) {if(generation!=tried_){tried_=generation;tries_=0;}++tries_;triedMs_=nowMs;++cut_;}
    bool givenUp(uint32_t generation) const {return stale(generation) && generation==tried_ && tries_>retriesMost;}
    uint32_t from() const {return from_;}
    uint32_t reads() const {return reads_;}
    uint32_t cut() const {return cut_;}                // Reads cut short, of every mount.
private:
    uint32_t from_=0,reads_=0,tried_=0,tries_=0,triedMs_=0,cut_=0;
};

class CardWatch {
public:
    enum class Do : uint8_t {Nothing,Mount,Ask,LetGo};
    static constexpr uint32_t askEveryMs=2000;             // A card nothing is being written to is asked this often,
    static constexpr unsigned unansweredMost=2;            // and is lost after this many asks unanswered in a row.
    static constexpr unsigned writers=7,asker=7;           // Writers are numbered below this; this is the asking itself (card_loss.h).
    // Whole mount attempts and those that mounted; asks and those unanswered; cards lost to a refused write, and to the asking.
    struct Counts {uint32_t attempts=0,mounts=0,asks=0,unanswered=0,lostToWrite=0,lostToAsk=0;};
    // What the card's task is to do now.
    Do next(uint32_t now) const {
        if(!in_)return retry_.due(now)?Do::Mount:Do::Nothing;
        return loss_.lost()?Do::LetGo:now-heardAt_>=askEveryMs?Do::Ask:Do::Nothing;
    }
    // A whole mount attempt was made, and how it went.
    void mounted(uint32_t now) {
        in_=true;retry_.mounted();health_.mounted();loss_.givenUp();heardAt_=now;unanswered_=0;++counts_.attempts;++counts_.mounts;
        for(unsigned w=0;w<writers;++w)health_.recovered(w);
    }
    void mountFailed(uint32_t now) {retry_.failed(now);health_.mountFailed();++counts_.attempts;}
    // The card took a writer's write and its sync: it is there, and need not be asked yet.
    void took(unsigned writer,uint32_t now) {heardAt_=now;unanswered_=0;health_.recovered(writer);}
    // It was asked how it is.
    void asked(bool answered,uint32_t now) {
        ++counts_.asks;heardAt_=now;
        if(answered){unanswered_=0;return;}
        ++counts_.unanswered;
        if(++unanswered_>=unansweredMost && in_ && !loss_.lost()){loss_.failed(asker,0,0);++counts_.lostToAsk;}
    }
    // A writer's write or sync was refused: the card is lost for all of them. The first to say so is the one remembered.
    void refused(unsigned writer,unsigned stage,int error) {
        if(!in_ || loss_.lost())return;
        health_.failed(writer);loss_.failed(writer,stage,error);++counts_.lostToWrite;
    }
    // A writer could not begin its file on a card that is in (full, or a folder that cannot be made): an error
    // to show, and no reason to take the card for gone.
    void notBegun(unsigned writer) {if(in_ && !loss_.lost())health_.failed(writer);}
    // Every file has been let go and the card unmounted: it is looked for again at once.
    void letGo() {in_=false;loss_.givenUp();health_.unmounted();unanswered_=0;}
    // A card is mounted and no writer has been refused: files may be opened and written.
    bool usable() const {return in_ && !loss_.lost();}
    bool mountedNow() const {return in_;}
    bool error() const {return health_.state()==skateboard::core::StorageHealth::State::Error;}
    uint32_t waitMs() const {return retry_.wait();}
    const CardLoss& loss() const {return loss_;}
    const Counts& counts() const {return counts_;}
private:
    MountBackoff retry_;CardLoss loss_;skateboard::core::StorageHealth health_;
    bool in_=false;uint32_t heardAt_=0;unsigned unanswered_=0;Counts counts_;
};

}
