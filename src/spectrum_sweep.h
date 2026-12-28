#pragma once
// SPECTRUM's arithmetic: bursts of raw radio samples in, one row of levels across a band out.
// Pure and in whole numbers (the C5 has no floating-point unit); the desk tests feed it made-up
// signals. The radio side is firmware/ws_c5_35/spectrum/.
//
// A sweep visits the band in steps 12 MHz apart. At each it takes a few bursts of 512 samples at
// 20 million a second and keeps the 6 MHz either side of the centre, where the receiver's filter
// is flat. A burst lasts 26 microseconds, so what is on the air only now and then shows up in some
// sweeps and not in others; holding each place's loudest of late (`held`) is for that. A pure tone
// within 80 kHz of a step's centre is missed: the receiver leaks there, and those bins are left out.
//
// Levels are decibels over the band's own quiet, which is the level a quarter of its places are
// at or under. They compare one place with another; they are not dBm.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace lookout::spectrum {
inline constexpr std::size_t burstSamples=512;
inline constexpr unsigned sampleMHz=20,stepMHz=12;
inline constexpr std::size_t mostCells=168;

struct Band {
    const char* label;
    uint16_t lowMHz,highMHz;
    uint16_t cellKHz;                                   // How much of the band one place across the page stands for.
    constexpr std::size_t cells() const {return (highMHz-lowMHz)*1000u/cellKHz;}
    constexpr std::size_t steps() const {return (highMHz-lowMHz+stepMHz-1u)/stepMHz;}
    // The centre of a step. The last may look past the band's end; what it hears there is dropped.
    constexpr unsigned centerMHz(std::size_t step) const {return lowMHz+stepMHz/2+static_cast<unsigned>(step)*stepMHz;}
    constexpr unsigned cellMHz(std::size_t cell) const {return lowMHz+static_cast<unsigned>((cell*cellKHz+cellKHz/2)/1000);}
};
inline constexpr Band bands[2]={{"2.4 GHz",2400,2484,500},{"5 GHz",5150,5894,6000}};
static_assert(bands[0].cells()<=mostCells && bands[1].cells()<=mostCells);

// The Wi-Fi channel a frequency is in: the nearest one's number, or 0 outside them.
constexpr unsigned channelAt(unsigned mhz) {
    if(mhz>=2402 && mhz<=2473)return std::min(11u,std::max(1u,(mhz-2407u+2u)/5u));
    if(mhz>2473 && mhz<=2484)return 13;
    const auto wide=[&](unsigned first,unsigned last)->unsigned {
        const unsigned from=5000+first*5-10,to=5000+last*5+10;
        return mhz>=from && mhz<to?first+(mhz-from)/20*4:0;
    };
    if(const unsigned c=wide(36,64))return c;
    if(const unsigned c=wide(100,144))return c;
    return wide(149,177);
}

// Tenths of a decibel of a power: 10 log10(p), to about a tenth.
inline int tenthsDb(uint64_t p) {
    if(!p)return 0;
    const int top=63-__builtin_clzll(p);
    const uint32_t part=top>=8?static_cast<uint32_t>(p>>(top-8))&255u:static_cast<uint32_t>(p<<(8-top))&255u;
    // log2(1+x) is x, and x(1-x) times 0.344 more, within 0.01.
    const uint32_t log2q8=part+((part*(256-part)*88u)>>16);
    return static_cast<int>((static_cast<uint32_t>(top)*256u+log2q8)*30103u/256000u);
}

// 512 samples to 512 powers: the mean taken off, a Hann window, a radix-2 transform that leaves
// its results in bit-reversed places. Values stay under 25 bits.
class Transform {
public:
    Transform() {
        for(std::size_t i=0;i<N;++i) {
            const double turn=2.0*3.14159265358979323846*static_cast<double>(i)/N;
            cos_[i]=static_cast<int16_t>(std::lround(32767.0*std::cos(turn)));
            window_[i]=static_cast<int16_t>(std::lround(16383.5*(1.0-std::cos(turn))));
        }
    }
    // `sample(i,re,im)` gives sample i, each part -512 to 511, a higher radio frequency turning
    // the positive way. Returns whether any sample was at the converter's end stop.
    template<class Sample> bool run(Sample sample) {
        int32_t sumRe=0,sumIm=0;bool clipped=false;
        for(std::size_t i=0;i<N;++i) {
            int re=0,im=0;sample(i,re,im);
            clipped|=re<=-512 || re>=511 || im<=-512 || im>=511;
            re_[i]=re;im_[i]=im;sumRe+=re;sumIm+=im;
        }
        for(std::size_t i=0;i<N;++i) {
            // Sixteenths of a sample step from here on.
            re_[i]=static_cast<int32_t>((int64_t(re_[i]*int32_t(N)-sumRe)*window_[i])>>20);
            im_[i]=static_cast<int32_t>((int64_t(im_[i]*int32_t(N)-sumIm)*window_[i])>>20);
        }
        for(std::size_t half=N/2,stride=1;half;half/=2,stride*=2) {
            for(std::size_t k=0;k<half;++k) {
                const int32_t c=cos_[k*stride],s=cos_[(k*stride+N/4)&(N-1)];      // cos and -sin.
                for(std::size_t a=k;a<N;a+=2*half) {
                    const std::size_t b=a+half;
                    const int32_t dr=re_[a]-re_[b],di=im_[a]-im_[b];
                    re_[a]+=re_[b];im_[a]+=im_[b];
                    re_[b]=static_cast<int32_t>((int64_t(dr)*c-int64_t(di)*s)>>15);
                    im_[b]=static_cast<int32_t>((int64_t(dr)*s+int64_t(di)*c)>>15);
                }
            }
        }
        return clipped;
    }
    // The power `bin` steps of 39 kHz from the centre, -256 to 255.
    uint64_t power(int bin) const {
        unsigned from=static_cast<unsigned>(bin)&(N-1),at=0;
        for(unsigned bits=0;bits<9;++bits){at=at*2+(from&1);from/=2;}
        return static_cast<uint64_t>(int64_t(re_[at])*re_[at])+static_cast<uint64_t>(int64_t(im_[at])*im_[at]);
    }
private:
    static constexpr std::size_t N=burstSamples;
    std::array<int16_t,N> cos_{},window_{};
    std::array<int32_t,N> re_{},im_{};
};

// Steps of a sweep's own, for a radio that cannot be tuned where a band's steps lie: `count` centres from
// `firstMHz`, `apartMHz` apart. Of each burst the half of that either side of its centre is kept, so every place
// is one step's as on the handheld (a place heard by two steps is heard twice as often, and in busy air the
// band's quiet is lost); the first step's low side and the last's high side are kept `edgeMHz` out instead, if
// that is more, where the radio's filter is known to pass it (under 10: the samples go no further). With no
// count the band's own steps are taken, 6 MHz kept either side, as on the handheld.
struct Plan {uint16_t firstMHz=0;uint8_t apartMHz=0,count=0,edgeMHz=0;};

// One band's sweeps. Call add() for every burst of a step, then next(); it says when a sweep ends.
class Sweep {
public:
    static constexpr std::size_t rows=96;
    static constexpr uint8_t unheard=255;

    explicit Sweep(uint8_t band=0) {start(band);}
    void start(uint8_t band) {
        band_=band&1;step_=0;sweeps_=0;filled_=0;newest_=0;clippedBursts_=bursts_=0;
        power_.fill(0);live_.fill(unheard);held_.fill(0);
        for(auto& row:history_)row.fill(unheard);
    }
    const Band& band() const {return bands[band_];}
    uint8_t bandIndex() const {return band_;}
    std::size_t step() const {return step_;}
    unsigned centerMHz() const {return centerAt(step_);}
    // The steps taken: the band's own, or a plan's. A new plan begins the sweeps again, and outlives start().
    void plan(Plan p) {plan_=p;start(band_);}
    std::size_t stepCount() const {return plan_.count?plan_.count:band().steps();}
    unsigned centerAt(std::size_t step) const {return plan_.count?plan_.firstMHz+static_cast<unsigned>(step)*plan_.apartMHz:band().centerMHz(step);}

    void add(const Transform& t,bool clipped) {
        ++bursts_;clippedBursts_+=clipped;
        const int low=band().lowMHz*1000,center=static_cast<int>(centerMHz())*1000;
        constexpr int reach=static_cast<int>(burstSamples*stepMHz/2/sampleMHz);                     // 153 bins: 6 MHz.
        int down=reach,up=reach;
        if(plan_.count) {
            const int half=static_cast<int>(burstSamples*plan_.apartMHz/2/sampleMHz);
            const int edge=std::max(half,static_cast<int>(burstSamples*std::min<unsigned>(plan_.edgeMHz,sampleMHz/2-1)/sampleMHz));
            down=step_==0?edge:half;up=step_+1==plan_.count?edge:half;
        }
        for(int bin=-down;bin<=up;++bin) {
            if(bin>=-2 && bin<=2)continue;              // The receiver's own leak at its centre.
            const int khz=center+bin*static_cast<int>(sampleMHz)*1000/static_cast<int>(burstSamples)-low;
            if(khz<0)continue;
            const std::size_t cell=static_cast<std::size_t>(khz)/band().cellKHz;
            if(cell<band().cells())power_[cell]=std::max(power_[cell],t.power(bin));
        }
    }
    // The step is done, heard or not. True when it was the last one and a new row is there.
    bool next() {
        if(++step_<stepCount())return false;
        step_=0;finish();return true;
    }
    // A whole sweep worked out by another radio (a lent node's, core/node_link.h's Rows): `count` places from
    // `first`, each decibels over that sweep's own quiet or `unheard`. It takes its place as a sweep of this
    // one's does: the newest row, and each place's loudest of late. False, and nothing taken, past the band.
    bool row(const uint8_t* levels,std::size_t first,std::size_t count,int quietTenths) {
        if(!levels || first+count>band().cells())return false;
        ++sweeps_;quiet_=quietTenths;
        newest_=filled_?(newest_+1)%rows:0;
        filled_=std::min(filled_+1,rows);
        for(std::size_t i=0;i<band().cells();++i) {
            const uint8_t level=i>=first && i<first+count?levels[i-first]:unheard;
            live_[i]=level==unheard?unheard:std::min<uint8_t>(level,99);
            history_[newest_][i]=live_[i];
            if(live_[i]!=unheard)held_[i]=std::max(held_[i],live_[i]);
        }
        return true;
    }
    uint32_t sweeps() const {return sweeps_;}
    // Decibels over the quiet, or `unheard`.
    uint8_t live(std::size_t cell) const {return live_[cell];}
    uint8_t held(std::size_t cell) const {return held_[cell];}
    void forgetHeld() {held_.fill(0);}
    // Row 0 is the newest.
    std::size_t rowsFilled() const {return filled_;}
    uint8_t past(std::size_t row,std::size_t cell) const {
        return row<filled_?history_[(newest_+rows-row)%rows][cell]:unheard;
    }
    // Of the last whole sweep: its quiet in tenths of a decibel (for the serial line and for
    // setting the gain), and how many of its bursts hit the converter's end stop.
    int quietTenths() const {return quiet_;}
    unsigned burstsTaken() const {return lastBursts_;}
    unsigned burstsClipped() const {return lastClipped_;}
    // The loudest place within `reach` places of `cell`, for a finger that is wider than one.
    std::size_t loudestNear(std::size_t cell,std::size_t reach) const {
        const std::size_t from=cell>reach?cell-reach:0,to=std::min(band().cells()-1,cell+reach);
        std::size_t best=std::min(cell,to);
        for(std::size_t i=from;i<=to;++i)if(held_[i]>held_[best])best=i;
        return best;
    }
private:
    void finish() {
        std::array<int16_t,mostCells> level{},sorted{};std::size_t heard=0;
        const std::size_t count=band().cells();
        for(std::size_t i=0;i<count;++i) {
            if(!power_[i]){level[i]=-1;continue;}
            level[i]=static_cast<int16_t>(tenthsDb(power_[i]));sorted[heard++]=level[i];
        }
        power_.fill(0);
        lastBursts_=bursts_;lastClipped_=clippedBursts_;bursts_=clippedBursts_=0;
        ++sweeps_;
        newest_=filled_?(newest_+1)%rows:0;
        filled_=std::min(filled_+1,rows);
        if(heard) {
            std::nth_element(sorted.begin(),sorted.begin()+heard/4,sorted.begin()+heard);
            quiet_=sorted[heard/4];
        }
        for(std::size_t i=0;i<count;++i) {
            live_[i]=level[i]<0?unheard:static_cast<uint8_t>(std::clamp((level[i]-quiet_+5)/10,0,99));
            history_[newest_][i]=live_[i];
            if(live_[i]!=unheard)held_[i]=std::max(held_[i],live_[i]);
        }
    }
    uint8_t band_=0;Plan plan_{};std::size_t step_=0,filled_=0,newest_=0;uint32_t sweeps_=0;
    int quiet_=0;unsigned bursts_=0,clippedBursts_=0,lastBursts_=0,lastClipped_=0;
    std::array<uint64_t,mostCells> power_{};
    std::array<uint8_t,mostCells> live_{},held_{};
    std::array<std::array<uint8_t,mostCells>,rows> history_{};
};

// One gain for a whole sweep, so its places compare. Down two steps when more than one burst in
// twenty hit the end stop, up one when none did for eight sweeps.
class Gain {
public:
    void limits(unsigned most) {most_=most;value_=std::min(value_,most_);if(!set_){value_=most_*3/4;set_=true;}}
    unsigned value() const {return value_;}
    void swept(unsigned bursts,unsigned clipped) {
        if(clipped*20>bursts){value_=value_>2?value_-2:0;clean_=0;}
        else if(clipped)clean_=0;
        else if(++clean_>=8){clean_=0;if(value_<most_)++value_;}
    }
private:
    unsigned value_=0,most_=0,clean_=0;bool set_=false;
};
}
