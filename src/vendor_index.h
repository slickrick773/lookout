#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace lookout::vendor {
// The public address's top 36 bits plus one. Zero means no lookup.
inline uint64_t key(const uint8_t* address, bool random=false) {
    if(random || (address[0]&3))return 0;
    uint64_t value=0;
    for(unsigned i=0;i<6;++i)value=(value<<8)|address[i];
    return value?(value>>12)+1:0;
}

struct Result {uint64_t key=0;char name[40]{};};

// Reader supplies readAt(offset, buffer, count). Only the card worker calls it.
template<class Reader>
Result lookup(uint64_t requested,uint64_t size,Reader readAt) {
    Result result{};result.key=requested;
    uint8_t header[8];
    if(!requested || !readAt(0,header,sizeof header) || std::memcmp(header,"LOV1",4))return result;
    uint32_t count=0;
    for(unsigned i=0;i<4;++i)count|=uint32_t(header[4+i])<<(8*i);
    constexpr unsigned record=46;
    if(size!=8+uint64_t(count)*record || size>UINT32_MAX)return result;
    for(unsigned bits:{36u,28u,24u}) {
        const auto prefix=((requested-1)>>(36-bits))<<(40-bits);
        uint8_t target[6]={static_cast<uint8_t>(bits)};
        for(unsigned i=0;i<5;++i)target[5-i]=static_cast<uint8_t>(prefix>>(8*i));
        uint32_t lo=0,hi=count;
        while(lo<hi) {
            const auto mid=lo+(hi-lo)/2, offset=8+mid*record;
            uint8_t found[6];
            if(!readAt(offset,found,sizeof found))return result;
            const int cmp=std::memcmp(found,target,sizeof found);
            if(cmp<0)lo=mid+1;
            else if(cmp>0)hi=mid;
            else {
                if(!readAt(offset+6,result.name,sizeof result.name) ||
                   !std::memchr(result.name,0,sizeof result.name))result.name[0]=0;
                return result;
            }
        }
    }
    return result;
}

// Makers' names for a list's rows: a few kept in memory, looked up one at a time. A row asks
// by key; a name not held yet makes that key the one wanted (the first such in a build), and
// the row goes without until the answer comes. A key the card had no name for is asked again
// after `retryAfter` ticks, since the card may have been out.
//
// Whoever fetches sends one empty result when it starts on a key and the real one after it
// (the firmware's poll does): the first empty one for a key is that notice, not an answer.
// An answer that never comes is given up after `giveUpAfter` ticks, so one lost answer cannot
// hold up every other row.
template<std::size_t N=32> class Names {
public:
    static constexpr uint32_t retryAfter=30,giveUpAfter=5;
    void begin() {wanted_=0;}                            // Before each build of the rows.
    uint64_t wanted() const {return wanted_;}
    // `ask` false: only what is already held, and nothing becomes wanted.
    const char* name(uint64_t key,uint32_t tick,bool ask=true) {
        if(!key)return nullptr;
        for(auto& e:entries_)if(e.key==key) {
            if(e.name[0])return e.name;
            if(tick-e.at<retryAfter)return nullptr;      // The card had none, not long ago.
            break;
        }
        if(!ask)return nullptr;
        if(key==noticed_ && tick-noticedAt_>=giveUpAfter){noticed_=0;hold({key,{}},tick);return nullptr;}
        if(!wanted_)wanted_=key;
        return nullptr;
    }
    // True when the result was an answer and is now held.
    bool result(const Result& r,uint32_t tick) {
        if(!r.key)return false;
        if(!r.name[0] && noticed_!=r.key){noticed_=r.key;noticedAt_=tick;return false;}
        noticed_=0;hold(r,tick);
        return true;
    }
private:
    void hold(const Result& r,uint32_t tick) {
        Entry* to=nullptr;
        for(auto& e:entries_)if(e.key==r.key)to=&e;
        if(!to){to=&entries_[next_];next_=(next_+1)%N;}
        to->key=r.key;to->at=tick;std::memcpy(to->name,r.name,sizeof to->name);to->name[sizeof to->name-1]=0;
    }
    struct Entry {uint64_t key=0;uint32_t at=0;char name[40]{};};
    Entry entries_[N]{};std::size_t next_=0;uint64_t wanted_=0,noticed_=0;uint32_t noticedAt_=0;
};

struct Detail {
    uint64_t wanted=0;
    Result cached{};
    const char* label(const uint8_t* address,bool random=false,const char* fallback="UNKNOWN") {
        wanted=key(address,random);
        return wanted && wanted==cached.key && cached.name[0]?cached.name:fallback;
    }
};
}
