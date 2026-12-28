// When a board's settings are written to its store (firmware/s31_43c_manager): two seconds after the last
// change, so stepping a value up and up is one write. A write the store refused is tried again ten seconds
// on, and is not called saved meanwhile. The handheld's firmware has the same rule, with more around it.
#pragma once
#include <cstdint>
namespace lookout::manager {
class Keeper {
public:
    static constexpr uint32_t quietMs=2000,retryMs=10000;
    // What the pages hold once the store has been read: that is what is saved.
    void loaded(uint32_t revision) {saved_=seen_=revision;}
    // Whether `revision` is to be written now.
    bool due(uint32_t revision,uint32_t nowMs) {
        if(revision!=seen_){seen_=revision;changedAt_=nowMs;}
        if(revision==saved_ || nowMs-changedAt_<quietMs)return false;
        return !failed_ || nowMs-triedAt_>=retryMs;
    }
    void wrote(bool ok,uint32_t revision,uint32_t nowMs) {
        failed_=!ok;triedAt_=nowMs;
        if(ok){saved_=revision;++writes_;}else ++refused_;
    }
    uint32_t writes() const {return writes_;}
    uint32_t refused() const {return refused_;}
private:
    uint32_t saved_=0,seen_=0,changedAt_=0,triedAt_=0,writes_=0,refused_=0;
    bool failed_=false;
};
} // namespace lookout::manager
