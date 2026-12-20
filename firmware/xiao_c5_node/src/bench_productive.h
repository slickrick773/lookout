// Lookout bench policy: a direct Wi-Fi HIGH makes its assigned channel eligible
// for a single extra visit per ordinary sweep for the next fifteen seconds.
#pragma once
#include "skateboard/core/node_link.h"
#include "skateboard/core/table_tracker.h"
#include "../../ws_c5_35/src/watchlist_data.h"
#include "../../../src/name_watchlist.h"

namespace productive {
inline bool directHigh(const uint8_t* address,const char* name,uint8_t flags) {
    namespace core=skateboard::core;
    static constexpr core::Watchlist rules{lookout::watchdata::entries,
        sizeof(lookout::watchdata::entries)/sizeof(core::WatchEntry),nullptr,0,
        lookout::nameWatchShippedEntries,lookout::nameWatchShipped};
    core::NetworkRow row{};
    std::memcpy(row.bssid,address,sizeof row.bssid);
    std::snprintf(row.name,sizeof row.name,"%s",name);
    row.flags=flags;
    return rules.tier(core::NetworkKind::match(rules,row))==core::watchAlert;
}
struct Recent {
    using Plan=skateboard::core::nodelink::Plan;
    bool known[Plan::most]{};
    uint32_t heard[Plan::most]{};
    unsigned cursor=0;
    void observe(const Plan& plan,uint8_t channel,uint32_t now) {
        for(unsigned i=0;i<plan.count;++i)if(plan.channels[i]==channel) {
            known[i]=true;heard[i]=now;return;
        }
    }
    uint8_t choose(const Plan& plan,uint32_t now) {
        if(plan.count<2)return 0;
        for(unsigned n=0;n<plan.count;++n) {
            const unsigned i=(cursor+n)%plan.count;
            if(!known[i])continue;
            if(now-heard[i]>=15000){known[i]=false;continue;}
            cursor=(i+1)%plan.count;
            return plan.channels[i];
        }
        return 0;
    }
};
}
