#pragma once
#include "active_data.h"
#include "active_ops.h"
#include "hal_wifi.h"
#include "skateboard/jobs.h"
#include "skateboard/live_data.h"
#include <algorithm>
#include <cstdio>
// Mock background jobs for the handheld: work that keeps going while its page
// is closed. Each owns its state, publishes what a page shows as a snapshot,
// and does nothing real: the numbers come from the clock, and whatever would
// do the work is an empty stub. A product replaces these with its own.
namespace lookout {
using Notices=skateboard::NoticeQueue<8>;

// A job driven by the mock clock: one beat every two seconds while it runs.
class ClockJob : public skateboard::Job {
public:
    skateboard::JobState state() const override {return running_?skateboard::JobState::Running:skateboard::JobState::Idle;}
    void start() override {if(running_)return;running_=true;startedAt_=now_;beats_=0;++revision_;began();publish();}
    void stop() override {if(!running_)return;running_=false;lastSeconds_=beats_*2;++revision_;ended(false);publish();}
    void service(uint32_t nowMs) override {
        now_=nowMs;
        if(!running_)return;
        const uint32_t beats=(now_-startedAt_)/2000;
        if(beats==beats_)return;
        beats_=beats;++revision_;
        if(finishedAt() && beats_>=finishedAt()){beats_=finishedAt();running_=false;lastSeconds_=beats_*2;ended(true);}
        publish();
    }
    uint32_t elapsedSeconds() const override {return running_?beats_*2:lastSeconds_;}
    uint32_t revision() const override {return revision_;}
    uint32_t beats() const {return beats_;}
protected:
    virtual void began() {}
    virtual void ended(bool /*byItself*/) {}
    virtual void publish() {}
    virtual uint32_t finishedAt() const {return 0;}   // Beats after which the job ends by itself; 0 for never.
    void changed() {++revision_;publish();}
private:
    bool running_=false;uint32_t now_=0,startedAt_=0,beats_=0,lastSeconds_=0,revision_=1;
};

// The wardrive logger: counts climb while it runs and carry over between runs.
class LoggerJob final : public ClockJob {
public:
    struct Snapshot {bool running;uint32_t networks,ble,seconds;};
    LoggerJob() {publish();}
    const char* name() const override {return "WARDRIVE";}
    const char* status() const override {return status_;}
    const skateboard::SnapshotStore<Snapshot>& snapshots() const {return store_;}
    uint32_t networks() const {return networks_+beats()*3*active();}
    uint32_t ble() const {return ble_+beats()*active();}
protected:
    void ended(bool) override {networks_+=beats()*3;ble_+=beats();}
    void publish() override {
        std::snprintf(status_,sizeof status_,"%lu NETWORKS",static_cast<unsigned long>(networks()));
        store_.publish({active(),networks(),ble(),elapsedSeconds()});
    }
private:
    uint32_t networks_=142,ble_=58;char status_[20]={};
    skateboard::SnapshotStore<Snapshot> store_;
};

// The packet recorder behind the CAPTURE page. Each run is a new numbered file.
class RecorderJob final : public ClockJob {
public:
    struct Snapshot {bool running;uint32_t packets,seconds;unsigned file;};
    explicit RecorderJob(hal_wifi::Radio& radio):radio_(radio) {publish();}
    const char* name() const override {return "CAPTURE";}
    const char* status() const override {return status_;}
    const skateboard::SnapshotStore<Snapshot>& snapshots() const {return store_;}
    uint32_t packets() const {return packets_;}
protected:
    void began() override {++file_;packets_=0;radio_.capture(true,0);}
    void ended(bool) override {radio_.capture(false,0);}
    void publish() override {
        if(active())packets_=beats()*37;
        std::snprintf(status_,sizeof status_,"%lu PACKETS",static_cast<unsigned long>(packets_));
        store_.publish({active(),packets_,elapsedSeconds(),file_});
    }
private:
    hal_wifi::Radio& radio_;uint32_t packets_=0;unsigned file_=0;char status_[20]={};
    skateboard::SnapshotStore<Snapshot> store_;
};

// One run of a tool from the ACTIVE tab. It ends by itself after runBeats, or
// when stopped, and keeps its result until someone has looked at it.
class TaskJob final : public ClockJob {
public:
    enum class Result : uint8_t {None,Stopped,Complete};
    enum : uint32_t {NoticeTag=1};
    struct Snapshot {bool running;uint8_t result;uint32_t steps,frames;unsigned file;std::size_t tool,targets;};
    static constexpr uint32_t runBeats=10;
    // `finished` is the action a notice carries when a run ends by itself.
    TaskJob(active_task_ops_t& ops,Notices* notices=nullptr,skateboard::Action finished=0):ops_(ops),notices_(notices),finished_(finished) {publish();}
    // Say what to run. Ignored while a run is going.
    void configure(std::size_t tool,const std::size_t* targets,std::size_t count,active_task_ops_t::Parameters params) {
        if(active())return;
        tool_=std::min(tool,active::tools.size()-1);count_=std::min<std::size_t>(count,active::nodes.size());params_=params;
        for(std::size_t i=0;i<count_;++i)targets_[i]=targets[i];
    }
    const char* name() const override {return active::tools[tool_];}
    const char* status() const override {return status_;}
    const skateboard::SnapshotStore<Snapshot>& snapshots() const {return store_;}
    Result result() const {return result_;}
    std::size_t tool() const {return tool_;}
    std::size_t targetCount() const {return count_;}
    active_task_ops_t::Parameters parameters() const {return params_;}
    uint32_t steps() const {return steps_;}
    uint32_t frames() const {return active::frames(steps_,params_.intervalMs);}
    unsigned file() const {return file_;}
    // The person has seen the result.
    void clearResult() {if(result_==Result::None)return;result_=Result::None;steps_=0;ops_.acknowledge();changed();}
protected:
    uint32_t finishedAt() const override {return runBeats;}
    void began() override {result_=Result::None;steps_=0;++file_;ops_.begin(tool_,targets_,count_,params_);}
    void ended(bool byItself) override {
        steps_=beats();result_=byItself?Result::Complete:Result::Stopped;
        if(!byItself)ops_.stop();
        else if(notices_) {
            char title[16];std::snprintf(title,sizeof title,"%s DONE",active::tools[tool_]);
            notices_->post(title,"HOLD TO VIEW",skateboard::Role::Success,finished_,NoticeTag);
        }
    }
    void publish() override {
        if(active())steps_=beats();
        std::snprintf(status_,sizeof status_,"%lu FRAMES",static_cast<unsigned long>(frames()));
        store_.publish({active(),static_cast<uint8_t>(result_),steps_,frames(),file_,tool_,count_});
    }
private:
    active_task_ops_t& ops_;Notices* notices_;skateboard::Action finished_;
    std::size_t tool_=0,count_=0;std::size_t targets_[8]={};active_task_ops_t::Parameters params_{10,-1,200};
    Result result_=Result::None;uint32_t steps_=0;unsigned file_=0;char status_[20]={};
    skateboard::SnapshotStore<Snapshot> store_;
};
}
