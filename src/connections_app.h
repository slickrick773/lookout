#pragma once
#include "handheld_sections.h"
#include "skateboard/core/chameleon.h"
#include "skateboard/catalog_views.h"
#include "node_health.h"
#include "skateboard/fleet.h"
#include "skateboard/scroll.h"
#include "node_channel_record.h"
#include "node_diagnostics.h"
#include "node_comings.h"
#include "skateboard/runtime.h"
#include "skateboard/slick.h"
#include "skateboard/views.h"
#include <cstdio>
namespace lookout {
class ConnectionsApp final : public skateboard::Application {
public:
    enum : skateboard::Action {ToggleNodes=0xFFFFF001u,BridgeOff,AcceptLoss,BridgeWarDriveGo,OpenUltra,ToggleUltra,BackToFleet,BridgeBiscuit,OpenBridgeSelector,PreviousPage,NextPage,PanRoster,EndRosterPan,ScrollDetail,EndScroll,
                                ToggleShare,TogglePassive,OpenUpdate,OpenBridges,NextPlan,ToggleTakeAll,      // The NODES page's own strip of switches.
                                LetNodesGo,KeepNodes};                         // The answers to NODES OFF?: YES, and NO or the back arrow.
    static_assert(NodeHealth::capacity>=mostNodes,"Home's node health must hold every node the handheld takes");
    static constexpr skateboard::Action NodeBase=0xD0000000u;
    ConnectionsApp(skateboard::Input& input,skateboard::Size size):input_(input),scrollInput_(input),size_(size),screen_(fleet_,model_),frame_(header_,screen_),ultraScreen_(ultraModel_),ultraFrame_(header_,ultraScreen_),
                                                                 askDialog_(ask_),askOver_(screen_,askDialog_),askFrame_(header_,askOver_) {
        fleet_.accessoryState="UNKNOWN";fleet_.nodes=rows_.data();fleet_.facts=facts_.data();fleet_.channels=channels_.data();fleet_.previous=PreviousPage;fleet_.next=NextPage;
        header_.title="NODES";header_.back=true;header_.navigate=skateboard::exitAction;
        // One row to a node or a handheld: what it is, its build, the signal and age of its last word, how warm its chip is, and how its work goes.
        // The columns after the sixth are the ones a narrow page leaves out: how warm is the last a handheld held upright has room for.
        static constexpr skateboard::FleetColumn columns[columnsMost]={{"ID",6,false},{"ROLE",4,false},{"BLD",4,true},{"dBm",3,true},{"AGE",3,true},{"DEG F",3,true},{"SWEEP",5,true},{"Q",3,true},{"RETRY",5,true}};
        std::copy_n(columns,columnsMost,columns_);fleet_.columns=columns_;fleet_.columnCount=columnsMost;fleet_.controls=controls_.data();fleet_.empty=nodesText_;
    }
    void state(bool nodes,bool bridge,unsigned reporting,bool missing,uint8_t phone,bool accept,NodeScanState scan=NodeScanState::Unknown,bool biscuit=false,bool share=false,bool passive=false,
               const char* plan="",bool takeAll=false) {      // `plan`: SCAN PLAN's word, a constant. `takeAll`: this board takes nodes from a board that is only on.
        const uint32_t signature=uint32_t(nodes)|(uint32_t(bridge)<<1)|(uint32_t(missing)<<2)|(uint32_t(accept)<<3)|(uint32_t(phone)<<4)|(uint32_t(reporting)<<8)|(uint32_t(scan)<<16)|(uint32_t(biscuit)<<24)|
                                 (uint32_t(share)<<25)|(uint32_t(passive)<<26)|(uint32_t(takeAll)<<27);
        dirty_=dirty_ || plan!=plan_;plan_=plan;
        // The strip: every switch that has to do with nodes, where the nodes are.
        // TAKE ALL has its place on a page with the room for it (the 4.3" board), and anywhere it is on, so that a
        // board taking every node says so where the nodes are; a small page reaches it in SETTINGS otherwise.
        std::size_t n=0;
        controls_[n++]={"NODES",nodes?"ON":"OFF",ToggleNodes,nodes};
        if(takeAll || skateboard::largePage(size_))controls_[n++]={"TAKE ALL",takeAll?"ON":"OFF",ToggleTakeAll,takeAll};
        controls_[n++]={"PASSIVE",passive?"ON":"OFF",TogglePassive,passive};
        controls_[n++]={"SHARE POS",share?"ON":"OFF",ToggleShare,share};
        // The order is for a tap that lands low. The strip is two rows wherever one will not hold it, and what is
        // under NODES and TAKE ALL takes that tap: so the two that only open a page, which the back arrow undoes,
        // go there, and SCAN PLAN, which changes at one tap, goes last, at the right end, away from both.
        controls_[n++]={"UPDATE","",OpenUpdate,false};
        controls_[n++]={"BRIDGES","",OpenBridges,false};
        if(accept)controls_[n++]={"LOSS","ACCEPT",AcceptLoss,false};
        controls_[n++]={"SCAN PLAN",plan,NextPlan,false};
        fleet_.controlCount=n;
        dirty_=dirty_ || signature!=signature_;signature_=signature;
        using R=skateboard::Role;
        const char* state=!nodes?"OFF":missing?"%u REPORTING / LOST":!reporting?"WAITING":
            scan==NodeScanState::Healthy?"%u SCANNING":scan==NodeScanState::Starting?"%u LIVE / STARTING":
            scan==NodeScanState::Stalled?"%u LIVE / STALLED":"%u LIVE / UNKNOWN";
        std::snprintf(nodesText_,sizeof nodesText_,state,reporting);
        model_.rows={{{"NODES",nodesText_,nodes,!nodes?R::Muted:missing || !reporting?R::Warning:scan==NodeScanState::Healthy?R::Success:scan==NodeScanState::Stalled?R::Warning:R::Muted,ToggleNodes,focusNodes_},
                      {"PHONE BRIDGE",!bridge?"DISABLED":phone>=3?"SENDING NETWORKS":phone>=2?"CONNECTED":"WAITING",bridge,!bridge?R::Muted:phone>=2?R::Success:R::Warning,0,!focusNodes_}}};
        auto& phoneRow=model_.rows[1];
        phoneRow.options={{{"OFF",BridgeOff},{"WARDRIVE GO",BridgeWarDriveGo},{"BISCUIT",BridgeBiscuit}}};
        phoneRow.selected=!bridge?0:biscuit?2:1;
        bridgeEnabled_=bridge;
        model_.accessoryLabel="CHAMELEON ULTRA";model_.accessory=OpenUltra;
        model_.accept=accept?AcceptLoss:0;
        const auto& h=handheld::headerSymbols();header_.indicators={{{},h[0],{},h[2],h[3],h[4]}};
        header_.indicators[1].action=BackToFleet;
        if(asking_ && !nodes)answered();                 // Off by another hand: nothing is left to ask.
    }
    // NODES off lets go of every node this board holds, and each is a while coming back: asked first, in the
    // settings' own way of asking. The host switches it off on YES; NO, the back arrow or leaving keeps it on.
    // How many are held is the roster's rows that are nodes: a handheld heard beside them is not let go.
    unsigned nodesHeld() const {unsigned n=0;for(size_t i=0;i<count_;++i)n+=!nodes_[i].handheld && nodes_[i].coming!=NodeDiagnostics::Coming::Gone;return n;}
    // A board that manages follows which nodes go and come (node_comings.h), in `room` of its own that outlives this page. Its table then has GONE, how often, in Q's place: the queue is on a node's own page.
    void follow(NodeComings* room){comings_=room;columns_[7]=room?skateboard::FleetColumn{"GONE",4,true}:skateboard::FleetColumn{"Q",3,true};dirty_=true;}
    void askNodesOff() {asking_=true;askWords();header_.navigate=KeepNodes;dirty_=true;input_.reset();}
    bool asking() const {return asking_;}
    void answered() {
        if(!asking_)return;
        asking_=false;header_.navigate=ultraOpen_ || fleet_.bridges || fleet_.detail?skateboard::Action(BackToFleet):skateboard::exitAction;
        dirty_=true;input_.reset();
    }
    // A row action carries the node identity so a refreshed roster cannot
    // redirect a tap to another board. Only the selected channel table is copied.
    const uint8_t* selectedNode() const {return fleet_.detail?selected_:nullptr;}
    NodeDiagnostics* rosterBuffer(){return nodes_.data();}
    NodeChannels& channelSnapshot(){return snapshot_;}
    void diagnostics(const NodeDiagnostics* list,size_t count,uint32_t now=0) {
        count_=std::min(count,rows_.size());
        if(count_ && list!=nodes_.data())std::copy_n(list,count_,nodes_.begin());
        if(comings_){count_=comings_->step(nodes_.data(),count_,rows_.size(),now);list=nodes_.data();}
        for(size_t i=0;i<count_;++i){
            const auto& d=list[i];auto& r=rows_[i];
            r.action=NodeBase|(uint32_t(d.id[0])<<16)|(uint32_t(d.id[1])<<8)|d.id[2];
            std::snprintf(r.name,sizeof r.name,"%02X%02X%02X",d.id[0],d.id[1],d.id[2]);
            // Short: three tiles share a row. A node asked to listen for Bluetooth says so here, not only on its own page.
            if(d.handheld)std::snprintf(r.state,sizeof r.state,"HAND%s  %lu S",d.handRecording?" REC":"",static_cast<unsigned long>(d.ageMs/1000));
            else if(d.pair==NodeDiagnostics::Pair::Open)std::snprintf(r.state,sizeof r.state,"OPEN  B%u  %lu S",unsigned(d.build),static_cast<unsigned long>(d.ageMs/1000));
            else if(d.askedBluetooth)std::snprintf(r.state,sizeof r.state,"BLE  B%u  %lu S",unsigned(d.build),static_cast<unsigned long>(d.ageMs/1000));
            else std::snprintf(r.state,sizeof r.state,"BUILD %u  %lu S",unsigned(d.build),static_cast<unsigned long>(d.ageMs/1000));
            using Coming=NodeDiagnostics::Coming;
            const char* mark=d.coming==Coming::Gone?"GONE":d.coming==Coming::Back?"BACK":d.coming==Coming::New?"NEW":nullptr;
            if(mark)std::snprintf(r.state,sizeof r.state,"%s  %lu S",mark,static_cast<unsigned long>(d.ageMs/1000));
            r.role=d.coming==Coming::Gone?skateboard::Role::Danger:mark?skateboard::Role::Warning:d.freshness()==NodeDiagnostics::Level::Good && d.pair!=NodeDiagnostics::Pair::Open?skateboard::Role::Success:skateboard::Role::Warning;
            std::snprintf(r.cells[0],sizeof r.cells[0],"%s",mark?mark:d.handheld?"HAND":d.pair==NodeDiagnostics::Pair::Open?"OPEN":d.askedClassic?"BT":d.askedBluetooth?"BLE":"WIFI");   // OPEN: it has not this board's key, and that is the first thing to know of it.
            if(d.handheld)std::snprintf(r.cells[1],sizeof r.cells[1],"-");else std::snprintf(r.cells[1],sizeof r.cells[1],"%u",unsigned(d.build));
            std::snprintf(r.cells[2],sizeof r.cells[2],"%d",int(d.signal));
            std::snprintf(r.cells[3],sizeof r.cells[3],"%lu",static_cast<unsigned long>(std::min<uint32_t>(d.ageMs/1000,comings_?999:99)));   // Seconds: an S here reads as a 5.
            d.chipCell(r.cells[4],sizeof r.cells[4]);                                    // A handheld says none, and has the dash too.
            if(d.handheld)std::snprintf(r.cells[5],sizeof r.cells[5],"-");
            else if(d.sweeps>99999)std::snprintf(r.cells[5],sizeof r.cells[5],"%luK",static_cast<unsigned long>(std::min<uint32_t>(d.sweeps/1000,9999)));
            else std::snprintf(r.cells[5],sizeof r.cells[5],"%lu",static_cast<unsigned long>(d.sweeps));
            if(d.detailed){std::snprintf(r.cells[6],sizeof r.cells[6],"%u",unsigned(std::min<uint16_t>(d.held,999)));std::snprintf(r.cells[7],sizeof r.cells[7],"%lu",static_cast<unsigned long>(std::min<uint32_t>(d.retries,99999)));}
            else {std::snprintf(r.cells[6],sizeof r.cells[6],"-");std::snprintf(r.cells[7],sizeof r.cells[7],"-");}
            if(comings_)std::snprintf(r.cells[6],sizeof r.cells[6],"%u",unsigned(std::min<uint16_t>(d.timesGone,9999)));
        }
        fleet_.count=count_;
        if(asking_)askWords();                           // The question names how many are held now, not when it was asked.
        if(fleet_.detail)refreshDetail();
        clampPage();dirty_=true;
    }
    using UltraStatus=skateboard::core::chameleon::Status;
    using UltraState=skateboard::core::chameleon::State;
    void ultraStatus(UltraStatus status) {
        const char* link="DISCONNECTED";
        switch(status.state){
        case UltraState::Ready:link="CONNECTED";break;
        case UltraState::Discovering:link="DISCOVERING";break;
        case UltraState::Connecting:case UltraState::Reading:link="CONNECTING";break;
        default:break;
        }
        if(std::strcmp(fleet_.accessoryState,link)){fleet_.accessoryState=link;dirty_=true;}

        const auto& a=ultraStatus_;
        if(a.state==status.state && a.info.firmware==status.info.firmware && a.info.battery==status.info.battery &&
           a.info.mode==status.info.mode && a.info.slot==status.info.slot)return;
        ultraStatus_=status;dirty_=true;
    }
    // The phone bridge and the accessory, on a page of their own behind the strip's BRIDGES.
    void showBridges(bool show) {
        asking_=false;ultraOpen_=false;fleet_.detail=false;fleet_.bridges=show;fleet_.offset=show?0:rosterOffset_;clampPage();
        header_.title=show?"BRIDGES":"NODES";header_.navigate=show?BackToFleet:skateboard::exitAction;
        dirty_=true;input_.reset();
    }
    void showUltra(bool show) {
        fleet_.bridges=false;asking_=false;
        ultraOpen_=show;fleet_.detail=false;fleet_.offset=rosterOffset_;clampPage();ultraWanted_=false;ultraStatus_={};
        header_.title=show?"ULTRA":"NODES";
        header_.navigate=show?BackToFleet:skateboard::exitAction;
        dirty_=true;
    }
    bool ultraWanted() const {return ultraOpen_ && ultraWanted_ && !bridgeEnabled_;}
    void toggleUltra(){if(!bridgeEnabled_){ultraWanted_=!ultraWanted_;ultraStatus_={};dirty_=true;}}
    bool ultraOpen() const {return ultraOpen_;}
    void focus(bool nodes){rosterOffset_=0;showUltra(false);if(!nodes)showBridges(true);dirty_=true;focusNodes_=nodes;model_.rows[0].focused=nodes;model_.rows[1].focused=!nodes;input_.reset();}
    const skateboard::ConnectionsModel& model() const{return model_;}
    const skateboard::FleetScreen& screen() const{return screen_;}
    skateboard::Rect contentArea(skateboard::Size s) const{return frame_.layout(s).content;}
    void paint(skateboard::Painter& p,skateboard::Size s,const skateboard::Theme& t) const override{if(ultraOpen_){buildUltra();ultraFrame_.paint(p,s,t);}else (asking_?askFrame_:frame_).paint(p,s,t);}
    skateboard::HitList hits(skateboard::Size s) const override{if(ultraOpen_){buildUltra();return ultraFrame_.hits(s);}return (asking_?askFrame_:frame_).hits(s);}
    const skateboard::Theme& theme() const override{return skateboard::slick;}
    skateboard::Action dispatch(skateboard::PointerEvent e,bool ready) override{
        if(asking_ && !ultraOpen_)return input_.dispatch(e,hits(size_),ready);   // Only the question's two answers and the back arrow: the roster under it does not drag.
        if(!fleet_.detail && !ultraOpen_) {
            // The roster drags sideways, under the finger; a tap still opens a node.
            // The screen lays itself out in the frame's content area: its viewport, moved to the screen.
            const auto content=frame_.layout(size_).content;const skateboard::Size inner{content.w,content.h};
            skateboard::Rect view=screen_.rosterViewport(inner);view.x+=content.x;view.y+=content.y;
            const int limit=screen_.rosterLimit(inner),offset=int(fleet_.offset);
            if(limit && screen_.table() && !fleet_.bridges) {       // The table goes up and down, as a node's page does.
                const auto result=scrollInput_.dispatch(e,hits(size_),view,offset,limit,ready);
                if(!result.scrolling)return result.action;
                pendingOffset_=result.offset;
                return result.finished?EndRosterPan:PanRoster;
            }
            if(limit && !fleet_.bridges) {
                if(e.phase==skateboard::PointerPhase::Down){panAnchor_=e.point.x+offset;panMoving_=false;}
                auto sideways=e;std::swap(sideways.point.x,sideways.point.y);
                const auto drag=rosterDrag_.dispatch(sideways,{view.y,view.x,view.h,view.w},offset,limit,input_.generation(),ready);
                if(drag.consumed) {
                    input_.dispatch({skateboard::PointerPhase::Cancel,e.point,e.generation},hits(size_),false);
                    if(drag.changed)panMoving_=true;
                    pendingOffset_=panMoving_ && e.phase!=skateboard::PointerPhase::Cancel?std::clamp(panAnchor_-e.point.x,0,limit):offset;
                    return drag.ended?EndRosterPan:pendingOffset_!=offset?PanRoster:0;
                }
            }
            return input_.dispatch(e,hits(size_),ready);
        }
        if(!fleet_.detail)return input_.dispatch(e,hits(size_),ready);
        const auto result=scrollInput_.dispatch(e,hits(size_),screen_.detailViewport(size_),fleet_.detailOffset,screen_.detailLimit(size_),ready);
        if(!result.scrolling)return result.action;
        pendingOffset_=result.offset;
        return result.finished?EndScroll:ScrollDetail;
    }
    bool liveScroll(skateboard::Action a) const override{return a==ScrollDetail || a==EndScroll || a==PanRoster || a==EndRosterPan;}
    skateboard::Repaint perform(skateboard::Action action) override{
        if(!fleet_.detail && (action==PanRoster || action==EndRosterPan)){
            fleet_.offset=size_t(std::clamp(pendingOffset_,0,screen_.rosterLimit(inner())));rosterOffset_=fleet_.offset;
            if(action==EndRosterPan){if(!screen_.table())snapRoster();input_.reset();}
            return {frame_.layout(size_).content,false,false};
        }
        if(fleet_.detail && liveScroll(action)){
            fleet_.detailOffset=std::clamp(pendingOffset_,0,screen_.detailLimit(size_));
            if(action==EndScroll)input_.reset();
            return {screen_.detailViewport(size_),false,false};
        }
        if(!ultraOpen_ && !fleet_.detail && (action&0xff000000u)==NodeBase){
            selected_[0]=uint8_t(action>>16);selected_[1]=uint8_t(action>>8);selected_[2]=uint8_t(action);
            rosterOffset_=fleet_.offset;fleet_.detailOffset=0;fleet_.detail=true;fleet_.offset=0;snapshot_.reset();
            std::snprintf(nodeTitle_,sizeof nodeTitle_,"%02X%02X%02X",selected_[0],selected_[1],selected_[2]);
            header_.title=nodeTitle_;header_.navigate=BackToFleet;refreshDetail();

        }
        dirty_=true;input_.reset();return {};
    }
    void resized(skateboard::Size s) override{size_=s;clampPage();input_.reset();}
    bool tick(uint32_t) override{const bool changed=dirty_;dirty_=false;return changed;}
    uint32_t generation() const override{return input_.generation();}
private:
    void clampPage(){
        if(fleet_.detail){fleet_.detailOffset=std::clamp(fleet_.detailOffset,0,screen_.detailLimit(size_));return;}
        fleet_.offset=fleet_.bridges?0:size_t(std::clamp(int(fleet_.offset),0,screen_.rosterLimit(inner())));
    }
    // A drag that ends between two grids settles on the nearer one, so a grid is never half seen.
    skateboard::Size inner() const {const auto c=frame_.layout(size_).content;return {c.w,c.h};}
    void snapRoster(){
        const int width=screen_.rosterViewport(inner()).w;
        if(width>0)fleet_.offset=size_t(std::clamp((int(fleet_.offset)+width/2)/width*width,0,screen_.rosterLimit(inner())));
        rosterOffset_=fleet_.offset;
    }
    void askWords() {
        const unsigned n=nodesHeld();
        if(n)std::snprintf(askText_,sizeof askText_,"LETS %u NODE%s GO",n,n==1?"":"S");else std::snprintf(askText_,sizeof askText_,"NO NODE HELD NOW");
    }
    void refreshDetail(){
        fleet_.live=false;fleet_.channelCount=0;
        for(size_t i=0;i<count_;++i){
            const auto& d=nodes_[i];
            if(std::memcmp(d.id,selected_,sizeof selected_))continue;
            fleet_.live=true;
            if(d.handheld) {                      // A handheld: what it says of itself with its place, and nothing a node says.
                std::snprintf(values_[0],24,"HANDHELD");
                std::snprintf(values_[1],24,"%lu s AGO",static_cast<unsigned long>(d.ageMs/1000));
                std::snprintf(values_[2],24,"%d dBm",int(d.signal));
                if(d.handFix)std::snprintf(values_[3],24,"YES, %u SATS",unsigned(d.handSatellites));else std::snprintf(values_[3],24,"NO");
                std::snprintf(values_[4],24,"%s",d.handRecording?"YES":"NO");
                std::snprintf(values_[5],24,"%lu",static_cast<unsigned long>(d.handNetworks));
                std::snprintf(values_[6],24,"%lu",static_cast<unsigned long>(d.handBluetooth));
                std::snprintf(values_[7],24,"%u",unsigned(d.handAlerts));
                std::snprintf(values_[8],24,"%u",unsigned(d.handNodes));
                static constexpr const char* said[]={"KIND","LAST HEARD","LINK RSSI","GPS FIX","RECORDING","NETWORKS","BLUETOOTH","ALERTS","ITS NODES"};
                for(size_t j=0;j<9;++j)facts_[j]={said[j],values_[j]};
                fleet_.factCount=9;fleet_.channelState="ON ITS OWN PLAN";
                break;
            }
            std::snprintf(values_[0],24,"%u",unsigned(d.build));
            std::snprintf(values_[1],24,"%lum %lus",static_cast<unsigned long>(d.uptimeSeconds/60),static_cast<unsigned long>(d.uptimeSeconds%60));
            std::snprintf(values_[2],24,"%lu s AGO",static_cast<unsigned long>(d.ageMs/1000));
            const auto plan=d.plan();
            std::snprintf(values_[3],24,"%s",plan==NodeDiagnostics::Plan::Applied?"MATCH":plan==NodeDiagnostics::Plan::Pending?"PENDING":"UNKNOWN");
            std::snprintf(values_[4],24,"%u ms",unsigned(d.appliedDwellMs));
            std::snprintf(values_[5],24,"%u / %u",unsigned(d.held),unsigned(d.heldMost));
            std::snprintf(values_[6],24,"%lu",static_cast<unsigned long>(d.dropped));
            std::snprintf(values_[7],24,"%lu",static_cast<unsigned long>(d.retries));
            static constexpr const char* labels[]={"BUILD","UPTIME","LAST HELLO","PLAN","DWELL","QUEUE","DROPS","RETRIES"};
            for(size_t j=0;j<8;++j)facts_[j]={labels[j],j>=4 && !d.detailed?"UNKNOWN":values_[j]};
            if(d.askedBluetooth)std::snprintf(values_[8],24,"%s",d.askedClassic?"BLE + CLASSIC":"BLUETOOTH");
            else std::snprintf(values_[8],24,"%u CH / %u ms",unsigned(d.askedChannels),unsigned(d.askedDwellMs));
            if(d.appliedBluetooth)std::snprintf(values_[9],24,"BLUETOOTH");
            else std::snprintf(values_[9],24,"%u CH / %u ms",unsigned(d.appliedChannels),unsigned(d.appliedDwellMs));
            std::snprintf(values_[10],24,"%lu",static_cast<unsigned long>(d.delivered));
            std::snprintf(values_[11],24,"%lu",static_cast<unsigned long>(d.notDelivered));
            std::snprintf(values_[12],24,"%u",unsigned(d.restarts));
            std::snprintf(values_[13],24,"%lu",static_cast<unsigned long>(d.sweeps));
            std::snprintf(values_[14],24,"%d dBm",int(d.signal));
            std::snprintf(values_[15],24,"%s",d.appliedActive?"ACTIVE":"PASSIVE");
            static constexpr const char* extra[]={"ASKED","APPLIED","DELIVERED","GAVE UP","RESTARTS","SWEEPS","LINK RSSI","SCAN MODE"};
            for(size_t j=0;j<8;++j)facts_[8+j]={extra[j],values_[8+j]};
            if(!d.askedChannels && !d.askedBluetooth)facts_[8].value="UNKNOWN";
            if(!d.detailed)facts_[9].value=facts_[10].value=facts_[15].value="UNKNOWN";
            d.chipFact(values_[16],24);facts_[16]={"CHIP TEMP",values_[16]};
            std::snprintf(values_[17],24,"%s",d.pair==NodeDiagnostics::Pair::Paired?"PAIRED":d.pair==NodeDiagnostics::Pair::Open?"OPEN, NO KEY":"UNLOCKED");facts_[17]={"RADIO LINK",values_[17]};
            fleet_.factCount=facts_.size()-1;
            if(comings_) {                                // How often it has gone quiet, and how long the last time was.
                if(d.timesGone && d.silentMs)std::snprintf(values_[18],24,"%u, LAST %lu S",unsigned(d.timesGone),static_cast<unsigned long>(std::min<uint32_t>(d.silentMs/1000,9999)));
                else std::snprintf(values_[18],24,"%u",unsigned(d.timesGone));
                facts_[18]={"TIMES GONE",values_[18]};fleet_.factCount=facts_.size();
            }fleet_.channelState=d.build<7?"REQUIRES NODE BUILD 7":"AWAITING REPORT";
            if(d.build>=7){
                fleet_.channelCount=snapshot_.count();
                for(size_t k=0;k<snapshot_.count();++k){
                    const auto& c=snapshot_.at(k);
                    channels_[k]={c.channel,c.seen,c.scans.attempts,c.scans.zeroApScans,c.scans.apsReturned};
                }
            }
            break;
        }
    }
    void buildUltra() const {
        using R=skateboard::Role;
        const auto info=ultraStatus_.info;
        const auto state=bridgeEnabled_?UltraState::TurnOffBridge:ultraStatus_.state;
        const char* label="DISCONNECTED";
        switch(state) {
        case UltraState::TurnOffBridge:label="BRIDGE ON";break;
        case UltraState::Discovering:label="DISCOVERING";break;
        case UltraState::Connecting:label="CONNECTING";break;
        case UltraState::Reading:label="READING STATUS";break;
        case UltraState::Ready:label="CONNECTED";break;
        case UltraState::NotFound:label="ULTRA NOT FOUND";break;
        case UltraState::Multiple:label="MULTIPLE DEVICES";break;
        case UltraState::ConnectFailed:label="CONNECT FAILED";break;
        case UltraState::Failed:label="READ FAILED";break;
        case UltraState::Idle:if(ultraWanted())label="DISCOVERING";break;
        }
        std::snprintf(ultraBattery_,sizeof ultraBattery_,"%d%%",int(info.battery));
        std::snprintf(ultraFirmware_,sizeof ultraFirmware_,"%u.%u",unsigned(info.firmware>>8),unsigned(info.firmware&255));
        std::snprintf(ultraSlot_,sizeof ultraSlot_,"%d",int(info.slot));
        ultraFacts_={{{"LINK",label,state==UltraState::Ready?R::Success:R::Text},
                      {"BATTERY",info.battery>=0?ultraBattery_:"UNKNOWN"},
                      {"FIRMWARE",info.firmware!=0xffff?ultraFirmware_:"UNKNOWN"},
                      {"MODE",info.mode<0?"UNKNOWN":info.mode?"READER":"EMULATOR"},
                      {"ACTIVE SLOT",info.slot>=0?ultraSlot_:"UNKNOWN"}}};
        const bool retry=state==UltraState::NotFound || state==UltraState::Multiple || state==UltraState::Failed || state==UltraState::ConnectFailed;
        const skateboard::ControlModel action=bridgeEnabled_
            ?skateboard::ControlModel{"BRIDGE",OpenBridgeSelector}
            :skateboard::ControlModel{retry?"CLEAR":ultraWanted_?"DISCONNECT":"CONNECT",ToggleUltra};
        ultraModel_={"",ultraFacts_.data(),ultraFacts_.size(),
            {{action,{"",0,skateboard::Availability::Hidden}}}};
    }
    skateboard::Input& input_;skateboard::ScrollInput scrollInput_;int pendingOffset_=0;skateboard::Size size_;bool focusNodes_=true,dirty_=true;uint32_t signature_=~0u;char nodesText_[32]{};
    skateboard::ConnectionsModel model_{};skateboard::FrameModel header_{};
    size_t count_=0,rosterOffset_=0;
    skateboard::DragScroll rosterDrag_;int panAnchor_=0;bool panMoving_=false;
    uint8_t selected_[3]{};char nodeTitle_[20]{},values_[19][24]{};static constexpr size_t columnsMost=9;skateboard::FleetColumn columns_[columnsMost]{};NodeComings* comings_=nullptr;
    NodeChannels snapshot_;
    std::array<NodeDiagnostics,mostNodes> nodes_{};
    std::array<skateboard::FleetRow,mostNodes> rows_{};
    std::array<skateboard::FleetControl,8> controls_{};
    const char* plan_="";
    std::array<skateboard::FleetChannel,NodeChannels::most> channels_{};
    std::array<skateboard::DiagnosticFact,19> facts_{};
    skateboard::FleetModel fleet_{};
public:
    const skateboard::FleetModel& fleet() const {return fleet_;}
private:
    skateboard::FleetScreen screen_;skateboard::FrameScreen frame_;
    bool ultraOpen_=false,ultraWanted_=false,bridgeEnabled_=false;
    UltraStatus ultraStatus_{};
    mutable std::array<skateboard::DiagnosticFact,5> ultraFacts_{};
    mutable char ultraBattery_[8]{},ultraFirmware_[12]{},ultraSlot_[8]{};
    mutable skateboard::DiagnosticsModel ultraModel_{};
    skateboard::DiagnosticsScreen ultraScreen_;
    skateboard::FrameScreen ultraFrame_;
    // NODES OFF?, over the roster. The words are short enough for the question's box on a handheld held upright.
    bool asking_=false;char askText_[24]{};
    skateboard::DialogModel ask_{"NODES OFF?",askText_,{{{"YES",LetNodesGo},{"NO",KeepNodes}}}};
    skateboard::DialogScreen askDialog_;skateboard::ModalScreen askOver_;skateboard::FrameScreen askFrame_;
};
}
