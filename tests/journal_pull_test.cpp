// The journal across a card pull, through a file that behaves as the card library's does:
// a write lands in the file's own buffer and says yes, and a flush says nothing either way.
// A sync that takes the flush's silence for success loses the records flushed while the card
// was out: the storage owner lets them go as safe, and they are in neither file. A sync that
// reads the flush's error (src/flush_check.h) keeps them, and the files read as one journal.
// The card and the file are stand-ins; the owner, the windows and the reader are the product's.
#include "flush_check.h"
#include "window_journal.h"
#include "skateboard/core/storage_owner.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
using lookout::WindowJournal;
using namespace skateboard::core;

namespace {
// `marked`: another writer has found the card gone and said so for all (src/card_loss.h). On
// the board that is the recording, some three seconds after the card leaves.
struct Card {bool in=true,marked=false;std::vector<std::string> files;};
constexpr uint32_t markedAfterMs=3500;
// The library's file: bytes wait in its buffer until a flush, or until the buffer is full.
struct LibraryFile {
    static constexpr std::size_t bufferBytes=4608;
    Card* card=nullptr;int number=-1;std::string waiting;
    std::size_t write(const uint8_t* bytes,std::size_t count) {
        if(waiting.size()+count>bufferBytes && !push())return 0;
        waiting.append(reinterpret_cast<const char*>(bytes),count);return count;
    }
    void flush() {push();}                                // Says nothing: the error number is all it leaves.
private:
    bool push() {
        if(!card->in){errno=EBADF;waiting.clear();return false;}
        card->files[static_cast<std::size_t>(number)]+=waiting;waiting.clear();return true;
    }
};
struct Writer : LogSink {
    Card& card;bool reads;LibraryFile file;bool dead=true;
    Writer(Card& c,bool readsTheFlush) : card(c),reads(readsTheFlush) {}
    bool write(const uint8_t* bytes,std::size_t count) override {
        if(card.marked)return false;
        return !dead && file.write(bytes,count)==count?true:(dead=true,false);
    }
    bool sync() override {
        if(!reads){if(dead)return false;file.flush();return true;}   // As it was.
        if(card.marked || dead)return false;
        if(lookout::flushReached(file))return true;
        dead=true;return false;
    }
    bool restart() override {
        card.marked=false;                                // The mount is given up once, for all.
        if(!card.in)return false;
        card.files.emplace_back();file=LibraryFile{&card,static_cast<int>(card.files.size())-1,{}};dead=false;return true;
    }
};
bool take(void* context,const char* line,std::size_t length) {return static_cast<StorageOwner*>(context)->append(line,length);}
PassCounts counts(uint32_t heard) {
    PassCounts c{};c.heard=heard;c.kept=heard-3;c.over=3;c.updated=heard-5;c.added=2;c.refused=0;
    return c;
}
struct Outcome {unsigned rejected=0,torn=0,passesRead=0,passesWritten=0,files=0;};
// Two minutes of passes at the handheld's pace, the card out from pullMs for ten seconds.
Outcome run(bool readsTheFlush,uint32_t pullMs) {
    Card card;Writer writer(card,readsTheFlush);
    static uint8_t ring[65536];
    StorageOwner owner(ring,sizeof ring,writer);
    WindowJournal journal(take,&owner);journal.base(7);
    writer.restart();
    for(uint32_t now=0;now<120000;now+=50) {
        card.in=now<pullMs || now>=pullMs+10000;
        if(now==pullMs+markedAfterMs)card.marked=true;
        if(now%3200==0)journal.pass("ble",counts(90),now);
        if(now%11000==0){journal.pass("networks",counts(95),now);journal.pass("clients",counts(8),now);journal.pass("probers",counts(6),now);}
        owner.service(now);
    }
    card.in=true;
    assert(owner.finish(120000));
    Outcome o;o.files=static_cast<unsigned>(card.files.size());o.passesWritten=journal.passesWritten();
    JournalReader reader;
    for(const auto& f:card.files){reader.beginFile();reader.feed(f.data(),f.size());reader.endFile();}
    reader.endStream();
    for(const auto& s:reader.sessions()) {
        if(s.verdict==JournalReader::Verdict::Rejected)++o.rejected;
        if(s.verdict==JournalReader::Verdict::Torn)++o.torn;
        o.passesRead+=s.passes;
    }
    assert(owner.droppedRecords()==0 && reader.orphans()==0);
    return o;
}
}

int main() {
    unsigned runs=0,lostBefore=0,missingBefore=0;
    for(uint32_t pull=20000;pull<60000;pull+=150) {
        ++runs;
        // As it was: some pulls fall between a write and its sync, and the window then has a gap.
        const Outcome before=run(false,pull);
        if(before.rejected){++lostBefore;missingBefore+=before.passesWritten-before.passesRead;}
        // Reading the flush: every pull leaves one journal, every pass in it, in two files.
        const Outcome after=run(true,pull);
        assert(after.rejected==0 && after.torn==0 && after.passesRead==after.passesWritten && after.files==2);
    }
    assert(lostBefore>0 && lostBefore<runs);
    std::printf("journal across a pull: %u pulls; a silent flush left a gap in %u, a read one in none\n",runs,lostBefore);
    (void)missingBefore;
}
