#pragma once
// Which nodes a board that manages has had, and whether each one's scan moves: the handheld's own policy
// (node_health.h), kept for a board that is not one. Every node the dealing has listed as live is remembered.
// One that is no longer listed is missing, and stays missing until whoever holds the board accepts the nodes
// there are (ACCEPT LOSS on NODES, ACCEPT on STATUS), or NODES is switched off. A node's scan is judged by the
// sweeps it counts against the plan it was dealt: starting until they move, stalled when they have not moved
// for two rounds of that plan and ten seconds; all the live nodes together are as well as the worst of them.
//
// It is told the live nodes as the dealing lists them for the NODES page (manager_deal.h, node_diagnostics.h),
// about once a second. Who is answered, and whose a node is, are the dealing's: nothing of that is here.
// Counts only. One caller: the page's task.
#include "node_diagnostics.h"
#include "node_health.h"
#include "node_roles.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout::manager {
class Roster {
public:
    static constexpr std::size_t most=NodeHealth::capacity;
    // Every live node as the dealing lists it now. A handheld's row is passed over: it is nobody's node.
    void step(const NodeDiagnostics* live,std::size_t count,uint32_t now) {
        for(Node& n:nodes_)n.live=false;
        if(!live)count=0;
        for(std::size_t i=0;i<count;++i)if(!live[i].handheld)if(Node* n=find(live[i].id))n->live=true;   // First: no place of a node listed now is given away below.
        uint32_t ids[most];live_=0;
        for(std::size_t i=0;i<count;++i) {
            const NodeDiagnostics& d=live[i];
            if(d.handheld)continue;
            Node* n=find(d.id);
            const bool same=n!=nullptr;
            if(!n && !(n=place()))continue;                       // More live nodes than places: it is listed, and not judged.
            // The same node with a shorter time up, or one more start to its name, has started again: what it
            // counted before says nothing of the scan it runs now.
            const bool again=same && (d.restarts!=n->restarts || d.uptimeSeconds+5<n->uptimeSeconds);
            if(!same){*n=Node{};n->used=true;std::memcpy(n->id,d.id,3);}
            if(again){n->progress.reset();++restarts_;}
            n->live=true;n->restarts=d.restarts;n->uptimeSeconds=d.uptimeSeconds;
            if(live_<most)ids[live_++]=NodeHealth::identity(d.id);
            if(!n->remembered){n->remembered=true;health_.seen(NodeHealth::identity(d.id));}
            // What it was asked, as one number: asked something else, its sweeps are counted from now.
            uint32_t assignment=2166136261u;
            for(const uint32_t part:{uint32_t(d.askedSum),uint32_t(d.askedChannels),uint32_t(d.askedActive),uint32_t(d.askedBluetooth?2:0)})assignment=(assignment^part)*16777619u;
            // A node that listens for Bluetooth says no channels; its sweeps are its scan's passes. Its Hello says
            // the plan it has just scanned: the larger of that and what it is asked now is what it is given time for.
            if(d.askedBluetooth)n->progress.observe(d.build,d.sweeps,NodeRoles::healthChannels,NodeRoles::healthDwellMs,now,again,assignment);
            else if(!d.appliedChannels)n->progress.reset();
            else n->progress.observe(d.build,d.sweeps,std::max<unsigned>(d.appliedChannels,d.askedChannels),d.askedDwellMs,now,again,assignment);
        }
        missing_=health_.missing(ids,live_);
    }
    // A node this board has had is not reporting, as of the last step.
    bool missing() const {return missing_;}
    // How the live nodes' scans stand together; unknown with none live.
    NodeScanState scan(uint32_t now) const {
        bool any=false;NodeScanState all=NodeScanState::Healthy;
        for(const Node& n:nodes_)if(n.used && n.live){any=true;all=NodeScanProgress::combine(all,n.progress.state(now));}
        return any?all:NodeScanState::Unknown;
    }
    // The holder accepts the loss: the nodes live now are the nodes this board has. With none live nothing is
    // accepted and the warning stays, as on the handheld. Whether it was taken.
    bool accept() {
        if(!live_)return false;
        uint32_t ids[most];std::size_t count=0;
        for(Node& n:nodes_) {
            if(n.used && n.live){n.remembered=true;ids[count++]=NodeHealth::identity(n.id);}
            else n=Node{};
        }
        health_.accept(ids,count);missing_=false;++accepts_;
        return true;
    }
    // NODES switched off: nothing is remembered, and nothing is missing.
    void reset() {for(Node& n:nodes_)n=Node{};health_.reset();live_=0;missing_=false;}
    std::size_t live() const {return live_;}
    std::size_t remembered() const {std::size_t n=0;for(const Node& one:nodes_)n+=one.used && one.remembered;return n;}
    std::size_t lost() const {std::size_t n=0;for(const Node& one:nodes_)n+=one.used && one.remembered && !one.live;return n;}
    uint32_t accepts() const {return accepts_;}
    uint32_t restarts() const {return restarts_;}
private:
    struct Node {
        bool used=false,live=false,remembered=false;uint8_t id[3]{};uint16_t restarts=0;uint32_t uptimeSeconds=0;
        NodeScanProgress progress;
    };
    Node* find(const uint8_t id[3]) {for(Node& n:nodes_)if(n.used && !std::memcmp(n.id,id,3))return &n;return nullptr;}
    // A free place, or one of a node no longer live: the oldest loss is not kept apart, the warning is (node_health.h).
    Node* place() {
        for(Node& n:nodes_)if(!n.used)return &n;
        for(Node& n:nodes_)if(!n.live)return &n;
        return nullptr;
    }
    Node nodes_[most];NodeHealth health_;
    std::size_t live_=0;bool missing_=false;uint32_t accepts_=0,restarts_=0;
};
}
