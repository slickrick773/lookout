#pragma once
#include <cstdint>
#include "mount_backoff.h"

namespace lookout {
// The short question of mount_backoff.h as a conversation, over any bus that can raise and
// lower the card's select line, move a byte and wait: the board's, or a stand-in at the desk.
//
// It follows the card library's own first steps, because a card can mount on a whole attempt
// and still not answer a hastier question (a handheld, 2026-12-12: 21 asked, none
// answered, the card found only by the sixth-try rule, 22 s after it was lost). Which of the
// differences that card minded is not known, so all three are taken up:
//   - twenty bytes of clocks before the reset command, where there were ten;
//   - the card is waited for, select low, until it lets the line go, before each command;
//   - 20 ms between the reset command and the pattern question, as the library leaves.
// An empty slot still costs only the clocks and three unanswered resets: the 20 ms is spent
// only once something has answered a reset.
enum class CardAnswer : uint8_t {
    Silent,      // Nothing answered the reset command.
    ResetOnly,   // "Idle" came back, but the pattern did not: a card half in, noise, or a card not ready.
    Talking      // The pattern came back, or an old card called the question illegal.
};

struct CardQuestion {
    static constexpr unsigned tries=3,clockBytes=20,readyBytes=8;
    static constexpr uint32_t betweenTriesMs=1,afterResetMs=20;

    // Select low, then clock until the card stops holding the line at nought. A line that
    // stays there is an empty slot with nothing pulling it up, or a card still busy.
    template<typename Bus> static bool ready(Bus& bus) {
        bus.select(true);
        for(unsigned i=0;i<readyBytes;++i)if(bus.transfer(0xff)!=0x00)return true;
        return false;
    }
    template<typename Bus> static void release(Bus& bus) {bus.select(false);bus.transfer(0xff);}

    template<typename Bus> static CardAnswer ask(Bus& bus) {
        static constexpr uint8_t reset[]={0x40,0,0,0,0,0x95},condition[]={0x48,0,0,0x01,0xAA,0x87};
        CardAnswer best=CardAnswer::Silent;
        for(unsigned attempt=0;attempt<tries;++attempt) {
            if(attempt)bus.pause(betweenTriesMs);
            bus.select(false);
            for(unsigned i=0;i<clockBytes;++i)bus.transfer(0xff);    // The clocks a card wants before its first command.
            if(!ready(bus)){release(bus);continue;}
            uint8_t reply[8];
            for(uint8_t byte:reset)bus.transfer(byte);
            for(uint8_t& byte:reply)byte=bus.transfer(0xff);
            release(bus);
            if(!MountBackoff::answered(reply,sizeof reply))continue;
            best=CardAnswer::ResetOnly;
            bus.pause(afterResetMs);
            if(!ready(bus)){release(bus);continue;}
            uint8_t echo[10];
            for(uint8_t byte:condition)bus.transfer(byte);
            for(uint8_t& byte:echo)byte=bus.transfer(0xff);
            release(bus);
            if(MountBackoff::echoed(echo,sizeof echo))return CardAnswer::Talking;
        }
        return best;
    }
};
}
