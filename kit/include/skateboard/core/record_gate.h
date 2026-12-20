#pragma once
// Core: whether a sighting is worth another row in a recording.
//
// A board that hears the same network every second or two and writes it down every time
// fills a file with one fact said hundreds of times. What a map wants from a wardriving file
// is each thing heard at the places it was heard from. So a thing gets a row the first time,
// and again only when
//
//   the board has moved a set distance since that thing's last row, or
//   it is heard a set amount stronger than at its last row (a better word on where it is).
//
// Pure: no radio, no clock, no allocation. The caller gives the memory for the table. One
// caller at a time. When the table is full of other things, an old entry gives up its place
// and its thing will get a row again when next heard: a row too many, never a row too few.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace skateboard::core {
class RecordGate {
public:
    struct Entry {                     // 16 bytes.
        uint8_t address[6];
        int8_t signal;
        uint8_t used;
        int32_t latitudeE6,longitudeE6;
    };
    struct Settings {
        uint16_t movedM=20;            // A row again after moving this far.
        uint8_t strongerDb=6;          // A row again when heard this much stronger.
    };
    RecordGate(Entry* room,std::size_t slots,Settings settings) : table_(room),slots_(room?slots:0),settings_(settings) {clear();}
    RecordGate(Entry* room,std::size_t slots) : RecordGate(room,slots,Settings{}) {}
    // Forget everything: for the start of a new recording.
    void clear() {
        if(slots_)memset(table_,0,slots_*sizeof(Entry));
        asked_=passed_=replaced_=0;
    }
    // True: write the row. The gate then remembers this as the thing's last row.
    // With no table every sighting is worth a row.
    bool worth(const uint8_t address[6],int8_t signal,double latitude,double longitude) {
        ++asked_;
        if(!slots_){++passed_;return true;}
        const int32_t lat=static_cast<int32_t>(std::lround(latitude*1e6)),lon=static_cast<int32_t>(std::lround(longitude*1e6));
        uint32_t key=2166136261u;
        for(int i=0;i<6;++i)key=(key^address[i])*16777619u;
        const std::size_t first=key%slots_;
        std::size_t spare=slots_;
        for(std::size_t step=0;step<reach && step<slots_;++step) {
            const std::size_t at=(first+step)%slots_;
            Entry& e=table_[at];
            if(!e.used){if(spare==slots_)spare=at;continue;}
            if(memcmp(e.address,address,6))continue;
            const bool again=signal>=e.signal+static_cast<int>(settings_.strongerDb) || metresApart(e.latitudeE6,e.longitudeE6,lat,lon)>=settings_.movedM;
            if(again){e.signal=signal;e.latitudeE6=lat;e.longitudeE6=lon;++passed_;}
            return again;
        }
        if(spare==slots_){spare=first;++replaced_;}       // Every place in reach is another's: the first gives way.
        Entry& e=table_[spare];
        memcpy(e.address,address,6);e.signal=signal;e.used=1;e.latitudeE6=lat;e.longitudeE6=lon;
        ++passed_;
        return true;
    }
    uint32_t asked() const {return asked_;}
    uint32_t passed() const {return passed_;}
    uint32_t replaced() const {return replaced_;}

private:
    static constexpr std::size_t reach=8;                  // How far from its own place a thing may sit.
    // Near enough for tens of metres: a degree of latitude is 111.32 km, and of longitude that
    // times the cosine of the latitude.
    static double metresApart(int32_t latA,int32_t lonA,int32_t latB,int32_t lonB) {
        const double north=(static_cast<double>(latB)-latA)*0.11132;
        const double east=(static_cast<double>(lonB)-lonA)*0.11132*std::cos(static_cast<double>(latA)*1e-6*3.14159265358979323846/180.0);
        return std::sqrt(north*north+east*east);
    }
    Entry* table_;std::size_t slots_;Settings settings_;
    uint32_t asked_=0,passed_=0,replaced_=0;
};
} // namespace skateboard::core
