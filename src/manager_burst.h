#pragma once
// What SPECTRUM on the 4.3" board, swept from bursts of raw receiver samples, needs and that is no register: when the next
// burst is due, what the radio wrote and did not write, which of
// 32 bands was loudest, and where a sweep for the handheld's SPECTRUM page (spectrum_sweep.h) steps on a radio
// that is tuned to Wi-Fi channels alone. Pure: no radio, no clock, no memory of its own but what it is handed.
// The board's side is firmware/s31_43c_manager/main/manager_burst_run.h.
#include "spectrum_sweep.h"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace lookout::manager::burst {
constexpr uint32_t marker=0xF5A3C196u;         // Written before a burst, to see what the radio wrote over.
constexpr uint32_t rateMost=100;               // Bursts a second, at most.
constexpr unsigned bands_=32;                  // The transform's bands (`bands`, below).

// When a burst is due. One at each period and never two closer than a period: time in which bursts were not
// asked for, or the task was kept from running, is not made up afterwards.
class Pace {
public:
    explicit Pace(uint32_t perSecond=10) {rate(perSecond);}
    void rate(uint32_t perSecond) {rate_=perSecond<1?1:perSecond>rateMost?rateMost:perSecond;}
    uint32_t rate() const {return rate_;}
    uint32_t periodUs() const {return 1000000u/rate_;}
    // Nothing is owed from before this.
    void rest() {begun_=false;}
    bool due(int64_t nowUs) {
        if(begun_ && nowUs-last_<static_cast<int64_t>(periodUs()))return false;
        begun_=true;last_=nowUs;
        return true;
    }
private:
    uint32_t rate_=10;int64_t last_=0;bool begun_=false;
};

// When bursts are to stop by themselves. A burst the radio never says it finished holds both cores for the
// whole wait, so a few in a row end the bursts: three, and one that finishes begins the count again.
constexpr uint32_t unfinishedMost=3;
class Patience {
public:
    // After each burst. True when this one is the last to be borne.
    bool spent(bool finished) {
        if(finished){row_=0;return false;}
        return ++row_>=unfinishedMost;
    }
    void rest() {row_=0;}
    uint32_t row() const {return row_;}
private:
    uint32_t row_=0;
};

// What the radio left in the memory kept for it. `words` begin where the burst lands, and the burst is the
// first `count` of them; the rest of what is kept follows. Every word held the marker beforehand.
struct Left {
    uint32_t inside=0;                         // Of the burst's own words, still the marker: not written.
    uint32_t outside=0;                        // Beyond the burst, no longer the marker: written where nothing should be.
};
// A sample that happens to equal the marker counts as not written: one in four thousand million.
// With `mend` the words written outside are made the marker again, so that each is counted once.
template<typename Word> Left look(Word* words,uint32_t count,uint32_t kept,bool mend=true) {
    Left left;
    if(count>kept)count=kept;
    for(uint32_t i=0;i<count;++i)if(words[i]==marker)++left.inside;
    for(uint32_t i=count;i<kept;++i)if(words[i]!=marker){++left.outside;if(mend)words[i]=marker;}
    return left;
}

// A SWEEP, the handheld's way (spectrum_sweep.h): the band in steps, a few bursts at each, the steps of one turn
// of the radio reckoned once the radio is back. This radio is tuned to Wi-Fi channels' centres alone, so the
// steps are a plan of those: every other channel from 1 to 13, 10 MHz apart, where the handheld's are 12, or all
// thirteen, 5 MHz apart, which no one turn holds. Each place is one step's, as on the handheld: 5 MHz kept either
// side of a centre, or 2.5. The band's two ends lie beyond that, and they are its quiet: the first step is kept
// 9 MHz down and the last 9 MHz up (at Wi-Fi's own filter setting this radio passes about 11,
// measured). So the band is heard from 2403 to 2481 MHz.
// plan() takes the cable's BURST,STEPS,n and BURST,EDGE,n.
constexpr uint8_t edgeLeast=5,edgeMost=9;
inline constexpr spectrum::Plan planOdd{2412,10,7,edgeMost},planAll{2412,5,13,edgeMost};
constexpr spectrum::Plan plan(uint32_t steps,uint32_t edge) {
    spectrum::Plan p=steps==planAll.count?planAll:planOdd;
    p.edgeMHz=static_cast<uint8_t>(edge<edgeLeast?edgeLeast:edge>edgeMost?edgeMost:edge);
    return p;
}
constexpr std::size_t stepsMost=13;            // Steps of one turn, at most: never more than a sweep.
constexpr uint8_t channelOf(unsigned mhz) {return static_cast<uint8_t>((mhz-2407u)/5u);}
constexpr uint32_t sweepRateMost=10;           // Turns a second, at most.
constexpr uint32_t eachMost=8,eachUnlessSaid=4; // Bursts at each step: the handheld's four.
constexpr uint32_t settleUnlessSaid=2000,settleMost=9999;   // Microseconds waited after a tuning before the first burst: the handheld's.
inline uint32_t sweepRate(uint32_t asked) {return asked<1?1:asked>sweepRateMost?sweepRateMost:asked;}
inline uint32_t sweepEach(uint32_t asked) {return asked<1?1:asked>eachMost?eachMost:asked;}
// Whether what is still to do fits in the turn: `gone` of `bound` is used, and `need` more would be. When it
// does not the sweep is cut short: the radio goes back with what it has.
inline bool fits(uint32_t goneUs,uint32_t needUs,uint32_t boundUs) {return goneUs<boundUs && needUs<=boundUs-goneUs;}
// The sweep's side of the radio's arbiter (own_radio.h), at every pass of the product's loop, as
// manager_spectrum_turn.h is SPECTRUM's. Pure: no radio, no clock. The arbiter is asked for turns only while a
// sweep is due and wanted, or one has the radio; a turn given and not wanted by then is let go by asking no
// more, the radio never said to be away; and one taken that the task then did nothing with is handed back,
// usually before the arbiter hears of it (unused()); when not, the arbiter counts a turn the radio stayed for.
class Guest {
public:
    struct Counts {
        uint32_t taken=0;                      // Turns the radio was taken in.
        uint32_t lapsed=0;                     // Turns given when no sweep was wanted any more: not taken.
        uint32_t unused=0;                     // Turns taken that the task did nothing with: handed straight back.
    };
    // Before the arbiter's step. `nothingDone`: the task found no sweep to make of the turn it was handed, and
    // never moved the radio. The radio is then not the guest's, and the arbiter is not told it ever was.
    void unused(bool nothingDone) {if(nothingDone && busy_){busy_=false;++counts_.unused;}}
    // Whether the guest has the radio: the arbiter is told it is nowhere.
    bool busy() const {return busy_;}
    // What the arbiter is asked at this pass, once: not for the one pass after a sweep ends, so that the arbiter
    // ends that turn and counts its rest before it gives another.
    bool asks() {const bool ask=ask_ && !skip_;skip_=false;return ask;}
    // After the arbiter's step. `wants`: a sweep is due and still wanted. `granted`: the arbiter said Turn at
    // this pass, to this guest. `may`: nothing else has the radio or is to have it. `over`: the task has put
    // the radio back since the last pass. True: the radio is the sweep's from now.
    bool step(bool wants,bool granted,bool may,bool over) {
        if(over && busy_){busy_=false;skip_=true;}
        if(granted && !granted_)told_=used_=false;          // A turn newly given.
        granted_=granted;
        ask_=may && (busy_ || wants);
        // One sweep to a turn: the arbiter goes on saying Turn for a turn's whole time, and a second sweep begun
        // in what is left of it would have no rest before it.
        if(busy_ || used_ || !may || !granted)return false;
        if(!wants){if(!told_){told_=true;++counts_.lapsed;}return false;}
        busy_=used_=true;++counts_.taken;
        return true;
    }
    const Counts& counts() const {return counts_;}
private:
    Counts counts_{};bool busy_=false,ask_=false,skip_=false,granted_=false,told_=false,used_=false;
};
// Whose a turn is, with two guests on one arbiter: settled at the pass it is given, the first guest's if it
// wanted one then, and the other is not told of it.
class Share {
public:
    // `turn`: the arbiter said Turn at this pass. `firstWants`: the first guest asked for turns. True: the second's.
    bool second(bool turn,bool firstWants) {
        if(turn && !was_)second_=!firstWants;
        was_=turn;
        return turn && second_;
    }
private:
    bool was_=false,second_=false;
};

// THE ROOMS: the sweep's working room and the page's, two large blocks of external memory, had only while they
// are wanted (the page open, or the cable's sweeps asked) and given back after, so that the rest of the board
// has the memory. Pure: it takes and frees nothing itself, and says when the loop is to.
//
// Two tasks use the rooms. The loop's own draws the page from them and is the only one that takes and frees
// them. The bursts' task writes the working room in a turn and in the arithmetic after it. So that nothing
// is freed under that task there are two words between them, and no clock:
//   lent()      the loop's, published by it after every step(): the task may use the rooms;
//   taskHolds   the task's: it may be using them. At the top of its loop, holding no lock and with no turn
//               in hand, the task says it holds, THEN reads lent(); only if that still says yes does it touch
//               a room in that round, and otherwise it says it holds nothing.
// To give back, the loop first says they are lent no more (the step that finds them unwanted: it frees
// nothing), and only at a LATER step, with the task's word read after that was published, may it free. If
// the task said it holds before the loop said no more, the loop reads that and waits. If it says so after,
// the task reads "no more" straight afterwards and touches nothing. So there is no order of the two in which
// the task uses a room the loop has freed.
// Wanted again before they were freed, they are lent again as they are: nothing freed, nothing taken.
// Refused (one of the two not to be had): tried again only when the page is opened anew or the cable asks
// anew, not at every pass.
class Rooms {
public:
    enum class Do : uint8_t {
        Nothing,
        Take,                                  // Find both now, tell the page of its room, then took(). With one not had, free the other.
        Give,                                  // Tell the page its room is gone, then free both. They are no longer had from this step on.
    };
    struct Now {
        bool page=false;                       // The page is open.
        bool cable=false;                      // The cable asked for sweeps with no page.
        bool turn=false;                       // A turn of the radio is in hand, or asked, for the sweep.
        bool taskHolds=false;                  // The task's word, read at this pass.
        bool painting=false;                   // A frame is being drawn: the page is not changed under it.
        bool away=false;                       // The radio is off the meeting channel in anyone's turn: nothing slow is done now.
    };
    struct Counts {uint32_t takes=0,gives=0,refused=0;};
    Do step(const Now& n) {
        const bool wanted=n.page || n.cable;
        if((n.page && !page_) || (n.cable && !cable_))refused_=false;     // Opened anew, or asked anew.
        page_=n.page;cable_=n.cable;
        switch(state_) {
        case State::None:
            if(!wanted || refused_ || n.painting || n.away || n.turn)return Do::Nothing;
            state_=State::Taking;
            return Do::Take;
        case State::Taking: return Do::Nothing;               // took() is still to be said.
        case State::Lent:
            if(!wanted)state_=State::Recalled;                 // Never freed in the step that says so: the task's word is older than it.
            return Do::Nothing;
        case State::Recalled:
            if(wanted){state_=State::Lent;return Do::Nothing;}
            if(n.turn || n.taskHolds || n.painting)return Do::Nothing;
            state_=State::None;++counts_.gives;
            return Do::Give;
        }
        return Do::Nothing;
    }
    // After Take: whether both were had.
    void took(bool both) {
        if(state_!=State::Taking)return;
        if(both){state_=State::Lent;++counts_.takes;}
        else {state_=State::None;refused_=true;++counts_.refused;}
    }
    bool had() const {return state_==State::Lent || state_==State::Recalled;}
    bool lent() const {return state_==State::Lent;}
    bool refused() const {return refused_;}    // The last asking was refused, and nothing new has asked since.
    const Counts& counts() const {return counts_;}
private:
    enum class State : uint8_t {None,Taking,Lent,Recalled};
    State state_=State::None;bool page_=false,cable_=false,refused_=false;Counts counts_{};
};

// The receiver's gain held for the bursts: a step of its table, 1 to 71, as the probe held it (46 of 71 there,
// and the build's own -DS31_BURST_GAIN). 0: not held, the radio sets it.
constexpr uint32_t gainMost=71;
// One sample's two parts, each -512 to 511, as the handheld's are laid out.
inline void sample(uint32_t word,int& re,int& im) {
    re=static_cast<int32_t>(word<<12)>>22;im=static_cast<int32_t>(word<<22)>>22;
}

// The transform: 256 points, a Hann window, the mean taken off, the powers gathered into 32 bands with the
// lowest frequency first. Its tables and its working room are one block the caller finds memory for.
constexpr unsigned points=256,bands=bands_;
struct Bands {
    float hann[points],turnRe[points/2],turnIm[points/2],re[points],im[points];
    float power[bands];                        // Summed over the bursts added since clear().
    float fine[points/2];                      // The same in pairs of points, 128 across the span: for a page.
    uint32_t added=0;
    void begin() {
        const float pi=3.14159265358979f;
        for(unsigned i=0;i<points;++i)hann[i]=0.5f-0.5f*std::cos(2.0f*pi*static_cast<float>(i)/static_cast<float>(points));
        for(unsigned i=0;i<points/2;++i) {
            turnRe[i]=std::cos(-2.0f*pi*static_cast<float>(i)/static_cast<float>(points));
            turnIm[i]=std::sin(-2.0f*pi*static_cast<float>(i)/static_cast<float>(points));
        }
        clear();
    }
    void clear() {for(float& p:power)p=0;for(float& p:fine)p=0;added=0;}
    // A burst of `count` samples, a multiple of 256: each 256 transformed, their powers added.
    template<typename Word> void add(const Word* words,uint32_t count) {
        for(uint32_t piece=0;piece+points<=count;piece+=points) {
            float reMean=0,imMean=0;
            for(unsigned i=0;i<points;++i) {
                int r,m;sample(words[piece+i],r,m);
                re[i]=static_cast<float>(r);im[i]=static_cast<float>(m);reMean+=re[i];imMean+=im[i];
            }
            reMean/=points;imMean/=points;
            for(unsigned i=0;i<points;++i){re[i]=(re[i]-reMean)*hann[i];im[i]=(im[i]-imMean)*hann[i];}
            turn();
            for(unsigned bin=0;bin<points;++bin) {
                const unsigned place=(bin+points/2)%points;           // The lowest frequency first.
                const float p=re[bin]*re[bin]+im[bin]*im[bin];
                power[place*bands/points]+=p;
                // The middle point is where the mean was taken off: left out of its pair, its neighbour counted twice.
                if(place!=points/2)fine[place/2]+=place==points/2+1?p+p:p;
            }
        }
        ++added;
    }
    // The loudest band since clear(), 0 to 31; -1 with nothing added.
    int peak() const {
        if(!added)return -1;
        int best=0;
        for(unsigned i=1;i<bands;++i)if(power[i]>power[best])best=static_cast<int>(i);
        return best;
    }
private:
    void turn() {
        for(unsigned i=1,j=0;i<points;++i) {
            unsigned bit=points>>1;
            for(;j&bit;bit>>=1)j^=bit;
            j^=bit;
            if(i<j){float t=re[i];re[i]=re[j];re[j]=t;t=im[i];im[i]=im[j];im[j]=t;}
        }
        for(unsigned length=2;length<=points;length<<=1) {
            const unsigned stride=points/length;
            for(unsigned start=0;start<points;start+=length)
                for(unsigned k=0;k<length/2;++k) {
                    const float c=turnRe[k*stride],s=turnIm[k*stride];
                    const unsigned a=start+k,z=a+length/2;
                    const float r=re[z]*c-im[z]*s,m=re[z]*s+im[z]*c;
                    re[z]=re[a]-r;im[z]=im[a]-m;re[a]+=r;im[a]+=m;
                }
        }
    }
};

// A BURST'S SHAPE, from the page's own transform of it (spectrum::Transform, 512 bins of 39 kHz): how far the
// middle stands over the sides. The middle is the bins within 2 MHz of the centre, the receiver's own leak at the
// very centre left out as the sweep leaves it out; the sides those more than 5 MHz from it; each a mean of powers.
// A burst is NARROW when the middle is more than 8 dB over the sides: a hump at the very centre of what the
// receiver was tuned to, which no Wi-Fi network is (one fills its 20 MHz). What makes such a burst is not
// known. A real narrow sender that happens to sit at a centre is called narrow too.
constexpr int shapeNearBins=51,shapeFarBins=128,shapeLeakBins=2;
constexpr int narrowOverTenths=80;
struct Shape {int tenths=0;bool narrow=false;};    // Middle over sides in tenths of a dB.
inline Shape shape(const spectrum::Transform& t) {
    uint64_t near=0,far=0;int nearCount=0,farCount=0;
    for(int bin=-255;bin<=255;++bin) {
        const int off=bin<0?-bin:bin;
        if(off<=shapeLeakBins)continue;
        if(off<=shapeNearBins){near+=t.power(bin)>>8;++nearCount;}        // Eight bits less each: the sums stay in 64 bits.
        else if(off>=shapeFarBins){far+=t.power(bin)>>8;++farCount;}
    }
    Shape s;
    near/=static_cast<uint64_t>(nearCount);far/=static_cast<uint64_t>(farCount);
    if(!near && !far)return s;
    s.tenths=spectrum::tenthsDb(near?near:1)-spectrum::tenthsDb(far?far:1);
    s.narrow=s.tenths>narrowOverTenths;
    return s;
}
}
