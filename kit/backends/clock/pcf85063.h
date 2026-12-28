#pragma once
#include <cstddef>
#include <cstdint>
namespace skateboard::clock {
// NXP PCF85063A real-time clock, read and set over I2C. No chip headers here: the board supplies
// the bus, anything with
//     bool read(uint8_t reg, uint8_t* out, std::size_t length);
//     bool write(uint8_t reg, const uint8_t* bytes, std::size_t length);
// The chip keeps time for as long as it has power, from the board or from a cell of its own. When
// it loses both it says so (its oscillator-stopped flag), and what it holds is then no time: read()
// is false until the clock is set again. Times are UTC; the chip holds years 2000 to 2099.
class Pcf85063 {
public:
    static constexpr uint8_t controlAt=0x00,secondsAt=0x04;
    static constexpr uint8_t stopped=0x80;                 // In the seconds register: power was lost since the time was set.
    static constexpr uint8_t twelveHour=0x02,halted=0x20;  // In the first control register.
    struct Time { uint16_t year=0; uint8_t month=0,day=0,hour=0,minute=0,second=0; };
    // False if the bus failed, the chip lost its time, or what it holds is not a date.
    template<class Bus> static bool read(Bus& bus,Time& out) {
        uint8_t control=0,r[7]{};
        if(!bus.read(controlAt,&control,1) || (control&(twelveHour|halted)) || !bus.read(secondsAt,r,7) || (r[0]&stopped))return false;
        Time t;
        t.second=bcd(r[0]&0x7F);t.minute=bcd(r[1]&0x7F);t.hour=bcd(r[2]&0x3F);t.day=bcd(r[3]&0x3F);t.month=bcd(r[5]&0x1F);t.year=static_cast<uint16_t>(2000+bcd(r[6]));
        if(!valid(t))return false;
        out=t;
        return true;
    }
    // Set the time, in twenty-four hours and running, and clear the lost-power flag. False for a
    // time the chip cannot hold or a bus that failed.
    template<class Bus> static bool write(Bus& bus,const Time& t) {
        if(!valid(t))return false;
        uint8_t control=0;
        if(!bus.read(controlAt,&control,1))return false;
        if(control&(twelveHour|halted)){control=static_cast<uint8_t>(control&~(twelveHour|halted));if(!bus.write(controlAt,&control,1))return false;}
        const uint8_t r[7]={toBcd(t.second),toBcd(t.minute),toBcd(t.hour),toBcd(t.day),weekday(t),toBcd(t.month),toBcd(static_cast<uint8_t>(t.year-2000))};
        return bus.write(secondsAt,r,7);
    }
    static constexpr bool leap(unsigned year) {return year%4==0 && (year%100!=0 || year%400==0);}
    static constexpr unsigned daysIn(unsigned year,unsigned month) {return month==2?(leap(year)?29u:28u):(month==4||month==6||month==9||month==11)?30u:31u;}
    static constexpr bool valid(const Time& t) {
        return t.year>=2000 && t.year<=2099 && t.month>=1 && t.month<=12 && t.day>=1 && t.day<=daysIn(t.year,t.month) && t.hour<24 && t.minute<60 && t.second<60;
    }
    // Seconds since 1970, UTC, to and from a date and a time of day. fromSeconds is false outside 2000 to 2099.
    static constexpr uint32_t seconds(const Time& t) {
        uint32_t days=0;
        for(unsigned y=1970;y<t.year;++y)days+=leap(y)?366u:365u;
        for(unsigned m=1;m<t.month;++m)days+=daysIn(t.year,m);
        return (days+t.day-1u)*86400u+t.hour*3600u+t.minute*60u+t.second;
    }
    static constexpr bool fromSeconds(uint32_t utc,Time& out) {
        uint32_t days=utc/86400u;const uint32_t rest=utc%86400u;
        unsigned year=1970;
        while(days>=(leap(year)?366u:365u)){days-=leap(year)?366u:365u;++year;}
        unsigned month=1;
        while(days>=daysIn(year,month)){days-=daysIn(year,month);++month;}
        Time t;t.year=static_cast<uint16_t>(year);t.month=static_cast<uint8_t>(month);t.day=static_cast<uint8_t>(days+1);
        t.hour=static_cast<uint8_t>(rest/3600u);t.minute=static_cast<uint8_t>(rest%3600u/60u);t.second=static_cast<uint8_t>(rest%60u);
        if(!valid(t))return false;
        out=t;
        return true;
    }
private:
    static constexpr uint8_t bcd(uint8_t v) {return static_cast<uint8_t>((v>>4)*10+(v&0x0F));}
    static constexpr uint8_t toBcd(uint8_t v) {return static_cast<uint8_t>((v/10)<<4 | v%10);}
    static constexpr uint8_t weekday(const Time& t) {return static_cast<uint8_t>((seconds(t)/86400u+4u)%7u);}   // The first day of 1970 was a Thursday; Sunday is 0.
};
}
