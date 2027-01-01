#pragma once
// What a manager says to a node that says Hello: the same dealing as the handheld's, for a board that is
// not one. Which nodes listen for Bluetooth is node_roles.h; which channels each of the rest sweeps, and at
// what stay, is SCAN PLAN's (node_scan_plan.h); this keeps who is live, what radio each has said it has, and
// what each says of itself for the NODES pages (node_diagnostics.h), and whether each is getting through its
// sweeps as the handheld judges that (node_health.h): by the count of sweeps in its Hello, never by its
// being heard. Counts only. One caller at a time: a board that asks from two tasks guards it.
#include "drone_age.h"
#include "node_channel_record.h"
#include "node_diagnostics.h"
#include "node_health.h"
#include "node_record.h"
#include "node_roles.h"
#include "node_scan_plan.h"
#include "skateboard/core/node_link.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout::manager {
class Deal {
public:
    static constexpr std::size_t most=mostNodes;           // As many as a handheld takes.
    static constexpr uint32_t goneMs=15000;                // How long a silent node counts, as on the handheld.
    static constexpr uint16_t dwellMs=110;
    // A node's Hello: its place is kept or found, the roles dealt again, and `plan` is what to tell it.
    // False if every place holds a live node. `active`: whether the nodes ask (PASSIVE SCAN off); `chosen`:
    // SCAN PLAN as the page has it, which is every node's from its next Hello. `lent`: a node that is out of the
    // round for this board (manager_lend.h), or null: it is never asked to listen for Bluetooth, the others are
    // dealt the channels as if it were not there, and it is told again the plan it had, to take up when it is back.
    bool hello(const uint8_t id[3],const skateboard::core::nodelink::Status& status,uint32_t now,bool active,skateboard::core::nodelink::Plan& plan,int8_t signal=0,
               const nodeplan::Chosen& chosen={},const uint8_t* lent=nullptr) {
        namespace link=skateboard::core::nodelink;
        std::size_t slot=find(id);
        if(slot==most){slot=0;while(slot<most && live(nodes_[slot],now))++slot;}
        if(slot==most)return false;
        Node& n=nodes_[slot];
        if(!n.used || std::memcmp(n.id,id,3)){n=Node{};std::memcpy(n.id,id,3);}
        const bool again=n.used && status.upSeconds<n.status.upSeconds;
        // It says it has finished more sweeps than at its last Hello, in the role it had until now. Before build 4
        // the count was of sweeps tried, which says nothing (node_health.h).
        const bool more=n.used && !again && status.build>=4 && static_cast<int32_t>(status.sweeps-n.status.sweeps)>0,wasBluetooth=n.bluetooth;
        if(again){++n.restarts;restarted_={restarted_.count+1,n.status.upSeconds,status.reset};n.channels.restarted();n.chipSaid=false;n.progress.reset();}      // It started again while this board was listening: on what firmware is not known, so how warm it was is let go, and its sweeps are counted anew.
        n.apartMs=n.used?DroneAge::apart(n.apartMs,now-n.at):UINT32_MAX;
        n.used=true;n.at=now;n.build=status.build;n.status=status;n.signal=signal;
        NodeRoles::One each[most];
        const auto away=[lent](const Node& one){return lent && one.used && !std::memcmp(one.id,lent,3);};
        for(std::size_t i=0;i<most;++i)
            each[i]={live(nodes_[i],now),nodes_[i].build>=NodeRoles::firstBuild && (nodes_[i].radio&link::BluetoothLe)!=0 && !away(nodes_[i]),nodes_[i].bluetooth,!(nodes_[i].radio&link::Wifi5Ghz),!(nodes_[i].radio&(link::Wifi24Ghz|link::Wifi5Ghz|link::Wifi6Ghz))};
        NodeRoles::deal(each,most);
        for(std::size_t i=0;i<most;++i){nodes_[i].bluetooth=each[i].bluetooth;nodes_[i].lent=away(nodes_[i]);}
        if(more)++(wasBluetooth?sweeps_.bluetooth:sweeps_.wifi);
        plan=link::Plan{};plan.active=active;plan.dwellMs=dwellMs;
        if(n.bluetooth){plan.bluetooth=true;plan.inquire=inquires_ && (n.radio&link::BluetoothClassic) && status.build>=NodeRoles::firstClassic;n.asked=plan;n.channels.reset();progressed(n,status,plan,now,again);return true;}
        if(away(n) && n.asked.count && !n.asked.bluetooth) {      // Lent: it sweeps nothing now, and is not judged by its sweeps.
            plan=n.asked;plan.active=active;n.asked=plan;n.progress.reset();
            return true;
        }
        const bool wide=n.radio&link::Wifi5Ghz;
        std::size_t place=0,total=0;
        for(std::size_t i=0;i<most;++i)
            if(live(nodes_[i],now) && !nodes_[i].bluetooth && bool(nodes_[i].radio&link::Wifi5Ghz)==wide && (i==slot || !away(nodes_[i]))){if(i<slot)++place;++total;}
        nodeplan::deal(chosen,wide,place,total,dwellMs,plan);
        n.asked=plan;
        progressed(n,status,plan,now,again);
        // Its channel picture keeps these channels, and the meeting channel a node of build 8 on scans at each visit.
        uint8_t covered[link::Plan::most+1];std::memcpy(covered,plan.channels,plan.count);
        const bool meeting=status.build>=8;
        if(meeting)covered[plan.count]=link::reportChannel;
        n.channels.asked(covered,plan.count+(meeting?1u:0u));
        return true;
    }
    // SKIMMER SEARCH: whether a node on Bluetooth that can is asked to inquire for Classic devices, from its next Hello.
    void inquires(bool on) {inquires_=on;}
    // Whether a live node has been asked to, at its last Hello.
    bool classicNow(uint32_t now) const {for(const Node& n:nodes_)if(live(n,now) && n.asked.bluetooth && n.asked.inquire)return true;return false;}
    // A node's scan totals for one channel, from its ScanTotals frame: the channel picture on its page.
    void scanTotals(const uint8_t id[3],uint8_t channel,const skateboard::core::nodelink::ScanCounts& counts) {
        const std::size_t slot=find(id);
        if(slot<most)nodes_[slot].channels.scanTotals(channel,counts);
    }
    // A node's Activity: how long it listened on each channel and what it counted there, kept with its channel
    // picture as the handheld keeps it (a channel outside its plan too, where there is room). False for a node
    // this board does not know: left.
    bool activity(const uint8_t id[3],const skateboard::core::ChannelCount* counts,std::size_t count) {
        const std::size_t slot=find(id);
        if(slot==most)return false;
        for(std::size_t i=0;i<count;++i)nodes_[slot].channels.activity(counts[i]);
        return true;
    }
    // A node's Detail: what it says of its plan, its queue and its sends. One this board does not know is left.
    void detail(const uint8_t id[3],const skateboard::core::nodelink::Diagnostics& said) {
        const std::size_t slot=find(id);
        if(slot<most){nodes_[slot].detail=said;nodes_[slot].detailed=true;}
    }
    // A node's Chip: how warm it says its chip is, kept until it says again or starts again. One this board
    // does not know is left, and so is a Chip that gives no temperature.
    void chip(const uint8_t id[3],const skateboard::core::nodelink::ChipNow& said) {
        const std::size_t slot=find(id);
        if(slot<most && (said.marks&skateboard::core::nodelink::HasTemperature)){nodes_[slot].chipSaid=true;nodes_[slot].chipCelsius=said.celsius;}
    }
    // What this board took of one frame a node handed over (manager_feed.h says how each row fared), for that
    // node's line in the nodes file, and the channel each network was heard on, for the channels file. False
    // for a node this board does not know: counted for nobody, as the handheld leaves a Report from a node
    // that has not said Hello.
    bool took(const uint8_t id[3],uint32_t rows,uint32_t rowsNew,uint32_t rowsRepeat,uint32_t rowsNoRoom,const uint8_t* channels=nullptr,std::size_t count=0) {
        const std::size_t slot=find(id);
        if(slot==most)return false;
        Node& n=nodes_[slot];
        ++n.frames;n.rows+=rows;n.rowsNew+=rowsNew;n.rowsRepeat+=rowsRepeat;n.rowsNoRoom+=rowsNoRoom;
        for(std::size_t i=0;i<count;++i)n.channels.network(channels[i]);
        return true;
    }
    // For the nodes and channels files (manager_logs.h), a place at a time: false for a place with no live
    // node. `record` is the node as the handheld's nodes file has one, all but the pass and how many are live,
    // which the caller knows; `channels` is its channel picture as it stands, whose counts then start again
    // (what the node's page shows of it stays).
    bool logged(std::size_t place,uint32_t now,NodeRecord& record,NodeChannels& channels) {
        namespace link=skateboard::core::nodelink;
        if(place>=most || !live(nodes_[place],now))return false;
        Node& n=nodes_[place];
        record=NodeRecord{};
        record.atMs=now;std::memcpy(record.id,n.id,3);record.ageMs=sinceHeard(now,n.at);record.signal=n.signal;record.build=n.status.build;
        record.askedChannels=n.asked.count;record.appliedChannels=n.status.channels;record.upSeconds=n.status.upSeconds;record.sweeps=n.status.sweeps;
        record.sent=n.status.sent;record.gaveUp=n.status.refused;record.detailed=n.detailed;record.restartsSeen=n.restarts;record.reset=n.status.reset;record.starts=n.status.starts;
        if(n.detailed) {
            record.dwellMs=n.detail.dwellMs;record.active=n.detail.active;record.queue=n.detail.held;record.queueMost=n.detail.heldMost;
            record.dropped=n.detail.dropped;record.delivered=n.detail.delivered;record.retries=n.detail.retries;
            record.scanCounted=n.detail.scanCounted;record.scanOver=n.detail.scanOver;
            record.asAsked=n.asked.bluetooth?!n.status.channels && n.asked.active==n.detail.active:
                           n.asked.count && n.asked.count==n.status.channels && n.asked.dwellMs==n.detail.dwellMs && n.asked.active==n.detail.active && link::planSum(n.asked)==n.detail.planSum;
        }
        record.frames=n.frames;record.rows=n.rows;record.rowsNew=n.rowsNew;record.rowsRepeat=n.rowsRepeat;record.rowsNoRoom=n.rowsNoRoom;
        channels=n.channels;n.channels.written();
        return true;
    }
    // Every live node as the NODES pages show one, as the handheld fills them. How many were written.
    // `selected`, the node whose page is open or null: its channel picture is copied to `snapshot`.
    std::size_t diagnostics(NodeDiagnostics* out,std::size_t room,uint32_t now,const uint8_t* selected=nullptr,NodeChannels* snapshot=nullptr) const {
        namespace link=skateboard::core::nodelink;
        std::size_t count=0;
        for(const Node& n:nodes_) {
            if(!live(n,now) || !out || count>=room)continue;
            NodeDiagnostics& d=out[count++];d={};
            if(selected && snapshot && !std::memcmp(selected,n.id,3))*snapshot=n.channels;
            std::memcpy(d.id,n.id,3);d.ageMs=sinceHeard(now,n.at);d.build=n.status.build;d.uptimeSeconds=n.status.upSeconds;
            d.sweeps=n.status.sweeps;d.restarts=n.restarts;d.signal=n.signal;
            d.askedChannels=n.asked.count;d.askedDwellMs=n.asked.dwellMs;d.askedSum=link::planSum(n.asked);d.askedActive=n.asked.active;
            d.askedBluetooth=n.asked.bluetooth;d.askedClassic=n.asked.inquire;d.appliedBluetooth=n.status.build>=NodeRoles::firstBuild && !n.status.channels;
            d.appliedChannels=n.status.channels;d.notDelivered=n.status.refused;d.detailed=n.detailed;
            d.chipSaid=n.chipSaid;d.chipCelsius=n.chipCelsius;
            if(n.detailed) {
                d.appliedDwellMs=n.detail.dwellMs;d.appliedSum=n.detail.planSum;d.appliedActive=n.detail.active;
                d.held=n.detail.held;d.heldMost=n.detail.heldMost;d.dropped=n.detail.dropped;d.delivered=n.detail.delivered;d.retries=n.detail.retries;
            }
        }
        return count;
    }
    // A place as the board knows it, for choosing a node to lend (manager_lend.h) and for how old a drone's place from it may
    // be (drone_age.h): `apartMs` is how far apart its last two visits were, the most there is with only one. `live` false: nobody there.
    struct Seen {bool live=false,bluetooth=false;uint8_t id[3]{};uint16_t build=0;uint8_t radio=0;int8_t signal=0;uint32_t apartMs=UINT32_MAX;};
    Seen seen(std::size_t place,uint32_t now) const {
        Seen s;
        if(place>=most || !live(nodes_[place],now))return s;
        const Node& n=nodes_[place];
        s.live=true;s.bluetooth=n.bluetooth;std::memcpy(s.id,n.id,3);s.build=n.build;s.radio=n.radio;s.signal=n.signal;s.apartMs=n.apartMs;
        return s;
    }
    // The place a node has, or `most`.
    std::size_t place(const uint8_t id[3]) const {return find(id);}
    // What a node says its radio has. A node that has not said is taken for one from before the frame.
    void radio(const uint8_t id[3],uint8_t marks) {const std::size_t slot=find(id);if(slot<most)nodes_[slot].radio=marks;}
    std::size_t live(uint32_t now) const {std::size_t n=0;for(const Node& one:nodes_)n+=live(one,now);return n;}
    // Those of them that sweep Wi-Fi for this board: not one that listens for Bluetooth, nor one whose radio has no
    // Wi-Fi to sweep with, nor one that is lent. With none, its own radio looks for networks (manager_solo.h).
    std::size_t sweeping(uint32_t now) const {
        namespace link=skateboard::core::nodelink;
        std::size_t n=0;for(const Node& one:nodes_)n+=live(one,now) && !one.bluetooth && !one.lent && (one.radio&(link::Wifi24Ghz|link::Wifi5Ghz|link::Wifi6Ghz));
        return n;
    }
    // Hellos, since a start, in which a node said it had finished more sweeps than at its Hello before: from
    // nodes sweeping Wi-Fi, and from nodes listening for Bluetooth (the passes of their scan). Word that a
    // scan is going on, whether or not anything was heard and handed over.
    struct Sweeps {uint32_t wifi=0,bluetooth=0;};
    Sweeps sweeps() const {return sweeps_;}
    // Whether the live nodes are finishing sweeps: every one must be, and one that has stalled is not hidden
    // by the rest. Unknown with none live, or with one too old to say.
    NodeScanState scanState(uint32_t now) const {
        bool any=false;NodeScanState all=NodeScanState::Healthy;
        for(const Node& n:nodes_)if(live(n,now) && !n.lent){any=true;all=NodeScanProgress::combine(all,n.progress.state(now));}   // A lent node sweeps nothing, by this board's own asking.
        return any?all:NodeScanState::Unknown;
    }
    // Whether this node is one this board holds now: it has said Hello here within the time a silent node counts.
    // Whether a node not yet here could be given a place: a board that takes all asks before it says so to one.
    bool room(uint32_t now) const {for(const Node& one:nodes_)if(!live(one,now))return true;return false;}
    bool holds(const uint8_t id[3],uint32_t now) const {const std::size_t slot=find(id);return slot<most && live(nodes_[slot],now);}
    // Nodes that started again while this board listened: how many times, and of the last one how long it had been
    // up and why its chip says it started (esp_reset_reason). For the cable, and no word of which node.
    struct Restarted {uint32_t count=0,upSeconds=0;uint8_t why=0;};
    Restarted restarted() const {return restarted_;}
    std::size_t bluetooth(uint32_t now) const {std::size_t n=0;for(const Node& one:nodes_)n+=live(one,now) && one.bluetooth;return n;}
private:
    struct Node {
        bool used=false,bluetooth=false,lent=false,detailed=false,chipSaid=false;int8_t chipCelsius=0;uint8_t id[3]{};uint8_t radio=skateboard::core::nodelink::radioBefore;uint16_t build=0,restarts=0;uint32_t at=0,apartMs=UINT32_MAX;int8_t signal=0;
        skateboard::core::nodelink::Status status;skateboard::core::nodelink::Diagnostics detail;skateboard::core::nodelink::Plan asked;
        NodeChannels channels;NodeScanProgress progress;
        uint32_t frames=0,rows=0,rowsNew=0,rowsRepeat=0,rowsNoRoom=0;   // Of what it handed over, since this board first heard it: the nodes file's.
    };
    // A Hello says the plan just scanned: the larger of that and the plan now told is allowed for until the
    // next Hello confirms the change, and a plan that changed begins the wait anew. A node that listens for
    // Bluetooth reports no channels; its sweeps are its scan's passes. The handheld's own rule.
    static void progressed(Node& n,const skateboard::core::nodelink::Status& status,const skateboard::core::nodelink::Plan& plan,uint32_t now,bool again) {
        uint32_t assignment=2166136261u;
        for(unsigned i=0;i<plan.count;++i)assignment=(assignment^plan.channels[i])*16777619u;
        assignment=(assignment^uint32_t(plan.active))*16777619u;
        if(plan.bluetooth)assignment=(assignment^2u)*16777619u;
        if(plan.bluetooth)n.progress.observe(status.build,status.sweeps,NodeRoles::healthChannels,NodeRoles::healthDwellMs,now,again,assignment);
        else if(!status.channels)n.progress.reset();
        else n.progress.observe(status.build,status.sweeps,std::max<unsigned>(status.channels,plan.count),plan.dwellMs,now,again,assignment);
    }
    static bool live(const Node& n,uint32_t now) {return n.used && sinceHeard(now,n.at)<goneMs;}
    std::size_t find(const uint8_t id[3]) const {std::size_t i=0;while(i<most && !(nodes_[i].used && !std::memcmp(nodes_[i].id,id,3)))++i;return i;}
    Node nodes_[most];Sweeps sweeps_;Restarted restarted_;bool inquires_=false;
};
}
