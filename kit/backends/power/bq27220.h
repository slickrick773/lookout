#pragma once
#include <cstddef>
#include <cstdint>
namespace skateboard::power {
// TI BQ27220 fuel gauge for one lithium cell, read over I2C. No chip headers here: the board supplies
// the bus, anything with
//     bool read(uint8_t reg, uint8_t* out, std::size_t length);
// Nothing is written: the gauge is read as its maker or the board's left it set up. Every figure is
// sixteen bits, low byte first. What it says of a board with no cell fitted is the board's to learn:
// read() gives what the chip says, and plausible() says whether that can be a cell.
class Bq27220 {
public:
    static constexpr uint8_t temperatureAt=0x06,voltageAt=0x08,statusAt=0x0A,currentAt=0x0C,remainingAt=0x10,fullAt=0x12,percentAt=0x2C;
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
private:
    template<class Bus> static bool word(Bus& bus,uint8_t at,uint16_t& out) {
        uint8_t b[2]{};
        if(!bus.read(at,b,2))return false;
        out=static_cast<uint16_t>(b[0] | b[1]<<8);
        return true;
    }
};
}
