#pragma once
// Which card the finished drive is on. A board counts every mount as another card, as anything may have been done to
// one that was out. So of a drive whose card was only taken out and put back, DRIVE said CHECK CARD until the next
// drive. Now the card that is in is looked at once: the drive's own file, there under its number and as long to the byte
// as when it was closed, is that drive. Anything else stays CHECK CARD.
// No clock and no card of its own. closed() from the one task that closes drives, look() from the card's task, on() from
// any: a drive closed while another is being looked for is never taken for the one that was found.
#include <atomic>
#include <cstdint>
namespace lookout {
class SavedCard {
public:
    static constexpr int64_t notThere=-1,notKnown=-2;      // What a look can say in place of a length: no such file, or the card gave no answer.
    static constexpr unsigned mostTries=5;                 // For one drive on one card, while there is no answer,
    static constexpr uint32_t tryEveryMs=1000;             // this far apart.
    // A drive is closed: its number, its rows' length on the card, and which card. No number, or nothing on the card: none to look for.
    // `orBytes` is the length a write the card refused was to bring it to: a refusal can be the answer alone, with the write made.
    void closed(int number,uint32_t bytes,uint32_t card,uint32_t orBytes=0) {
        number_.store(number);bytes_.store(bytes);orBytes_.store(orBytes);card_.store(card);
        drive_.fetch_add(1);                               // Last, so that a look begun before belongs to the drive before.
    }
    bool on(uint32_t card) const {return card_.load()==card || (foundFor_.load()==drive_.load() && foundOn_.load()==card);}
    // Which card it is on, as far as is known, for a page that compares: `card`, once it was found there.
    uint32_t where(uint32_t card) const {return on(card)?card:card_.load();}
    // `card` is the one that is in. size(number) is asked only when there is something to find out. True when it was asked.
    template<class Size> bool look(uint32_t card,uint32_t now,Size size) {
        const uint32_t drive=drive_.load();const int number=number_.load();const uint32_t bytes=bytes_.load(),orBytes=orBytes_.load();
        if(number<0 || (!bytes && !orBytes) || on(card))return false;
        if(drive!=lookedFor_ || card!=lookedOn_){lookedFor_=drive;lookedOn_=card;tries_=0;}
        if(tries_>=mostTries || (tries_ && now-triedAt_<tryEveryMs))return false;
        const int64_t length=size(number);
        triedAt_=now;tries_=length==notKnown?tries_+1:mostTries;
        if(length>0 && (length==static_cast<int64_t>(bytes) || length==static_cast<int64_t>(orBytes))){foundOn_.store(card);foundFor_.store(drive);}
        return true;
    }
private:
    std::atomic<int> number_{-1};
    std::atomic<uint32_t> bytes_{0},orBytes_{0},card_{0},drive_{0},foundFor_{0},foundOn_{0};
    uint32_t lookedFor_=0,lookedOn_=0,triedAt_=0;unsigned tries_=0;     // The card's task's own.
};
}
