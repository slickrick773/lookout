#pragma once
// The bar of a match with the holder's own list (MY LIST) that Lookout's own list has no place for. Not a notice and never in the
// line of them: it has the bar while that line is empty or waits under a mapped reader's bar (mapped_bar.h), and gives it up to
// the line at once. So the line is as it would be with no list of his, and nothing in it comes later or is lost for one of his.
//
// One is up and one waits, the newest; the rest are in ALERTS. One whose place was taken comes again when the line is empty, for
// what is left of its ten seconds, unless it has been up four seconds in all, as long as a plain notice is, or another waits.
// It makes no sound and no light by coming or coming again: that was as it was heard (told_things.h).
#include <cstdint>
namespace lookout {
class OwnBar {
public:
    static constexpr uint32_t showsMs=10000,enoughMs=4000;
    void tell(uint32_t key) {if(key!=key_ || !up_)next_=key;}
    bool up() const {return up_;}
    uint32_t key() const {return key_;}                    // The one that is up, or was and comes again.
    uint32_t waits() const {return next_?next_:up_?0:key_;}    // The one that comes up next.
    uint32_t id() const {return 0xC0000C00u|(count_&0x3FFu);}  // Which bar a finger went down on: like no notice's and no mapped reader's, and whole in its low twelve bits.
    // Not to be up again: read, or told in the line after all.
    void drop(uint32_t key) {
        if(next_==key)next_=0;
        if(key_==key){moved_=moved_ || up_;key_=0;up_=false;}
    }
    // `free`: nothing else has the bar. True if it has come or gone since it was last asked.
    bool step(bool free,uint32_t nowMs) {
        if(up_) {
            shownMs_+=nowMs-atMs_;atMs_=nowMs;
            if(!free || shownMs_>=showsMs){up_=false;moved_=true;}
        }
        if(!up_ && key_ && (next_ || shownMs_>=enoughMs))key_=0;
        if(!up_ && free) {
            if(!key_ && next_){key_=next_;next_=0;shownMs_=0;}
            if(key_){up_=moved_=true;atMs_=nowMs;++count_;}
        }
        const bool was=moved_;moved_=false;return was;
    }
private:
    uint32_t key_=0,next_=0,atMs_=0,shownMs_=0,count_=0;bool up_=false,moved_=false;
};
}
