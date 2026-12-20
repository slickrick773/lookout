#pragma once
// How far the handheld has been turned, from its gyro, about the line the accelerometer says is
// up: right however it is held, with no need to know the sensor's axes. Pure. One task feeds it
// (firmware/ws_c5_35/src/turn_run.h) fast enough that no part of a turn falls between two looks:
// the SWEEP parked on 2026-12-01 looked once a screen draw, and left out gaps and the gyro's drift.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace lookout {
class Turn {
public:
    struct Motion {float ax,ay,az,gx,gy,gz;};          // In g and degrees a second.
    static constexpr uint32_t stillMs=600,gapMs=400;

    void reset() {*this=Turn{};}
    // The drift measured at an earlier rest, for a new start: in a holder's hands the board may not
    // rest for a minute or two, and half a degree a second unmeasured is a quarter turn by then.
    // A later rest of its own still corrects it.
    void seed(const std::array<float,3>& rest) {rest_=rest;rests_=1;seeded_=true;}
    const std::array<float,3>& rest() const {return rest_;}
    // Rests measured since the start, a seed not counted.
    unsigned measured() const {return rests_-(seeded_?1:0);}
    // Samples in the order they were taken.
    void add(const Motion& m,uint32_t ms) {
        const float pull=std::sqrt(m.ax*m.ax+m.ay*m.ay+m.az*m.az);
        if(pull<0.3f)return;                           // The sensor starting up, or a fall.
        if(!begun_) {begun_=true;up_={m.ax/pull,m.ay/pull,m.az/pull};atMs_=ms;stillSince_=ms;last_=m;return;}
        const float dt=static_cast<float>(ms-atMs_)/1000.0f;
        const uint32_t gap=ms-atMs_;atMs_=ms;
        settle(m,pull,ms);
        // Toward the pull of now, over about half a second, and only while nothing shakes the board.
        if(std::fabs(pull-1.0f)<0.15f) {
            const float k=std::min(1.0f,dt*2.0f);float n=0;
            const float now[3]={m.ax/pull,m.ay/pull,m.az/pull};
            for(int i=0;i<3;++i){up_[i]+=(now[i]-up_[i])*k;n+=up_[i]*up_[i];}
            n=std::sqrt(n);if(n>0.1f)for(float& v:up_)v/=n;
        }
        // The mean of this rate and the last, over the time between them. Seen from above a
        // positive rate about "up" is anticlockwise; a compass counts the other way.
        const float rate=((m.gx+last_.gx)/2-rest_[0])*up_[0]+((m.gy+last_.gy)/2-rest_[1])*up_[1]+((m.gz+last_.gz)/2-rest_[2])*up_[2];
        last_=m;
        if(gap<=gapMs)degrees_-=rate*dt;else ++gaps_;
    }
    // Clockwise seen from above, from where it was at the start; not wrapped.
    float angle() const {return degrees_;}
    bool rested() const {return rests_>0;}             // The gyro's own drift has been measured at least once.
    uint32_t gaps() const {return gaps_;}
    float drift() const {return rest_[0]*up_[0]+rest_[1]*up_[1]+rest_[2]*up_[2];}
private:
    // What the gyro says while the board does not move is its drift, and is taken off from then on.
    void settle(const Motion& m,float pull,uint32_t ms) {
        const bool still=std::fabs(m.gx-last_.gx)<1.5f && std::fabs(m.gy-last_.gy)<1.5f && std::fabs(m.gz-last_.gz)<1.5f &&
                         std::fabs(m.gx)<12 && std::fabs(m.gy)<12 && std::fabs(m.gz)<12 && std::fabs(pull-1.0f)<0.1f;
        if(!still){unsettle(ms);return;}
        // A slow, even turn looks still to the gyro alone, but not when it tips the pull; about the
        // upright it cannot be told, so a rate that differs from the known drift is no rest.
        if(rests_ && std::fabs(m.gx-rest_[0])+std::fabs(m.gy-rest_[1])+std::fabs(m.gz-rest_[2])>3.0f){unsettle(ms);return;}
        sum_[0]+=m.gx;sum_[1]+=m.gy;sum_[2]+=m.gz;++count_;
        if(ms-stillSince_<stillMs || count_<8)return;
        for(int i=0;i<3;++i){const float mean=sum_[i]/static_cast<float>(count_);rest_[i]=rests_?rest_[i]*0.7f+mean*0.3f:mean;}
        ++rests_;degrees_=stillAt_;                    // It did not turn meanwhile, whatever the gyro made of it.
        unsettle(ms);
    }
    void unsettle(uint32_t ms) {stillSince_=ms;stillAt_=degrees_;sum_={0,0,0};count_=0;}
    Motion last_{};std::array<float,3> up_{},rest_{},sum_{};
    float degrees_=0,stillAt_=0;uint32_t atMs_=0,stillSince_=0,gaps_=0;unsigned count_=0,rests_=0;bool begun_=false,seeded_=false;
};

// Where the board was turned to lately, so that a reading handed over late still gets the way it
// faced when it was heard.
class TurnLog {
public:
    void clear() {have_=0;}
    void add(float degrees,uint32_t ms) {
        if(have_ && ms-at(0).ms<15)return;
        kept_[next_]={degrees,ms};next_=(next_+1)%kept_.size();have_=std::min(have_+1,kept_.size());
    }
    // False when that time is not covered.
    bool facing(uint32_t ms,float& degrees) const {
        if(!have_)return false;
        if(static_cast<int32_t>(ms-at(0).ms)>=0){degrees=at(0).degrees;return ms-at(0).ms<250;}
        for(std::size_t i=1;i<have_;++i)if(static_cast<int32_t>(ms-at(i).ms)>=0) {
            const Kept &a=at(i),&b=at(i-1);
            const float part=b.ms==a.ms?0:static_cast<float>(ms-a.ms)/static_cast<float>(b.ms-a.ms);
            degrees=a.degrees+(b.degrees-a.degrees)*part;return true;
        }
        return false;
    }
private:
    struct Kept {float degrees;uint32_t ms;};
    const Kept& at(std::size_t back) const {return kept_[(next_+2*kept_.size()-1-back)%kept_.size()];}
    std::array<Kept,64> kept_{};std::size_t next_=0,have_=0;
};
}
