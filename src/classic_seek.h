#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include "skateboard/core/node_link.h"

// FIND on a Bluetooth Classic device, quicker. Such a device says nothing until an inquiry asks, and an ESP32-S31-Zero
// inquires for five seconds in every third pass: a reading about every twelve seconds. While a board has FIND open on one,
// it says which at each of that node's Hellos (Skateboard's core/node_link.h: a Lend, LendClassic). The node then inquires
// in every pass and ends each inquiry once that device has answered, so a reading comes as soon as the device gives one. An
// inquiry it does not answer runs its whole length, as before: a shorter one would miss devices that answer late.
// A node from before this leaves the word and goes on as it did.
namespace lookout::classicseek {
namespace link=skateboard::core::nodelink;
constexpr uint8_t leaseSeconds=20;              // Longer than two of a node's longest passes; with FIND closed it runs out by itself.
constexpr uint32_t wholeMs=5200,leastMs=1200;   // An inquiry that is not answered, and the least of one that is: low energy is listened for beside it.

// The board's: what to say to a node that inquires, before its Assign. Zero if it is not one, or nothing is wanted. `stranger`: this
// board has a key and the node has not used it. It is told nothing: the word names what is being found, and would go to it in the clear.
inline std::size_t word(uint8_t* out,std::size_t room,uint8_t network,const uint8_t node[3],const link::Plan& plan,bool wanted,const uint8_t target[6],bool stranger) {
    if(stranger || !wanted || !plan.bluetooth || !plan.inquire)return 0;
    link::LendAsk a;a.asking=1;a.purpose=link::LendClassic;a.leaseSeconds=leaseSeconds;std::memcpy(a.target,target,6);
    return link::writeLend(out,room,network,node,a);
}

// The node's. Whose frame it is, is the firmware's to know.
class Seek {
public:
    void asked(const link::LendAsk& a,uint32_t now) {
        if(a.purpose==link::LendStop){on_=false;return;}
        if(a.purpose!=link::LendClassic)return;
        if(!on_ || std::memcmp(target_,a.target,6))found_=false;
        on_=true;until_=now+a.leaseSeconds*1000u;std::memcpy(target_,a.target,6);
    }
    bool on(uint32_t now) {if(on_ && int32_t(now-until_)>=0)on_=false;return on_;}
    void stop() {on_=false;}
    void begins() {found_=false;}               // An inquiry begins.
    void answered(const uint8_t from[6]) {if(on_ && !std::memcmp(from,target_,6)){found_=true;++answers_;}}
    bool enough(uint32_t gone) const {return gone>=wholeMs || (on_ && found_ && gone>=leastMs);}
    uint32_t answers() const {return answers_;}
private:
    uint8_t target_[6]{};uint32_t until_=0,answers_=0;bool on_=false,found_=false;
};
}
