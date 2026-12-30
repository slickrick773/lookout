#pragma once
#include <cstddef>
#include <cstdint>
namespace skateboard::power {
// TI BQ27220 fuel gauge for one lithium cell, read over I2C. No chip headers here: the board supplies
// the bus, anything with
//     bool read(uint8_t reg, uint8_t* out, std::size_t length);
// This class writes nothing: the gauge is read as it is set up. What sets it up is Bq27220Size, below.
// Every figure is sixteen bits, low byte first. What it says of a board with no cell fitted is the board's to learn:
// read() gives what the chip says, and plausible() says whether that can be a cell.
class Bq27220 {
public:
    static constexpr uint8_t temperatureAt=0x06,voltageAt=0x08,statusAt=0x0A,currentAt=0x0C,remainingAt=0x10,fullAt=0x12,percentAt=0x2C,designAt=0x3C;
    static constexpr uint16_t discharging=0x0001,cellDetected=0x0008,fullyCharged=0x0200;   // In the status word.
    struct Reading {
        uint16_t millivolts=0,status=0,remainingMah=0,fullMah=0;
        int16_t milliamps=0;                 // Into the cell above zero, out of it below.
        int16_t tenthsCelsius=0;
        uint8_t percent=0;
    };
    // False if the bus failed at any figure. Nothing in `out` is changed then.
    template<class Bus> static bool read(Bus& bus,Reading& out) {
        uint16_t kelvinTenths=0,percent=0,current=0;
        Reading r;
        if(!word(bus,voltageAt,r.millivolts) || !word(bus,statusAt,r.status) || !word(bus,currentAt,current) || !word(bus,temperatureAt,kelvinTenths) ||
           !word(bus,percentAt,percent) || !word(bus,remainingAt,r.remainingMah) || !word(bus,fullAt,r.fullMah))return false;
        r.milliamps=static_cast<int16_t>(current);
        r.tenthsCelsius=static_cast<int16_t>(static_cast<int32_t>(kelvinTenths)-2731);
        r.percent=static_cast<uint8_t>(percent>100?100:percent);
        out=r;
        return true;
    }
    // Whether what was read can be a lithium cell: a voltage one can have, and a share of a hundred.
    static constexpr bool plausible(const Reading& r) {return r.millivolts>=2500 && r.millivolts<=4500;}
    // Charging: current into the cell beyond what a reading wanders by.
    static constexpr int16_t chargingOverMa=20;
    static constexpr bool charging(const Reading& r) {return r.milliamps>chargingOverMa;}
    // The cell size the gauge reckons with, in mAh. False if the bus failed.
    template<class Bus> static bool design(Bus& bus,uint16_t& mah) {return word(bus,designAt,mah);}
    // The most a page may show at a voltage, for a nearly empty cell not to be called nearly full whatever the
    // gauge has counted. Design intent, not a measured curve: at every voltage well above what a cell giving
    // 400 mA has by the gauge's own table, so that it speaks only when the count is far out.
    static constexpr uint8_t mostPercent(uint16_t millivolts) {
        constexpr struct {uint16_t mv;uint8_t most;} at[]={{3200,3},{3300,10},{3400,25},{3500,45},{3600,75},{3650,100}};
        if(millivolts<=at[0].mv)return at[0].most;
        for(std::size_t i=1;i<sizeof at/sizeof at[0];++i)
            if(millivolts<at[i].mv)return static_cast<uint8_t>(at[i-1].most+(at[i].most-at[i-1].most)*(millivolts-at[i-1].mv)/(at[i].mv-at[i-1].mv));
        return 100;
    }
private:
    template<class Bus> static bool word(Bus& bus,uint8_t at,uint16_t& out) {
        uint8_t b[2]{};
        if(!bus.read(at,b,2))return false;
        out=static_cast<uint16_t>(b[0] | b[1]<<8);
        return true;
    }
};

// Tells the gauge what size its cell is. The gauge holds that in memory it loses with its power, and starts
// again at its maker's 3,000 mAh; with a smaller cell its share then falls too slowly and drops to 7 percent
// when the voltage says the cell is empty. The steps are the maker's own (SLUUBD4A, sections 4.6 and 6.1),
// written to its working memory only: nothing here can reach the memory that is written once.
//
// The gauge takes a second or two to enter and to leave the mode it is set in, so this is done a step at a
// call and never waits. Call step() often while busy() and read nothing else from the gauge meanwhile: it
// does not count then. Whatever goes wrong after it was asked into that mode, it is told to leave it, and once
// a size may have been taken it is told to begin again from it, or it would go on with the old one.
//
// The count begins again from the cell's voltage, which the maker trusts only with under a twentieth of the
// size flowing (quiet()). What it makes of it under a load or a charger is not known.
class Bq27220Size {
public:
    enum class Ended : uint8_t {Never,Set,Failed};
    static constexpr uint32_t betweenMs=10,modeMostMs=4000,settleMs=2000,readyMostMs=8000;
    // Whether the gauge reckons with some other size: the one it was given, or the full charge it has learned,
    // which is that size at first and moves with the cell's age, but never to half as much again.
    static constexpr bool wrong(uint16_t mah,uint16_t design,uint16_t full) {return design!=mah || full>mah+mah/2;}
    static constexpr bool quiet(uint16_t mah,int16_t milliamps) {return milliamps<mah/20 && milliamps>-(mah/20);}
    bool busy() const {return at_!=At::Rest;}
    Ended ended() const {return ended_;}
    void begin(uint16_t mah) {if(!busy() && mah){mah_=mah;at_=At::Look;ended_=Ended::Never;moved_=bad_=written_=false;}}
    template<class Bus> void step(Bus& bus,uint32_t now) {
        if(!busy() || (moved_ && now-movedAt_<betweenMs))return;
        moved_=true;movedAt_=now;
        uint8_t b[2]{};
        switch(at_) {
        case At::Rest: return;
        case At::Look:                                          // Sealed or not, to be left as it was found.
            if(!bus.read(statusAt,b,2)){end(false);return;}
            sealed_=(b[0]&sealedBits)==sealedBits;at_=sealed_?At::Unseal:At::Full;return;
        case At::Unseal: next(tell(bus,0x0414),At::Unseal2);return;
        case At::Unseal2: next(tell(bus,0x3672),At::Full);return;
        case At::Full: next(tell(bus,0xFFFF),At::Full2);return;
        case At::Full2: next(tell(bus,0xFFFF),At::Enter);return;
        // The answer lost is not the asking lost: whether it is in the mode is for its status to say.
        case At::Enter: tell(bus,enterMode);since_=now;at_=At::Entering;return;
        case At::Entering:
            if(bus.read(statusAt,b,2) && (b[1]&settingBit)){at_=At::Data;return;}
            if(now-since_>=modeMostMs)leave(true,now);          // By now it is in it or will not be: told to leave all the same.
            return;
        case At::Data: {
            // Where, low byte first; then the full charge it has learned and the size it was made with, which are
            // side by side there, high byte first.
            const uint8_t high=static_cast<uint8_t>(mah_>>8),low=static_cast<uint8_t>(mah_);
            const uint8_t data[6]={static_cast<uint8_t>(fullChargeAt),static_cast<uint8_t>(fullChargeAt>>8),high,low,high,low};
            uint8_t sum=0;for(const uint8_t d:data)sum=static_cast<uint8_t>(sum+d);
            tail_[0]=static_cast<uint8_t>(255-sum);tail_[1]=sizeof data+2;
            if(bus.write(placeAt,data,sizeof data))at_=At::Sum;else leave(true,now);
            return;
        }
        // Taken when the sum and the length are right, and not before. The answer lost may be of one taken.
        case At::Sum: written_=true;leave(!bus.write(sumAt,tail_,2),now);return;
        case At::Leave:
            if(tell(bus,written_?leaveAnew:leaveMode)){since_=now;at_=At::Leaving;}
            else if(now-since_>=modeMostMs)end(false);          // It leaves by itself after four minutes.
            return;
        case At::Leaving:
            if(bus.read(statusAt,b,2) && !(b[1]&settingBit)){since_=now;at_=At::Settle;return;}
            if(now-since_>=modeMostMs)end(false);
            return;
        // What it says before it has begun again is not to be gone by.
        case At::Settle:
            if(now-since_<settleMs)return;
            if((bus.read(statusAt,b,2) && (b[0]&readyBit)) || now-since_>=readyMostMs)at_=At::Check;
            return;
        case At::Check: {
            uint16_t design=0;uint8_t full[2]{};
            if(!Bq27220::design(bus,design) || !bus.read(Bq27220::fullAt,full,2) || design!=mah_ || static_cast<uint16_t>(full[0]|full[1]<<8)!=mah_)bad_=true;
            else bad_=false;                                    // It says so itself, whatever answer was lost on the way.
            if(sealed_)at_=At::Seal;else end(!bad_);
            return;
        }
        case At::Seal: {const bool said=tell(bus,0x0030);end(!bad_ && said);return;}
        }
    }
private:
    enum class At : uint8_t {Rest,Look,Unseal,Unseal2,Full,Full2,Enter,Entering,Data,Sum,Leave,Leaving,Settle,Check,Seal};
    static constexpr uint8_t controlAt=0x00,statusAt=0x3A,placeAt=0x3E,sumAt=0x60;
    static constexpr uint8_t sealedBits=0x06,readyBit=0x20,settingBit=0x04;   // Of the status word: two in its low byte, one in its high.
    static constexpr uint16_t enterMode=0x0090,leaveAnew=0x0091,leaveMode=0x0092,fullChargeAt=0x929D;
    template<class Bus> static bool tell(Bus& bus,uint16_t word) {
        const uint8_t b[2]={static_cast<uint8_t>(word),static_cast<uint8_t>(word>>8)};
        return bus.write(controlAt,b,2);
    }
    void next(bool said,At to) {if(said)at_=to;else end(false);}
    void leave(bool bad,uint32_t now) {bad_=bad;since_=now;at_=At::Leave;}
    void end(bool well) {ended_=well?Ended::Set:Ended::Failed;at_=At::Rest;}
    At at_=At::Rest;Ended ended_=Ended::Never;
    uint16_t mah_=0;uint32_t movedAt_=0,since_=0;uint8_t tail_[2]{};
    bool moved_=false,sealed_=false,bad_=false,written_=false;
};
}
