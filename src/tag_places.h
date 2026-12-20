#pragma once
// Whether a tag has come along: how many places, each far from the others, the same address has been heard in
// while you were there. Ten minutes beside a neighbour's tag and ten minutes with one in your bag look alike
// by the clock; three places four hundred metres apart do not. So such a tag is told sooner than by the clock.
// The clock still counts where there is no position, and where nobody moves.
//
// The idea is from the colonelpanichacks app's published notes; the code and the numbers below are ours. A
// tag that changes its address starts again. A car that keeps pace with you on the same road is told too.
//
// Places are kept in memory only, for as long as the tag is heard, and never written anywhere.
// Pure: no clock, no GPS. One task adds and another asks count() for showing; a short lock keeps the
// asker from reading a record while it is being given to another tag.
#include "gpx_track.h"
#include <array>
#include <mutex>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout {
class TagPlaces {
public:
    static constexpr std::size_t most=48,enough=3;
    static constexpr double apartM=400;
    static constexpr uint32_t leastMs=5*60000,forgetMs=15*60000;
    // Heard now, here. True once it has been heard in `enough` places over at least `leastMs`.
    bool heard(const uint8_t address[6],uint32_t nowMs,bool fix,double latitude,double longitude) {
        const std::lock_guard<std::mutex> held(lock_);
        Tag* t=find(address);
        if(!t) {
            if(!fix)return false;
            t=&tags_[0];
            for(auto& other:tags_){if(!other.places){t=&other;break;}if(int32_t(other.lastMs-t->lastMs)<0)t=&other;}   // The longest unheard gives way.
            *t=Tag{};std::memcpy(t->address,address,6);t->firstMs=nowMs;
        } else if(nowMs-t->lastMs>=forgetMs){t->places=0;t->firstMs=nowMs;}
        t->lastMs=nowMs;
        if(fix && t->places<enough) {
            bool far=true;
            for(uint8_t i=0;i<t->places;++i)far=far && gpx::Gate::metresApart(t->north[i],t->east[i],latitude,longitude)>=apartM;
            if(far){t->north[t->places]=static_cast<float>(latitude);t->east[t->places]=static_cast<float>(longitude);++t->places;}
        }
        return t->places>=enough && nowMs-t->firstMs>=leastMs;
    }
    uint8_t count(const uint8_t address[6]) const {
        const std::lock_guard<std::mutex> held(lock_);
        for(const auto& t:tags_)if(t.places && !std::memcmp(t.address,address,6))return t.places;
        return 0;
    }
private:
    struct Tag {uint8_t address[6]{};uint8_t places=0;float north[enough]{},east[enough]{};uint32_t firstMs=0,lastMs=0;};   // A float is good to a metre here.
    Tag* find(const uint8_t address[6]) {
        for(auto& t:tags_)if(t.places && !std::memcmp(t.address,address,6))return &t;
        return nullptr;
    }
    std::array<Tag,most> tags_{};
    mutable std::mutex lock_;
};
}
