#pragma once
// The manager's first page: one handheld's ride as it happens, from what that handheld says of itself
// once a second (SHARE POSITION, Skateboard's Position frame). The manager sends nothing.
//
// Heard is what is known, from the frames alone. Page draws it: counts in tiles and, beside them, the
// way driven, by the same drawing a saved drive's TRACK page uses (drive_track_page.h). No map is under
// it. Fleet is the nodes, each from its own Hello as the manager's radio overhears it on the meeting
// channel: a tile for each under the way driven. With squares to draw from (manager_map.h) the way is
// drawn over a map wherever it fits one whole, and plain as before wherever it does not. The place is kept in memory only, for the drawing: nothing here writes it anywhere or puts it in
// words. A second handheld heard is not followed while the first has a fix: it has a tile ahead of the nodes', which says which it
// is, and a block on the map where it is, if that is in the room. The nodes are every node heard, whichever
// handheld each works for: NODES counts them all, and a tile says what a node is doing, not whose it is.
#include "node_diagnostics.h"
#include "drive_route.h"
#include "driven_way.h"
#include "drive_track_page.h"
#include "manager_map.h"
#include "skateboard/core/node_link.h"
#include "skateboard/runtime.h"
#include "skateboard/slick.h"
#include <cstdio>
#include <cstring>
namespace lookout::manager {
namespace link=skateboard::core::nodelink;

class Heard {
public:
    static constexpr uint32_t otherAfterMs=30000;      // A second handheld is taken once the first has been silent this long.
    static constexpr uint32_t noFixMs=5000;            // Or once the first has had no fix for this long, is not recording, and the second has one.
    static constexpr uint32_t quietMs=5000;            // No frame for this long: the way from the last place to the next is not known.
    static constexpr uint16_t restartOver=600;         // More numbers than this skipped is the handheld starting again, not frames missed.
    static constexpr double spacingMetres=5;
    // Handhelds heard that are not the one followed: what each last said, in the order of their addresses.
    static constexpr std::size_t mostOthers=3;
    static constexpr uint32_t otherFreshMs=10000,otherForgetMs=120000;
    // How long a handheld may be silent and still be counted in the header. About half of what they say is heard here, as each is
    // on this board's channel for part of its sweep only: at ten seconds one that was on and near was told as a node lost.
    static constexpr uint32_t otherCountedMs=30000;
    struct Other {uint8_t from[3]{};link::PositionNow last{};uint32_t at=0;int8_t signal=0;};
    Heard() {clear();}
    // One frame, from the sender whose address ends `from`. False for one from a handheld that is not the one followed.
    bool take(const uint8_t from[3],const link::PositionNow& p,uint32_t nowMs,int8_t signal=0) {
        if(any_ && std::memcmp(from,from_,3)) {
            if(nowMs-at_<otherAfterMs) {
                ++others_;keep(from,p,nowMs,signal);
                // This board has no GPS: following one with no fix beside one that has leaves it with no place, and no drive can begin
                // there. One chosen by a tap is kept, and so is one that is recording.
                if(chosen_ || !(p.marks&link::HasFix) || (last_.marks&(link::HasFix|link::Recording)) || nowMs-fixAt_<noFixMs)return false;
                for(std::size_t i=0;i<otherCount_;++i)if(!std::memcmp(other_[i].from,from,3)){change(i);++turned_;return true;}
                return false;
            }
            clear();drop(from);                        // It is the one followed now, and no longer another.
        }
        // A recording begun: the way is that drive's from its first place on, as on the handheld. Until there is one, what was drawn
        // stays. One already under way when this handheld is first heard, or still under way after a silence, begins nothing. A handheld
        // whose numbers have gone back has restarted, and what it records then is another.
        const bool again=any_ && p.sequence<last_.sequence && link::positionsMissed(last_.sequence,p.sequence)>restartOver;
        // A recording ended: the way stays that drive's, and its end is the last place heard while it was recording. Where the handheld
        // is in the word that says so is no part of the drive: that word comes a second on, or, with words missed, as long after as
        // it was unheard. One that never had a place leaves what was drawn as it is.
        if(any_ && (last_.marks&link::Recording) && !(p.marks&link::Recording) && !freshOwed_ && route_.pointCount){finished_=true;stood_=false;}
        if(!(p.marks&link::Recording))freshOwed_=false;
        else if(any_ && (again || !(last_.marks&link::Recording)))freshOwed_=true;
        bool broke=!any_;
        if(!any_ || (p.marks&link::HasFix))fixAt_=nowMs;
        if(any_) {
            const uint16_t skipped=link::positionsMissed(last_.sequence,p.sequence);
            if(skipped>restartOver)broke=true;else missed_+=skipped;
            if(nowMs-at_>=quietMs)broke=true;
        }
        std::memcpy(from_,from,3);any_=true;at_=nowMs;last_=p;signal_=signal;++heard_;
        if(!(p.marks&link::HasFix)){gapNext_=true;return true;}
        if(finished_ && !(p.marks&link::Recording)) {
            // The end is left by the handheld's own distance (driven_way.h), but from the first place heard after it and not from the
            // flag: a handheld unheard for the last of its drive is far from the flag when it is heard again, and has left nothing.
            const drives::Route::Point at{drives::Route::millionths(link::degreesOf(p.latitudeE7)),drives::Route::millionths(link::degreesOf(p.longitudeE7)),false};
            if(!stood_){stood_=true;stoodAt_=at;}
            if(drives::Route::apart(stoodAt_,at)<drives::DrivenWay::leftM)return true;
            clearTrail();                              // It has been left: from here on as with nothing recorded.
        }
        if(freshOwed_)clearTrail();
        // A place after a break is joined to the last one by a dashed line: the way between is not known.
        route_.point(link::degreesOf(p.latitudeE7),link::degreesOf(p.longitudeE7),(broke || gapNext_) && route_.any);
        gapNext_=false;++places_;
        return true;
    }
    // How a handheld itself is, by its Handheld frame: kept beside whichever it is, followed or not, until it says again.
    void about(const uint8_t from[3],const link::HandheldNow& said) {
        About* at=nullptr;
        for(auto& one:about_)if(one.used && !std::memcmp(one.from,from,3))at=&one;
        if(!at){at=&about_[aboutNext_];aboutNext_=(aboutNext_+1)%(mostOthers+1);}
        at->used=true;std::memcpy(at->from,from,3);at->said=said;
    }
    void clearTrail() {route_.clear();route_.spacing=spacingMetres;gapNext_=freshOwed_=finished_=stood_=false;places_=0;}
    void clear() {clearTrail();any_=chosen_=false;heard_=missed_=others_=0;at_=0;last_={};std::memset(from_,0,3);}
    bool any() const {return any_;}
    // The way is that of a drive that is over, and its newest place that drive's end. Not while another is being recorded, though until
    // that one has a place the old way is still what is drawn.
    bool finished() const {return finished_ && !(last_.marks&link::Recording);}
    const link::PositionNow& last() const {return last_;}
    uint32_t heard() const {return heard_;}
    uint32_t missed() const {return missed_;}
    uint32_t others() const {return others_;}
    uint32_t places() const {return places_;}
    uint32_t sinceMs(uint32_t nowMs) const {return any_?nowMs-at_:0;}
    const uint8_t* from() const {return from_;}        // The end of the address of the handheld followed.
    int8_t signal() const {return signal_;}            // What its last frame came at.
    // Whether this address is a handheld heard lately, the one followed or another: who may tell this board an alert.
    // Another board that manages says its own alerts to everyone, and is no handheld: it never says where it is.
    bool hand(const uint8_t from[3],uint32_t nowMs) const {
        if(any_ && !std::memcmp(from,from_,3) && nowMs-at_<otherForgetMs)return true;
        for(std::size_t i=0;i<otherCount_;++i)if(!std::memcmp(from,other_[i].from,3) && nowMs-other_[i].at<otherForgetMs)return true;
        return false;
    }
    // Every handheld heard within `otherFreshMs`, the one followed first, as rows for the NODES page
    // (node_diagnostics.h). How many were written.
    std::size_t hands(NodeDiagnostics* out,std::size_t room,uint32_t nowMs) const {
        std::size_t count=0;
        const auto row=[&](const uint8_t from[3],const link::PositionNow& p,uint32_t at,int8_t signal) {
            if(!out || count>=room || sinceHeard(nowMs,at)>=otherFreshMs)return;
            NodeDiagnostics& d=out[count++];d={};
            std::memcpy(d.id,from,3);d.ageMs=sinceHeard(nowMs,at);d.signal=signal;d.handheld=true;
            d.handFix=p.marks&link::HasFix;d.handRecording=p.marks&link::Recording;d.handSatellites=p.satellites;d.handNodes=p.nodes;
            d.handNetworks=p.networks;d.handBluetooth=p.bluetooth;d.handAlerts=p.alerts;
            for(const auto& one:about_)if(one.used && !std::memcmp(one.from,from,3)) {
                d.handSaid=true;std::memcpy(d.handVersion,one.said.version,3);d.uptimeSeconds=one.said.upSeconds;d.sweeps=one.said.sweeps;d.retries=one.said.retries;
                d.chipSaid=one.said.chip.marks&link::HasTemperature;d.chipCelsius=one.said.chip.celsius;
            }
        };
        if(any_)row(from_,last_,at_,signal_);
        for(std::size_t i=0;i<otherCount_;++i)row(other_[i].from,other_[i].last,other_[i].at,other_[i].signal);
        return count;
    }
    std::size_t otherCount() const {return otherCount_;}
    const Other& other(std::size_t i) const {return other_[i];}
    bool otherFresh(std::size_t i,uint32_t nowMs) const {return nowMs-other_[i].at<otherFreshMs;}
    std::size_t othersFresh(uint32_t nowMs) const {std::size_t n=0;for(std::size_t i=0;i<otherCount_;++i)n+=otherFresh(i,nowMs);return n;}
    // Every handheld counted as here, the one followed among them.
    std::size_t counted(uint32_t nowMs) const {
        std::size_t n=any_ && sinceHeard(nowMs,at_)<otherCountedMs;
        for(std::size_t i=0;i<otherCount_;++i)n+=sinceHeard(nowMs,other_[i].at)<otherCountedMs;
        return n;
    }
    uint32_t othersOver() const {return othersOver_;}  // Frames from handhelds there was no room to keep.
    // Another is followed from here on, by choice: its way starts where it last said it was, and the one
    // followed until now is another. False if there is no such other.
    bool followOther(std::size_t i) {
        if(!change(i))return false;
        chosen_=true;return true;
    }
    uint32_t turned() const {return turned_;}          // How often one with a fix was taken in place of one with none.
    // Others silent for two minutes go. True if any did.
    bool forgetOthers(uint32_t nowMs) {
        std::size_t kept=0;
        for(std::size_t i=0;i<otherCount_;++i)if(nowMs-other_[i].at<otherForgetMs)other_[kept++]=other_[i];
        const bool any=kept!=otherCount_;otherCount_=kept;return any;
    }
    const drives::Route& route() const {return route_;}
private:
    bool change(std::size_t i) {
        if(i>=otherCount_)return false;
        const Other chosen=other_[i];
        Other was;const bool had=any_;
        if(had){std::memcpy(was.from,from_,3);was.last=last_;was.at=at_;was.signal=signal_;}
        drop(chosen.from);clear();
        take(chosen.from,chosen.last,chosen.at,chosen.signal);
        if(had)keep(was.from,was.last,was.at,was.signal);
        return true;
    }
    void keep(const uint8_t from[3],const link::PositionNow& p,uint32_t nowMs,int8_t signal) {
        std::size_t i=0;
        while(i<otherCount_ && std::memcmp(other_[i].from,from,3)<0)++i;
        if(i==otherCount_ || std::memcmp(other_[i].from,from,3)) {
            if(otherCount_==mostOthers){++othersOver_;return;}
            for(std::size_t j=otherCount_;j>i;--j)other_[j]=other_[j-1];
            other_[i]={};std::memcpy(other_[i].from,from,3);++otherCount_;
        }
        other_[i].last=p;other_[i].at=nowMs;other_[i].signal=signal;
    }
    void drop(const uint8_t from[3]) {
        std::size_t kept=0;
        for(std::size_t i=0;i<otherCount_;++i)if(std::memcmp(other_[i].from,from,3))other_[kept++]=other_[i];
        otherCount_=kept;
    }
    struct About {bool used=false;uint8_t from[3]{};link::HandheldNow said{};};
    About about_[mostOthers+1]{};std::size_t aboutNext_=0;     // The one followed and the others; the oldest place is given up first.
    Other other_[mostOthers]{};std::size_t otherCount_=0;uint32_t othersOver_=0;
    drives::Route route_;
    drives::Route::Point stoodAt_{};                   // With `stood_`: the first place heard after the drive that is over.
    link::PositionNow last_{};
    uint8_t from_[3]{};
    bool any_=false,gapNext_=false,freshOwed_=false,finished_=false,stood_=false,chosen_=false;int8_t signal_=0;uint32_t fixAt_=0,turned_=0;
    uint32_t heard_=0,missed_=0,others_=0,places_=0,at_=0;
};

// The nodes, by what each says of itself. A node says Hello at every visit to the meeting channel: to its
// handheld once it has one, to everyone until then. Kept in the order of their addresses, so a tile stays
// where it is.
class Fleet {
public:
    static constexpr std::size_t most=mostNodes;
    // Not the handheld's own limits (node_diagnostics.h): a Hello meant for another is overheard, not asked again.
    static constexpr uint32_t freshMs=10000,forgetMs=120000;
    struct Node {
        uint8_t id[3]{},to[3]{};bool toAll=false;      // Whose Hello it was: the end of the address it went to, or to everyone.
        uint16_t build=0;uint8_t channels=0;           // No channels: it is listening for Bluetooth.
        uint32_t sent=0,refused=0,hellos=0,at=0;int8_t signal=0;
    };
    // True if the roster changed: a node is new, or its build, role or handheld is another.
    bool hello(const uint8_t id[3],const uint8_t to[3],bool toAll,const link::Status& said,int8_t signal,uint32_t nowMs) {
        std::size_t i=0;
        while(i<count_ && std::memcmp(nodes_[i].id,id,3)<0)++i;
        const bool known=i<count_ && !std::memcmp(nodes_[i].id,id,3);
        if(!known) {
            if(count_==most){++over_;return false;}
            for(std::size_t j=count_;j>i;--j)nodes_[j]=nodes_[j-1];
            nodes_[i]={};std::memcpy(nodes_[i].id,id,3);++count_;
        }
        Node& n=nodes_[i];
        const bool changed=!known || n.build!=said.build || (n.channels==0)!=(said.channels==0) || n.toAll!=toAll || (!toAll && std::memcmp(n.to,to,3));
        std::memcpy(n.to,to,3);n.toAll=toAll;n.build=said.build;n.channels=said.channels;n.sent=said.sent;n.refused=said.refused;
        n.signal=signal;n.at=nowMs;++n.hellos;
        return changed;
    }
    // Nodes silent for two minutes go. True if any did.
    bool forget(uint32_t nowMs) {
        std::size_t kept=0;
        for(std::size_t i=0;i<count_;++i)if(nowMs-nodes_[i].at<forgetMs)nodes_[kept++]=nodes_[i];
        const bool any=kept!=count_;count_=kept;return any;
    }
    void clear() {count_=0;over_=0;}
    std::size_t count() const {return count_;}
    const Node& node(std::size_t i) const {return nodes_[i];}
    bool fresh(std::size_t i,uint32_t nowMs) const {return nowMs-nodes_[i].at<freshMs;}
    std::size_t freshCount(uint32_t nowMs) const {std::size_t n=0;for(std::size_t i=0;i<count_;++i)n+=fresh(i,nowMs);return n;}
    uint32_t over() const {return over_;}              // Hellos from nodes there was no room for.
private:
    Node nodes_[most]{};std::size_t count_=0;uint32_t over_=0;
};

class Page final : public skateboard::Application {
public:
    enum : skateboard::Action {ClearTrail=1,FollowView,FollowHand};    // FollowHand+i: the other handheld of tile i.
    Page(skateboard::Input& input,skateboard::Size size):input_(input),size_(size),theme_(skateboard::sized(skateboard::slick,size)) {lay();}
    // A frame the radio heard. Shown at the next tick.
    void take(const uint8_t from[3],const link::PositionNow& p,uint32_t nowMs,int8_t signal=0) {heard_.take(from,p,nowMs,signal);stale_=true;}   // Another's too: its mark moves.
    // A node's Hello the radio overheard: to the address ending `to`, or to everyone.
    void hello(const uint8_t id[3],const uint8_t to[3],bool toAll,const link::Status& said,int8_t signal,uint32_t nowMs) {
        if(fleet_.hello(id,to,toAll,said,signal,nowMs))stale_=true;
    }
    // Where map squares come from, or null for none. Asked for squares whenever the page changes.
    void maps(Squares* from) {maps_=from;stale_=true;}
    // Over a map: the whole way at whatever zoom holds it, or the newest place in the middle at one zoom.
    void follow(bool on) {following_=on;stale_=true;}
    bool following() const {return following_;}
    bool mapped() const {return map_.mapped();}
    const MapTrail& map() const {return map_;}
    void about(const uint8_t from[3],const link::HandheldNow& said) {heard_.about(from,said);}
    const Heard& heard() const {return heard_;}
    const Fleet& fleet() const {return fleet_;}
    const TrackPage& track() const {return track_;}

    const skateboard::Theme& theme() const override {return theme_;}
    uint32_t generation() const override {return input_.generation();}
    skateboard::Action dispatch(skateboard::PointerEvent event,bool ready) override {return input_.dispatch(event,hits(size_),ready);}
    skateboard::Repaint perform(skateboard::Action action) override {
        if(action==ClearTrail){heard_.clearTrail();lay();}
        if(action==FollowView){following_=!following_;lay();}
        if(action>=FollowHand && action<FollowHand+Heard::mostOthers && heard_.followOther(action-FollowHand))lay();
        input_.reset();
        return {};
    }
    // The page changes when a frame comes, and once a second while one is waited for (how long ago the last was).
    // And when a node goes quiet, comes back, or is forgotten.
    bool tick(uint32_t nowMs) override {
        const uint32_t second=heard_.sinceMs(nowMs)/1000;
        if(fleet_.forget(nowMs))stale_=true;
        if(heard_.forgetOthers(nowMs))stale_=true;
        const std::size_t fresh=fleet_.freshCount(nowMs)+heard_.othersFresh(nowMs);
        const uint32_t quiet=fresh<fleet_.count()+heard_.otherCount()?nowMs/1000:0;   // A quiet tile says for how long.
        if(!stale_ && second==shownSecond_ && fresh==shownFresh_ && quiet==shownQuiet_)return false;
        stale_=false;shownSecond_=second;shownFresh_=fresh;shownQuiet_=quiet;now_=nowMs;lay();
        return true;
    }
    skateboard::Repaint refreshed() override {return {{},true,false};}       // Nothing that is touched has moved.

    void paint(skateboard::Painter& p,skateboard::Size s,const skateboard::Theme& t) const override {
        const Layout l=layout(s);
        if(map_.mapped())map_.paint(p,t);
        else {skateboard::OffsetPainter beside(p,l.track.x,0);track_.paint(beside,{l.track.w,l.track.h},t);}
        p.fill({0,0,l.track.x,s.height},t.background);
        if(l.fleet.h) {                                        // A tile for each node, under the way driven.
            p.fill(l.fleet,t.background);p.fill({l.fleet.x,l.fleet.y,l.fleet.w,1},t.border);
            const std::size_t hands=heard_.otherCount();
            for(std::size_t i=0;i<hands;++i) {                 // The other handhelds first: amber while heard, grey once quiet.
                const auto r=tile(l,i);
                const uint16_t color=handFresh_[i]?t.warning:t.muted;
                p.fill(r,t.panel);p.outline(r,color);
                p.label({r.x+2,r.y+3,r.w-4,9},handText_[i][0],color,skateboard::Align::Left,1);
                p.label({r.x+2,r.y+14,r.w-4,9},"HANDHELD",t.text,skateboard::Align::Left,1);
                p.label({r.x+2,r.y+25,r.w-4,9},handText_[i][1],t.muted,skateboard::Align::Left,1);
            }
            for(std::size_t i=0;i<fleet_.count();++i) {
                const auto& n=fleet_.node(i);
                const auto r=tile(l,hands+i);
                // Green: heard in the last ten seconds and working for a handheld. Amber: quiet. Grey: nobody's yet.
                const uint16_t color=n.toAll?t.muted:nodeFresh_[i]?t.success:t.warning;
                p.fill(r,t.panel);p.outline(r,color);
                p.label({r.x+2,r.y+3,r.w-4,9},nodeText_[i][0],color,skateboard::Align::Left,1);
                p.label({r.x+2,r.y+14,r.w-4,9},nodeText_[i][1],t.text,skateboard::Align::Left,1);
                p.label({r.x+2,r.y+25,r.w-4,9},nodeText_[i][2],t.muted,skateboard::Align::Left,1);
            }
        }
        p.fill({l.track.x-1,l.head,1,s.height-l.head},t.border);
        // The head: what this is, and whether the handheld is being heard.
        p.fill({0,0,s.width,l.head},t.panel);p.fill({0,l.head-1,s.width,1},t.border);
        p.label({l.pad,0,s.width/2,l.head},"MANAGER",t.accent,skateboard::Align::Left,t.textScale);
        p.label({s.width/2,0,s.width/2-l.pad,l.head},state_,stateColor(t),skateboard::Align::Right,t.textScale);
        for(unsigned i=0;i<tiles;++i) {
            const auto r=skateboard::cell(l.tiles,static_cast<int>(i),2,tiles/2,l.gap);
            p.panel(r,t);
            p.label({r.x+l.pad,r.y+2,r.w-2*l.pad,9},names[i],t.muted,skateboard::Align::Left,1);
            p.label({r.x+l.pad,r.y+12,r.w-2*l.pad,r.h-14},values_[i],valueColor(i,t),skateboard::Align::Left,t.textScale+1);
        }
        p.button(l.clear,"CLEAR TRAIL",t,false,heard_.places()?skateboard::Availability::Available:skateboard::Availability::Unavailable);
        if(l.follow.h)p.button(l.follow,"FOLLOW",t,following_);
    }
    skateboard::HitList hits(skateboard::Size s) const override {
        skateboard::HitList h;
        const Layout l=layout(s);
        if(heard_.places())h.add(l.clear,ClearTrail);
        if(l.follow.h)h.add(l.follow,FollowView);
        // A tap on another handheld's tile follows that one, while it is being heard.
        for(std::size_t i=0;i<heard_.otherCount();++i)if(handFresh_[i])h.add(tile(l,i),static_cast<skateboard::Action>(FollowHand+i));
        return h;
    }
private:
    static constexpr unsigned tiles=8;
    static constexpr const char* names[tiles]={"GPS","SATELLITES","WI-FI","BLUETOOTH","ALERTS","NODES","RECORDING","HEARD"};
    static constexpr int perRow=8,tileHigh=40;                 // Nodes' tiles: eight across, three lines of small text each.
    struct Layout {skateboard::Rect track,tiles,clear,follow,fleet;int head,pad,gap;};
    // Tile `i` of the strip under the way: the other handhelds, then the nodes.
    static skateboard::Rect tile(const Layout& l,std::size_t i) {
        return skateboard::cell({l.fleet.x+l.gap,l.fleet.y+l.gap,l.fleet.w-2*l.gap,l.fleet.h-2*l.gap},static_cast<int>(i),perRow,l.fleet.h/tileHigh,4);
    }
    Layout layout(skateboard::Size s) const {
        Layout l;
        const int side=s.width*3/10;
        l.pad=6;l.gap=6;
        const int rows=static_cast<int>((heard_.otherCount()+fleet_.count()+perRow-1)/perRow),strip=rows?rows*tileHigh+2*l.gap-4:0;
        l.track={side,0,s.width-side,s.height-strip};
        l.fleet={side,s.height-strip,s.width-side,strip};
        l.head=skateboard::chrome({l.track.w,l.track.h}).header.h;     // The drawing leaves this much at its top, as it does under a frame's header.
        const int button=44;
        l.clear={l.gap,s.height-button-l.gap,side-2*l.gap-1,button};
        l.follow=maps_?skateboard::Rect{l.gap,l.clear.y-button-l.gap,l.clear.w,button}:skateboard::Rect{};   // Only where there is a map to follow over.
        const int under=maps_?l.follow.y:l.clear.y;
        l.tiles={l.gap,l.head+l.gap,side-2*l.gap-1,under-l.head-2*l.gap};
        return l;
    }
    uint16_t stateColor(const skateboard::Theme& t) const {return !heard_.any()?t.muted:shownSecond_>=Heard::quietMs/1000?t.warning:t.success;}
    uint16_t valueColor(unsigned i,const skateboard::Theme& t) const {
        if(i==5)return !fleet_.count()?t.muted:nodesFresh_<fleet_.count()?t.warning:t.text;   // The manager's own count: no handheld is needed for it.
        if(!heard_.any())return t.muted;
        const auto& last=heard_.last();
        if(i==0)return last.marks&link::HasFix?t.success:t.warning;
        if(i==4)return last.alerts?t.danger:t.text;
        if(i==6)return last.marks&link::Recording?t.danger:t.muted;
        return t.text;
    }
    // Every word on the page, made once for each change, since the display asks for the page strip by strip.
    void lay() {
        const auto& last=heard_.last();const bool any=heard_.any();
        const auto number=[&](unsigned i,unsigned long value){if(any)std::snprintf(values_[i],sizeof values_[i],"%lu",value);else std::snprintf(values_[i],sizeof values_[i],"-");};
        std::snprintf(values_[0],sizeof values_[0],"%s",!any?"-":last.marks&link::HasFix?"FIX":"NO FIX");
        number(1,last.satellites);number(2,last.networks);number(3,last.bluetooth);number(4,last.alerts);
        // NODES is every node this board hears, not the count one handheld gives of its own: those heard in the
        // last ten seconds, and of how many if some are quiet.
        nodesFresh_=fleet_.freshCount(now_);
        if(!fleet_.count())std::snprintf(values_[5],sizeof values_[5],"-");
        else if(nodesFresh_==fleet_.count())std::snprintf(values_[5],sizeof values_[5],"%u",static_cast<unsigned>(nodesFresh_));
        else std::snprintf(values_[5],sizeof values_[5],"%u/%u",static_cast<unsigned>(nodesFresh_),static_cast<unsigned>(fleet_.count()));
        std::snprintf(values_[6],sizeof values_[6],"%s",!any?"-":last.marks&link::Recording?"ON":"OFF");
        const unsigned long all=heard_.heard()+heard_.missed();
        if(any)std::snprintf(values_[7],sizeof values_[7],"%lu%%",all?heard_.heard()*100ul/all:0ul);else std::snprintf(values_[7],sizeof values_[7],"-");
        if(!any)std::snprintf(state_,sizeof state_,"NO HANDHELD HEARD");
        else if(shownSecond_<Heard::quietMs/1000)std::snprintf(state_,sizeof state_,"HEARING");
        else std::snprintf(state_,sizeof state_,"SILENT %lu s",static_cast<unsigned long>(shownSecond_));
        for(std::size_t i=0;i<fleet_.count();++i) {
            const auto& n=fleet_.node(i);nodeFresh_[i]=fleet_.fresh(i,now_);
            std::snprintf(nodeText_[i][0],sizeof nodeText_[i][0],"%02X%02X%02X",n.id[0],n.id[1],n.id[2]);
            std::snprintf(nodeText_[i][1],sizeof nodeText_[i][1],"BUILD %u",static_cast<unsigned>(n.build));
            if(n.toAll)std::snprintf(nodeText_[i][2],sizeof nodeText_[i][2],"ALONE");
            else if(!nodeFresh_[i])std::snprintf(nodeText_[i][2],sizeof nodeText_[i][2],"QUIET %luS",static_cast<unsigned long>((now_-n.at)/1000));
            else std::snprintf(nodeText_[i][2],sizeof nodeText_[i][2],"%s",n.channels?"WI-FI":"BLUETOOTH");
        }
        // The other handhelds: a tile each, and a mark on the map for one that says where it is.
        MapTrail::Spot spots[Heard::mostOthers];std::size_t spotCount=0;
        for(std::size_t i=0;i<heard_.otherCount();++i) {
            const auto& o=heard_.other(i);handFresh_[i]=heard_.otherFresh(i,now_);
            std::snprintf(handText_[i][0],sizeof handText_[i][0],"%02X%02X%02X",o.from[0],o.from[1],o.from[2]);
            if(!handFresh_[i])std::snprintf(handText_[i][1],sizeof handText_[i][1],"QUIET %luS",static_cast<unsigned long>((now_-o.at)/1000));
            else std::snprintf(handText_[i][1],sizeof handText_[i][1],"%s",o.last.marks&link::HasFix?"FIX":"NO FIX");
            if(!(o.last.marks&link::HasFix))continue;
            auto& spot=spots[spotCount++];
            spot.north=link::degreesOf(o.last.latitudeE7);spot.east=link::degreesOf(o.last.longitudeE7);spot.quiet=!handFresh_[i];
        }
        const Layout l=layout(size_);
        map_.end(heard_.finished()?MapTrail::End::Flag:MapTrail::End::Dot);
        // Over a map if there is one under the way; the plain drawing when there is not.
        map_.place({l.track.x,l.head,l.track.w,l.track.h-l.head},theme_.textScale,heard_.route(),maps_,following_?MapTrail::View::Following:MapTrail::View::Whole,spots,spotCount);
        if(map_.mapped())return;                               // The plain drawing is not shown over a map: not laid out for nothing.
        track_.place({l.track.w,l.track.h},theme_,&heard_.route(),nullptr,nullptr,0,any?"NO PLACE YET":"WAITING FOR A HANDHELD");
    }
    skateboard::Input& input_;skateboard::Size size_;skateboard::Theme theme_;
    Heard heard_;Fleet fleet_;TrackPage track_;MapTrail map_;Squares* maps_=nullptr;
    bool stale_=false,following_=false;uint32_t shownSecond_=0,shownQuiet_=0,now_=0;std::size_t shownFresh_=0;
    char nodeText_[Fleet::most][3][12]{};bool nodeFresh_[Fleet::most]{};
    char handText_[Heard::mostOthers][2][12]{};bool handFresh_[Heard::mostOthers]{};std::size_t nodesFresh_=0;
    char values_[tiles][12]{};char state_[24]{};
};
}
