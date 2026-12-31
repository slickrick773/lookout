#pragma once
// The bar for a mapped plate reader, or a police or city camera, the board is about to pass (reader_ahead.h). Not a notice and in no list: it is kept
// apart from the line of them, takes the place of a plain one for four seconds, and gives way to anything heard, at once.
#include <cstdint>
namespace lookout {
class MappedBar {
public:
    static constexpr uint32_t showsMs=4000;
    const char* title() const {return city_?"MAPPED CITY CAM":"MAPPED ALPR";}
    bool up() const {return up_;}
    const char* message() const {return here_?"HERE":"AHEAD";}
    uint32_t id() const {return 0x80000800u|(count_&0x3FFu);}   // Which bar a finger went down on: like no notice's number, and whole in its low twelve bits.
    uint32_t tones() const {return tones_;}                // Tones asked for so far, for the firmware to play: a plate reader's.
    uint32_t cityTones() const {return cityTones_;}        // And a city camera's, which is another.
    void tell(bool city,bool here,bool tone,bool heardShown,uint32_t nowMs) {
        (city?cityTones_:tones_)+=tone;
        if(heardShown)return;                              // Behind something heard: the tone alone.
        up_=true;city_=city;here_=here;since_=nowMs;++count_;moved_=true;
    }
    void drop() {moved_=moved_ || up_;up_=false;}
    // True if it has come, gone or changed since it was last asked.
    bool step(uint32_t nowMs) {
        if(up_ && nowMs-since_>=showsMs)drop();
        const bool was=moved_;moved_=false;return was;
    }
private:
    uint32_t since_=0,count_=0,tones_=0,cityTones_=0;bool up_=false,city_=false,here_=false,moved_=false;
};
}
