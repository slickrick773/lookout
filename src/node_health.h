#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace lookout {
// Progress is separate from node identity/liveness and cannot clear a lost-node
// warning. Build 4 first attests full successful AP sweeps; older counters only
// counted attempts. A first Hello establishes a baseline, never successful work.
enum class NodeScanState : uint8_t {Unknown,Starting,Healthy,Stalled};
class NodeScanProgress {
public:
    // Design policy, not a measured deadline: allow two full-plan budgets,
    // pessimistically charging every channel a 1 s report/retry/overhead margin
    // in addition to dwell, plus the handheld's 10 s health publication period.
    // Node reporting currently budgets 700 ms, a last delivery may take 40 ms,
    // then 60 ms assignment wait; 1 s leaves margin without assuming ideal RF.
    static constexpr uint32_t timeoutMs(unsigned channels,unsigned dwellMs) {
        return 2u*channels*(dwellMs+1000u)+10000u;
    }
    void reset(){*this=NodeScanProgress{};}
    void observe(uint16_t build,uint32_t sweeps,unsigned channels,unsigned dwellMs,
                 uint32_t now,bool restarted=false,uint32_t assignment=0) {
        const bool capable=build>=4 && channels>0 && channels<=64 && dwellMs>0 && dwellMs<=1000;
        if(!capable){reset();return;}
        if(!known_ || restarted || build_!=build || channels_!=channels || dwell_!=dwellMs || assignment_!=assignment) {
            known_=true;advanced_=false;build_=build;channels_=channels;dwell_=dwellMs;
            counter_=sweeps;progressAt_=now;assignment_=assignment;return;
        }
        const int32_t change=static_cast<int32_t>(sweeps-counter_);
        if(change>0){advanced_=true;counter_=sweeps;progressAt_=now;}
        else if(change<0){advanced_=false;counter_=sweeps;progressAt_=now;} // Unannounced reset, not progress.
    }
    NodeScanState state(uint32_t now) const {
        if(!known_)return NodeScanState::Unknown;
        if(uint32_t(now-progressAt_)>=timeoutMs(channels_,dwell_))return NodeScanState::Stalled;
        return advanced_?NodeScanState::Healthy:NodeScanState::Starting;
    }
    // Every live member must demonstrate progress. Failure outranks unavailable
    // evidence, which outranks a pending first sweep; no member masks another.
    static NodeScanState combine(NodeScanState a,NodeScanState b) {
        if(a==NodeScanState::Stalled || b==NodeScanState::Stalled)return NodeScanState::Stalled;
        if(a==NodeScanState::Unknown || b==NodeScanState::Unknown)return NodeScanState::Unknown;
        if(a==NodeScanState::Starting || b==NodeScanState::Starting)return NodeScanState::Starting;
        return NodeScanState::Healthy;
    }
private:
    bool known_=false,advanced_=false;uint16_t build_=0;
    unsigned channels_=0,dwell_=0;uint32_t counter_=0,progressAt_=0,assignment_=0;
};
// Home's policy, not node admission: every identity heard while NODES is on
// must still be live until the owner accepts the current set or disables NODES.
class NodeHealth {
public:
    static constexpr std::size_t capacity=32;   // As many as the handheld takes: lookout::mostNodes.
    static uint32_t identity(const uint8_t* id) {
        return uint32_t(id[0])<<16 | uint32_t(id[1])<<8 | id[2];
    }
    void reset(){count_=0;overflow_=false;}
    void accept(const uint32_t* live,std::size_t count) {
        reset();
        for(std::size_t i=0;i<count;++i)seen(live[i]);
    }
    void seen(uint32_t id) {
        for(std::size_t i=0;i<count_;++i)if(ids_[i]==id)return;
        if(count_==capacity){overflow_=true;return;}
        ids_[count_++]=id;
    }
    bool missing(const uint32_t* live,std::size_t count) const {
        if(overflow_)return true;
        for(std::size_t i=0;i<count_;++i) {
            bool found=false;
            for(std::size_t j=0;j<count;++j)if(ids_[i]==live[j])found=true;
            if(!found)return true;
        }
        return false;
    }
private:
    std::array<uint32_t,capacity> ids_{};
    std::size_t count_=0;bool overflow_=false;
};
}
