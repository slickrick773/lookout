#pragma once
// The signal of each alert over the last five minutes, for its page: the strongest reading in each
// seven and a half seconds, with gaps where it was not heard. Kept by the alert's key for the 32
// heard last; nothing is written anywhere.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace lookout {
class AlertTrail {
public:
    static constexpr std::size_t points=40,kept=32;
    static constexpr uint32_t stepMs=7500;
    using Line=std::array<int8_t,points>;
    void add(uint32_t key,int8_t dbm,uint32_t heardAtMs) {
        if(!key || dbm>=0 || dbm<-120)return;
        One* o=find(key);
        const uint32_t step=heardAtMs/stepMs;
        if(!o) {
            o=&all_[0];
            for(auto& a:all_){if(!a.key){o=&a;break;}if(int32_t(a.step-o->step)<0)o=&a;}    // The longest unheard makes way.
            *o={};o->key=key;o->step=step;o->best=dbm;
        }
        if(int32_t(step-o->step)>0) {
            for(uint32_t k=1,gap=std::min<uint32_t>(step-o->step,points);k<=gap;++k)o->line[(o->step+k)%points]=0;
            o->step=step;
        } else if(o->step-step>=points)return;
        int8_t& cell=o->line[step%points];
        if(!cell || dbm>cell)cell=dbm;
        o->best=std::max(o->best,dbm);
    }
    // Oldest first, ending now; 0 where nothing was heard.
    Line line(uint32_t key,uint32_t nowMs) const {
        Line out{};const One* o=find(key);if(!o)return out;
        const uint32_t now=nowMs/stepMs;
        for(std::size_t i=0;i<points;++i) {
            const uint32_t step=now-uint32_t(points-1-i);
            if(int32_t(step-o->step)<=0 && o->step-step<points)out[i]=o->line[step%points];
        }
        return out;
    }
    int8_t best(uint32_t key) const {const One* o=find(key);return o?o->best:int8_t(0);}      // The strongest of all, or 0.
private:
    struct One {uint32_t key=0,step=0;Line line{};int8_t best=0;};
    const One* find(uint32_t key) const {for(const auto& o:all_)if(key && o.key==key)return &o;return nullptr;}
    One* find(uint32_t key) {return const_cast<One*>(static_cast<const AlertTrail*>(this)->find(key));}
    std::array<One,kept> all_{};
};
}
