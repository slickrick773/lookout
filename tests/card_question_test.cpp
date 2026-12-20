// The short question asked of the card slot, against stand-in cards. The cards are models:
// what they stand for is read from the card library's own start-up, not measured on a card.
#include "card_question.h"
#include <cassert>
#include <deque>
using lookout::CardAnswer;
using lookout::CardQuestion;
using lookout::MountBackoff;

struct Slot {
    enum Kind {
        EmptyHigh,     // No card, the line pulled up.
        EmptyLow,      // No card, nothing holding the line up.
        Prompt,        // Answers each command at once.
        NeedsRest,     // Takes no command for restMs after it has answered a reset.
        SlowToSelect,  // Holds the line at nought for three bytes after select, and hears nothing meanwhile.
        DeafFirst,     // Does not answer the first reset it is sent.
        HalfIn,        // Answers a reset and never the pattern.
        Old            // From before the pattern question: calls it illegal.
    };
    Kind kind;uint32_t restMs=0;
    uint64_t us=0,restUntil=0;bool selected=false;unsigned clocksHigh=0,busyBytes=0,got=0,resets=0,rests=0,bytes=0;
    uint8_t frame[6]{};std::deque<uint8_t> out;
    explicit Slot(Kind k,uint32_t rest=0) : kind(k),restMs(rest) {}

    void select(bool on) {
        if(on && !selected && kind==SlowToSelect)busyBytes=3;
        selected=on;got=0;if(!on)out.clear();
    }
    void pause(uint32_t ms) {us+=1000ull*ms;if(ms>=CardQuestion::afterResetMs)++rests;}
    uint8_t transfer(uint8_t sent) {
        us+=20;++bytes;                                   // A byte at 400 kHz.
        if(kind==EmptyHigh)return 0xff;
        if(kind==EmptyLow)return 0x00;
        if(!selected){if(sent==0xff)clocksHigh+=8;return 0xff;}
        if(busyBytes){--busyBytes;return 0x00;}
        uint8_t reply=0xff;
        if(!out.empty()){reply=out.front();out.pop_front();}
        if(got || (sent&0xC0)==0x40){frame[got++]=sent;if(got==6){got=0;command();}}
        return reply;
    }
    void command() {
        if(clocksHigh<74)return;                          // Not yet awake.
        if(frame[0]==0x40) {
            if(++resets==1 && kind==DeafFirst)return;
            out={0xff,0x01};restUntil=us+1000ull*restMs;
        } else if(frame[0]==0x48) {
            if(kind==HalfIn || us<restUntil)return;
            if(kind==Old)out={0xff,0x05};
            else out={0xff,0x01,0x00,0x00,frame[3],frame[4]};
        }
    }
};

// The question as it was asked before: ten bytes of clocks, no wait for the card, the pattern
// question straight behind the reset.
static bool hasty(Slot& bus) {
    static constexpr uint8_t reset[]={0x40,0,0,0,0,0x95},condition[]={0x48,0,0,0x01,0xAA,0x87};
    for(int attempt=0;attempt<3;++attempt) {
        uint8_t reply[8],echo[10];
        bus.select(false);for(int i=0;i<10;++i)bus.transfer(0xff);
        bus.select(true);for(uint8_t byte:reset)bus.transfer(byte);for(uint8_t& byte:reply)byte=bus.transfer(0xff);
        bus.select(false);bus.transfer(0xff);
        if(!MountBackoff::answered(reply,sizeof reply))continue;
        bus.transfer(0xff);
        bus.select(true);for(uint8_t byte:condition)bus.transfer(byte);for(uint8_t& byte:echo)byte=bus.transfer(0xff);
        bus.select(false);bus.transfer(0xff);
        if(MountBackoff::echoed(echo,sizeof echo))return true;
    }
    return false;
}

int main() {
    // An empty slot, either way the line sits: silent, with no long pause, and the bus held
    // for well under the ten milliseconds the question is allowed.
    for(Slot::Kind kind:{Slot::EmptyHigh,Slot::EmptyLow}) {
        Slot slot(kind);
        assert(CardQuestion::ask(slot)==CardAnswer::Silent);
        assert(slot.rests==0 && slot.us<=6000 && slot.bytes<=150);
    }
    // A card that answers at once is heard by both, and the new question rests once.
    {Slot a(Slot::Prompt),b(Slot::Prompt);assert(hasty(a));assert(CardQuestion::ask(b)==CardAnswer::Talking && b.rests==1);}
    // A card that wants a moment after its reset: the question as it was never hears it,
    // however often it is asked; with the library's pause it answers at the first try.
    {
        Slot before(Slot::NeedsRest,5);
        for(int ask=0;ask<6;++ask){assert(!hasty(before));before.pause(5000);}
        Slot after(Slot::NeedsRest,5);
        assert(CardQuestion::ask(after)==CardAnswer::Talking && after.resets==1);
    }
    // A card that holds the line while it wakes to its select: heard once it is waited for.
    {Slot before(Slot::SlowToSelect),after(Slot::SlowToSelect);assert(!hasty(before));assert(CardQuestion::ask(after)==CardAnswer::Talking);}
    // A card deaf to its first reset answers the second try.
    {Slot slot(Slot::DeafFirst);assert(CardQuestion::ask(slot)==CardAnswer::Talking && slot.resets==2);}
    // An old card is a card.
    {Slot slot(Slot::Old);assert(CardQuestion::ask(slot)==CardAnswer::Talking);}
    // Half in: the reset is answered and the pattern never is. Told apart from silence, three
    // tries and no more, and a tenth of a second at the outside.
    {
        Slot slot(Slot::HalfIn);
        assert(CardQuestion::ask(slot)==CardAnswer::ResetOnly);
        assert(slot.resets==CardQuestion::tries && slot.rests==CardQuestion::tries && slot.us<=100000);
    }
    // A card that wants longer than the library itself leaves is not heard: the sixth-try rule
    // of mount_backoff.h is what finds it, and the count of half answers says so.
    {Slot slot(Slot::NeedsRest,25);assert(CardQuestion::ask(slot)==CardAnswer::ResetOnly);}
}
