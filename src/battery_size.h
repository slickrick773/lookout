#pragma once
#include <cstdint>
// How large the handheld's battery is, by its owner's word, and the rate it is charged at. Nothing on the board can
// tell the size of a battery, so everybody has the small one's rate until somebody says otherwise.
//
// SMALL is 200 mA, the power chip's own rate from its maker. LARGE is 400 mA, only for a battery of 3,000 mAh or more.
// The chip keeps what it was last told until it has no power at all, neither battery nor cable, and versions up to
// 0.7.0 told it 400 whatever the battery. So the rate is told outright at every start and read back.
namespace lookout::battery {
enum class Size : uint8_t {Small,Large};
inline constexpr uint16_t smallMa=200,largeMa=400,largeFromMah=3000;
constexpr uint16_t milliamps(Size size) {return size==Size::Large?largeMa:smallMa;}

// Kept by itself in the flash, not in the settings record: "lookout", `cell_min_mah`, a 16-bit number: the battery is
// said to hold at least so many mAh. 3000 is LARGE. 0, nothing kept, a read that failed and any number this version
// does not know are SMALL, so that a value a later version adds can never charge faster here than was meant.
inline constexpr char savedName[]="cell_min_mah";
constexpr uint16_t toSaved(Size size) {return size==Size::Large?largeFromMah:0;}
constexpr Size fromSaved(uint16_t mah) {return mah==largeFromMah?Size::Large:Size::Small;}

// What the chip was last told and what it then read back; 0 for a read that gave nothing (the chip's library hands
// back nought for a read that failed, so nought is never taken for a rate).
struct Rate {
    uint16_t told=0,read=0;
    constexpr bool set() const {return told && read==told;}
    constexpr bool operator==(const Rate& o) const {return told==o.told && read==o.read;}
};
// Tell the chip and read it back, up to `tries` times. Only what is read back counts. `chip` has set(mA),
// read(mA&) and rest(), a moment between two tries.
template <class Chip> Rate tell(Chip&& chip,uint16_t wanted,unsigned tries) {
    Rate rate{wanted,0};
    for(unsigned i=0;i<tries && !rate.set();++i) {
        if(i)chip.rest();
        chip.set(wanted);
        uint16_t now=0;rate.read=chip.read(now)?now:0;
    }
    return rate;
}
// When the bus's own task is to tell the chip again: at once for another size, and every ten seconds while it has not
// taken what it was told.
inline constexpr uint32_t againMs=10000;
constexpr bool due(const Rate& last,uint16_t wanted,uint32_t sinceMs) {return last.told!=wanted || (!last.set() && sinceMs>=againMs);}

// What SETTINGS shows of it.
struct Shown {
    Size size=Size::Small;Rate rate{};
    bool notSaved=false;                                    // The flash has not taken the choice yet.
    bool largeKept=false;                                   // What the flash holds is LARGE, or may be: the rate a restart would bring.
    // Told, and the chip has not taken it. Between a choice and the chip's answer it is neither set nor failed.
    constexpr bool failed() const {return rate.told==milliamps(size) && !rate.set();}
    constexpr bool set() const {return rate.told==milliamps(size) && rate.set();}
    // Not taken, and the battery may be given more than was asked for: more was read back, or nothing was. Less is no danger to it.
    constexpr bool tooFast() const {return failed() && (!rate.read || rate.read>rate.told);}
    // The page says SMALL and a restart may bring 400 mA back.
    constexpr bool comesBack() const {return notSaved && largeKept && size==Size::Small;}
    constexpr bool operator==(const Shown& o) const {return size==o.size && rate==o.rate && notSaved==o.notSaved && largeKept==o.largeKept;}
};
}
