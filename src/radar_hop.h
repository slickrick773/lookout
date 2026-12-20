#pragma once
// RADAR's quick listening while the holder turns: the part the desk can run.
//
// A turn places a device by how its strength rises and falls round the circle, so it must be heard in most
// parts of the circle (src/direction.h). The ordinary scan is on a network's channel about once in a 13 s
// pass, and a turn of 50 s hears it in four parts at most (measured on a handheld, 2026-12-18: no Wi-Fi network
// placed). So while RADAR is open and the holder is turning, the radio is borrowed between the scans' channels
// (Skateboard's radio_guest.h) and goes round only the channels networks have been heard on, staying on each
// long enough for one beacon. The scans carry on in the gaps, hearing less for as long as the turn lasts.
//
// Here: which channel a beacon was sent on, which channels are worth going round, whether the holder is
// turning, and how a turn on the radio is spent. The radio itself is firmware/ws_c5_35/src/radar_hop_run.h.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
namespace lookout::radarhop {
// The channel a beacon or an answer to a probe says it was sent on (2.4 GHz: its DS parameter, among the first
// things in it). 0: it does not say. `size` is the frame without its check.
inline uint8_t saidChannel(const uint8_t* frame,std::size_t size) {
    for(std::size_t i=36;i+2<=size;) {
        const uint8_t id=frame[i];const std::size_t length=frame[i+1];
        if(i+2+length>size || id>3)break;                  // They come in order: name 0, rates 1, 2, then 3.
        if(id==3 && length==1)return frame[i+2];
        i+=2+length;
    }
    return 0;
}
// On 2.4 GHz a network is heard, weaker, on the channels beside its own. Such a reading says less about the way
// to it than about where the radio was: only one taken on its own channel is kept. `radio` is the channel the
// radio was on. Returns the network's channel, or 0 for a reading not to be used.
inline uint8_t ownChannel(const uint8_t* frame,std::size_t size,uint8_t radio) {
    if(radio>14)return radio;                              // 5 GHz channels do not overlap.
    const uint8_t said=saidChannel(frame,size);
    return !said || said==radio?radio:0;
}

// The channels networks were heard on of late, busiest first.
class Channels {
public:
    static constexpr std::size_t rows=40,most=10;          // Kept, and gone round.
    static constexpr uint32_t freshMs=90000;
    void heard(uint8_t channel,uint32_t ms) {
        if(!channel)return;
        Row* free=nullptr;Row* oldest=&rows_[0];
        for(Row& r:rows_) {
            if(r.channel==channel){r.count=static_cast<uint16_t>(std::min<unsigned>(60000,r.count+1u));r.at=ms;return;}
            if(!r.channel){if(!free)free=&r;}
            else if(ms-r.at>ms-oldest->at || !oldest->channel)oldest=&r;
        }
        Row& to=free?*free:*oldest;to=Row{channel,1,ms};
    }
    // Every so often: what was busy a while ago counts for less.
    void fade() {for(Row& r:rows_)r.count=static_cast<uint16_t>(r.count/2);}
    // Up to `most` channels heard within freshMs, the busiest first. Returns how many. A channel with less than a
    // twentieth of the busiest one's frames is left to the ordinary scan: a stray frame or two, heard from the
    // side by a network that does not say its channel, and each one gone round makes the round longer for all.
    std::size_t pick(uint8_t* out,uint32_t ms) const {
        std::array<const Row*,rows> order{};std::size_t n=0;
        for(const Row& r:rows_)if(r.channel && ms-r.at<freshMs)order[n++]=&r;
        std::sort(order.begin(),order.begin()+n,[](const Row* a,const Row* b){return a->count!=b->count?a->count>b->count:a->channel<b->channel;});
        n=std::min(n,most);
        while(n>1 && order[n-1]->count*20u<order[0]->count)--n;
        for(std::size_t i=0;i<n;++i)out[i]=order[i]->channel;
        return n;
    }
private:
    struct Row {uint8_t channel=0;uint16_t count=0;uint32_t at=0;};
    std::array<Row,rows> rows_{};
};

// Is the holder turning? Given the way faced, often. A gyro's slow creep at rest is not a turn: it takes
// `stepDegrees` within `windowMs`. Nor is the sway of a walk, which goes one way and back with every step: the
// way faced is smoothed over about a second first. The turn is over `stillMs` after the last of those.
class Moving {
public:
    static constexpr float stepDegrees=6.0f;
    static constexpr uint32_t windowMs=2500,stillMs=5000;
    static constexpr float smoothMs=1000.0f;
    void reset() {*this=Moving{};}
    void faced(float degrees,uint32_t ms) {
        if(!began_){smooth_=anchor_=degrees;lastMs_=anchorMs_=ms;began_=true;return;}
        const float gone=static_cast<float>(std::min<uint32_t>(1000,ms-lastMs_));lastMs_=ms;
        smooth_+=(degrees-smooth_)*gone/(smoothMs+gone);
        if(ms-anchorMs_>windowMs){anchor_=smooth_;anchorMs_=ms;return;}
        if(std::fabs(smooth_-anchor_)<stepDegrees)return;
        anchor_=smooth_;anchorMs_=ms;movedMs_=ms;moved_=true;
    }
    bool turning(uint32_t ms) const {return moved_ && ms-movedMs_<stillMs;}
private:
    float anchor_=0,smooth_=0;uint32_t anchorMs_=0,movedMs_=0,lastMs_=0;bool began_=false,moved_=false;
};

// One turn on the radio: how long on each channel, how many channels, and the scans' rest after it.
// A beacon comes about every 102 ms, so 110 ms on a channel hears each network there once. With nodes the
// radio must be back on their channel before they give up on a frame (about 90 ms): one channel, 60 ms, which
// hears a network a little more than every other visit.
struct Plan {uint16_t stayMs;uint8_t channels;uint16_t restMs;};
constexpr Plan plan(bool nodes) {return nodes?Plan{60,1,120}:Plan{110,2,240};}
}
