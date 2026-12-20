#pragma once
#include "skateboard/core/journal.h"
#include <cstddef>
#include <cstdint>
// Lookout's journal policy: windows. Lookout runs until its power goes and has
// no sessions, so its journal is cut into windows, each a bookkeeping
// convenience and nothing more: opened at the first pass after the last one
// closed, closed once it is old enough or holds enough passes, whichever
// comes first. A window whose close record reached the card is sealed; one
// that was open when the power went is unsealed, and costs at most itself.
// Neither is ever called verified: a sealed window says the checkpoint was
// written and reads back consistent, and nothing about what the radio missed.
//
// The format and the writer are Skateboard's (skateboard/core/journal.h). This
// class decides when a window opens and closes and hands each line on; it
// knows no card and no clock. One caller at a time: where two tasks report
// passes, the caller takes turns.
namespace lookout {
class WindowJournal {
public:
    struct Settings {
        uint32_t windowMs=300000;                // Five minutes.
        uint32_t windowPasses=4096;
    };
    // Takes one whole line. False: there was no room for it, and it is as if it was never made.
    using Append=bool(*)(void* context,const char* line,std::size_t length);
    WindowJournal(Append append,void* context,Settings settings) : append_(append),context_(context),settings_(settings) {}
    WindowJournal(Append append,void* context) : WindowJournal(append,context,Settings{}) {}

    // Window numbers are `base` times ten thousand, plus one for each window since start. The
    // caller picks a base that differs from one start to the next.
    void base(uint32_t value) {base_=value;}
    // One pass from one source. Opens a window if none is open; first closes the open one, and
    // opens the next, if it is full or old.
    void pass(const char* source,const skateboard::core::PassCounts& counts,uint32_t nowMs) {
        using skateboard::core::JournalWriter;
        char line[JournalWriter::lineMost];
        if(writer_.isOpen() && (nowMs-openedMs_>=settings_.windowMs || passes_>=settings_.windowPasses)) {
            JournalWriter next=writer_;
            const std::size_t n=next.close(line,sizeof line);
            if(!n || !append_(context_,line,n)){++refused_;return;}      // No room for the close: this pass is not journalled, and the close is tried again.
            writer_=next;++closed_;
        }
        if(!writer_.isOpen()) {
            JournalWriter next=writer_;
            const std::size_t n=next.open(line,sizeof line,base_*10000u+opened_+1,nowMs);
            if(!n || !append_(context_,line,n)){++refused_;return;}
            writer_=next;++opened_;openedMs_=nowMs;passes_=0;
        }
        // A line that finds no room is not counted in the sequence, so the journal has no gap:
        // the pass is simply not in it, and is counted here.
        JournalWriter next=writer_;
        const std::size_t n=next.pass(line,sizeof line,source,counts);
        if(!n || !append_(context_,line,n)){++refused_;return;}
        writer_=next;++passes_;++written_;
    }
    uint32_t opened() const {return opened_;}
    uint32_t closed() const {return closed_;}
    uint32_t passesWritten() const {return written_;}
    uint32_t refused() const {return refused_;}                  // Lines that found no room.
    uint32_t window() const {return writer_.isOpen()?writer_.session():0;}

private:
    Append append_;void* context_;Settings settings_;
    skateboard::core::JournalWriter writer_;
    uint32_t base_=0,opened_=0,closed_=0,written_=0,refused_=0,openedMs_=0,passes_=0;
};
}
