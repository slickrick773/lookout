#pragma once
#include "node_diagnostics.h"
#include <algorithm>
#include <cstring>
namespace lookout {
// Which nodes have gone quiet and which have come, for NODES on a board that manages. The dealing lets a node go after
// fifteen seconds without a word, and its row went with it: one that comes and goes could not be told from the rest.
// Here its row stays, marked GONE, with the seconds since it was heard; when it is heard again it is marked BACK for a
// minute, and how often it has gone is kept. One not had before is marked NEW for a minute, once the first have been
// here that long. Marked rows come first. A row that stays GONE is let go after ten minutes.
// Pure: no radio, and the clock is given.
class NodeComings {
public:
    static constexpr std::size_t most=mostNodes+16;
    static constexpr uint32_t markMs=60000,keepMs=600000;
    // A handheld says where it is to everyone, unanswered, and a good half of that is missed: ten seconds without a word
    // is chance. Its row stays as it is until it has been quiet this long.
    static constexpr uint32_t handQuietMs=30000;
    // The live rows in, up to `room` rows out in the same place. How many there are now.
    std::size_t step(NodeDiagnostics* rows,std::size_t count,std::size_t room,uint32_t now) {
        if(!any_ && count){any_=true;firstAt_=now;}
        for(Kept& k:kept_)k.here=false;
        for(std::size_t i=0;i<count;++i) {
            NodeDiagnostics& d=rows[i];Kept* k=find(d);const uint32_t heard=now-d.ageMs;
            if(!k) {
                k=place();if(!k)continue;                       // More than there is room for: listed, and not followed.
                *k=Kept{};k->used=true;
                if(now-firstAt_>=markMs){k->mark=NodeDiagnostics::Coming::New;k->markAt=now;}
            } else if(k->gone) {
                k->gone=false;k->silentMs=heard-k->heardAt;k->mark=NodeDiagnostics::Coming::Back;k->markAt=now;lastSilentMs_=k->silentMs;
            }
            if(k->mark!=NodeDiagnostics::Coming::None && now-k->markAt>=markMs)k->mark=NodeDiagnostics::Coming::None;
            k->here=true;k->heardAt=heard;
            d.coming=k->mark;d.timesGone=k->times;d.silentMs=k->silentMs;
            k->last=d;
        }
        for(Kept& k:kept_)if(k.used && !k.here) {
            if(k.last.handheld && !k.gone && now-k.heardAt<handQuietMs) {
                if(count<room){rows[count]=k.last;rows[count++].ageMs=now-k.heardAt;}
                continue;
            }
            if(!k.gone){k.gone=true;++k.times;++drops_;}
            if(now-k.heardAt>=keepMs){k=Kept{};continue;}
            if(count>=room)continue;
            NodeDiagnostics& d=rows[count++];d=k.last;
            d.ageMs=now-k.heardAt;d.coming=NodeDiagnostics::Coming::Gone;d.timesGone=k.times;
        }
        // Marked ones first, each kind in the order it had.
        std::stable_sort(rows,rows+count,[](const NodeDiagnostics& a,const NodeDiagnostics& b){return rank(a)<rank(b);});
        return count;
    }
    // NODES switched off, or the nodes here now accepted as all there are: those gone are nobody's any more.
    void clear() {for(Kept& k:kept_)k=Kept{};any_=false;}
    // For the cable, counts only: times any went, how many have, the most by one, and the last silence that ended.
    struct Figures {uint32_t drops=0,most=0,lastSilentMs=0;unsigned went=0,gone=0;};
    Figures figures() const {
        Figures f;f.drops=drops_;f.lastSilentMs=lastSilentMs_;
        for(const Kept& k:kept_)if(k.used){f.went+=k.times!=0;f.gone+=k.gone;f.most=std::max<uint32_t>(f.most,k.times);}
        return f;
    }
private:
    struct Kept {NodeDiagnostics last{};uint32_t heardAt=0,markAt=0,silentMs=0;uint16_t times=0;NodeDiagnostics::Coming mark=NodeDiagnostics::Coming::None;bool used=false,here=false,gone=false;};
    static int rank(const NodeDiagnostics& d) {using C=NodeDiagnostics::Coming;return d.coming==C::Gone?0:d.coming==C::Back?1:d.coming==C::New?2:3;}
    Kept* find(const NodeDiagnostics& d) {for(Kept& k:kept_)if(k.used && k.last.handheld==d.handheld && !std::memcmp(k.last.id,d.id,3))return &k;return nullptr;}
    Kept* place() {
        for(Kept& k:kept_)if(!k.used)return &k;
        Kept* old=nullptr;for(Kept& k:kept_)if(k.gone && (!old || static_cast<int32_t>(k.heardAt-old->heardAt)<0))old=&k;   // The longest gone gives its place up.
        return old;
    }
    Kept kept_[most];uint32_t firstAt_=0,drops_=0,lastSilentMs_=0;bool any_=false;
};
}
