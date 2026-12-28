#pragma once
#include <cstddef>
#include <cstring>
#include "skateboard/core/classic_heard.h"
namespace lookout {
// Bluetooth Classic devices a node handed over, waiting for the board's own next Bluetooth pass. One place for
// one address: the stronger reading stands, and a name or a class is not lost to a later word without one, nor a
// whole name to a shortened one. Plain C++; whoever holds one keeps two tasks from being in it at once.
template<std::size_t Most> class ClassicWaiting {
public:
    using Heard=skateboard::core::ClassicHeard;
    enum class Took : unsigned char {New,Repeat,NoRoom};
    Took take(const Heard& d) {
        std::size_t at=0;while(at<count_ && std::memcmp(held_[at].address,d.address,6))++at;
        if(at==Most)return Took::NoRoom;
        if(at==count_){held_[count_++]=d;return Took::New;}
        const Heard was=held_[at];Heard& now=held_[at];now=d;
        if(was.signalKnown && (!now.signalKnown || was.signal>now.signal)){now.signal=was.signal;now.signalKnown=true;}
        if(was.name[0] && (!now.name[0] || (now.shortenedName && !was.shortenedName))) {
            std::memcpy(now.name,was.name,sizeof now.name);now.shortenedName=was.shortenedName;
        }
        if(was.classKnown && !now.classKnown){now.deviceClass=was.deviceClass;now.classKnown=true;}
        return Took::Repeat;
    }
    // The first of them into `room`; what does not fit waits on.
    std::size_t give(Heard* room,std::size_t space) {
        const std::size_t n=count_<space?count_:space;
        for(std::size_t i=0;i<n;++i)room[i]=held_[i];
        for(std::size_t i=n;i<count_;++i)held_[i-n]=held_[i];
        count_-=n;return n;
    }
    void clear() {count_=0;}
    std::size_t size() const {return count_;}
private:
    Heard held_[Most];std::size_t count_=0;
};
}
