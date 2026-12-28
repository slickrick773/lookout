#pragma once
// When SPECTRUM's next 5 GHz row is drawn on the 4.3" board. The rows come over the air from whoever sweeps for it: a node
// hands over two at a visit, a visit a second, and drawn as they came the page moved in jumps; a handheld hands over each as it
// is swept, three or so a second. So each is drawn a little sooner after the last than they come on the whole, and sooner
// yet with two or more waiting, so that none pile up. Pure: no clock. One caller.
#include <algorithm>
#include <cstdint>
namespace lookout::manager {
class RowPace {
public:
    static constexpr uint32_t mostMs=430,leastMs=90,quietMs=3000;
    // Every pass of the loop. `taken`: rows that have come since the start, a count that only grows and may wrap.
    void came(uint32_t taken,uint32_t now) {
        const uint32_t n=taken-taken_;
        if(!n)return;
        const uint32_t gone=now-at_;
        if(any_ && gone<quietMs)every_=(every_*3+gone/n)/4;
        any_=true;taken_=taken;at_=now;
    }
    // How long after the last row was drawn the next is, with `waiting` there.
    uint32_t gap(std::size_t waiting) const {
        const uint32_t one=std::clamp(every_*15/16,leastMs,mostMs);
        return waiting>=2?std::max(leastMs,one*7/12):one;
    }
private:
    uint32_t taken_=0,at_=0,every_=460;bool any_=false;   // 460: a node's, as measured.
};
}
