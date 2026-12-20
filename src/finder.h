#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstddef>

namespace lookout {
// FIND: what one device's signal is doing, from every reading of it. Readings come as fast as
// the radio hears it (a router's beacons, about ten a second, once the handheld sits on its
// channel). Pure: readings in, figures out; the page and the beep read it.
//
//   now      the median of the last second's readings, so one odd frame does not move it
//   trend    now against the median of two to four seconds ago: WARMER or COLDER past 3 dB
//   best     the strongest `now` so far, and when
//   trace    the strongest reading in each half second of the last thirty
//   lost     nothing heard for three seconds
class Finder {
public:
    enum class Trend : uint8_t {None, Steady, Warmer, Colder};
    static constexpr std::size_t traceLength=60;      // Half seconds: thirty seconds.
    static constexpr uint32_t traceStepMs=500,nowMs=1000,lostMs=3000,trendFromMs=4000,trendToMs=2000;
    static constexpr int trendDb=3;

    void clear() {*this=Finder{};}
    void add(int8_t dbm,uint32_t atMs) {
        if(dbm>=0 || dbm<-120)return;                  // Not a reading.
        readings_[head_%readings_.size()]={dbm,atMs};++head_;
        ++count_;lastMs_=atMs;heard_=true;
        advance(atMs);
        int8_t& cell=trace_[(atMs/traceStepMs)%traceLength];
        if(!cell || dbm>cell)cell=dbm;
        const int now=median(atMs-nowMs,atMs+1);
        if(now<0 && (!bestDbm_ || now>bestDbm_)){bestDbm_=static_cast<int8_t>(now);bestMs_=atMs;}
    }
    bool heard(uint32_t at) const {return heard_ && at-lastMs_<lostMs;}
    // The median of the last second's readings, or 0 if none.
    int now(uint32_t at) const {return heard(at)?median(at-nowMs,at+1):0;}
    Trend trend(uint32_t at) const {
        if(!heard(at))return Trend::None;
        const int was=median(at-trendFromMs,at-trendToMs),is=now(at);
        if(!was || !is)return Trend::None;
        return is-was>=trendDb?Trend::Warmer:was-is>=trendDb?Trend::Colder:Trend::Steady;
    }
    int bestDbm() const {return bestDbm_;}
    uint32_t bestAgeMs(uint32_t at) const {return bestDbm_?at-bestMs_:0;}
    uint32_t readings() const {return count_;}
    // 0 to 100 for the bar and the beep: -95 dBm is nothing, -45 dBm is full.
    static int level(int dbm) {return dbm?std::max(0,std::min(100,(dbm+95)*2)):0;}
    // The trace oldest first, ending with the half second `at` is in; 0 where nothing was heard.
    std::array<int8_t,traceLength> trace(uint32_t at) const {
        Finder copy=*this;copy.advance(at);
        std::array<int8_t,traceLength> out{};
        const uint32_t last=at/traceStepMs;
        for(std::size_t i=0;i<traceLength;++i) {
            const uint32_t step=last+1+i;              // last-59 .. last, as step % length.
            out[i]=copy.trace_[(step)%traceLength];
        }
        return out;
    }
private:
    struct Reading {int8_t dbm;uint32_t at;};
    // Empty the trace cells passed over since the last reading.
    void advance(uint32_t at) {
        const uint32_t step=at/traceStepMs;
        if(!started_){started_=true;step_=step;trace_.fill(0);return;}
        if(int32_t(step-step_)<=0)return;
        const uint32_t gap=std::min<uint32_t>(step-step_,traceLength);
        for(uint32_t k=1;k<=gap;++k)trace_[(step_+k)%traceLength]=0;
        step_=step;
    }
    int median(uint32_t from,uint32_t to) const {
        std::array<int8_t,64> got{};std::size_t n=0;
        const std::size_t have=std::min<std::size_t>(head_,readings_.size());
        for(std::size_t k=0;k<have && n<got.size();++k) {
            const Reading& r=readings_[(head_-1-k)%readings_.size()];
            if(int32_t(r.at-from)>=0 && int32_t(to-r.at)>0)got[n++]=r.dbm;
        }
        if(!n)return 0;
        std::nth_element(got.begin(),got.begin()+n/2,got.begin()+n);
        return got[n/2];
    }
    std::array<Reading,64> readings_{};std::size_t head_=0;
    std::array<int8_t,traceLength> trace_{};uint32_t step_=0;bool started_=false;
    uint32_t count_=0,lastMs_=0,bestMs_=0;int8_t bestDbm_=0;bool heard_=false;
};
}
