#pragma once
#include <cstdint>
// CHARGE MODE's button on the 4.3" board, apart from the chip: BOOT held for three seconds asks for it, and the
// board restarts only once BOOT is let go (held through a restart it starts the chip's download mode). While the
// board is in the middle of something a restart would cut (a recording, an update, a drive being sent) it is
// refused, once for each hold. And what the fuel gauge's current says of the cable, there being no other sign of it.
namespace lookout::charge {
class Hold {
public:
    enum class Say : uint8_t {Nothing,Refused,LetGo,Restart};
    static constexpr uint32_t holdMs=3000,settleMs=50;
    Say step(bool down,uint32_t now,bool busy) {
        if(leaving_) {
            if(down){upAt_=0;return Say::Nothing;}
            if(!upAt_){upAt_=now|1;return Say::Nothing;}
            if(now-upAt_<settleMs)return Say::Nothing;       // The button is past its bounce.
            leaving_=false;upAt_=0;heldAt_=0;
            return busy?Say::Refused:Say::Restart;            // Something may have begun since.
        }
        if(!down){heldAt_=0;said_=false;return Say::Nothing;}
        if(!heldAt_){heldAt_=now|1;return Say::Nothing;}
        if(said_ || now-heldAt_<holdMs)return Say::Nothing;
        said_=true;
        if(busy)return Say::Refused;
        leaving_=true;
        return Say::LetGo;
    }
private:
    uint32_t heldAt_=0,upAt_=0;bool said_=false,leaving_=false;
};
// More than this out of the cell and it is what feeds the board. With the cable in, as much as 39 mA out was read
// (2026-12-28); what the board draws from the cell alone with its radios off is not measured.
inline constexpr int16_t cellFeedsUnderMa=-45;
constexpr bool cableIn(int16_t milliamps) {return milliamps>=cellFeedsUnderMa;}
}
