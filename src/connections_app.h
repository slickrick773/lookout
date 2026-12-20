#pragma once
#include "handheld_sections.h"
#include "skateboard/core/chameleon.h"
#include "skateboard/catalog_views.h"
#include "node_health.h"
#include "skateboard/fleet.h"
#include "skateboard/scroll.h"
#include "node_channel_record.h"
#include "node_diagnostics.h"
#include "skateboard/runtime.h"
#include "skateboard/slick.h"
#include <cstdio>
namespace lookout {
class ConnectionsApp final : public skateboard::Application {
public:
    enum : skateboard::Action {ToggleNodes=0xFFFFF001u,BridgeOff,AcceptLoss,BridgeWarDriveGo,OpenUltra,ToggleUltra,BackToFleet,BridgeBiscuit,OpenBridgeSelector,PreviousPage,NextPage,PanRoster,EndRosterPan,ScrollDetail,EndScroll};
    static_assert(NodeHealth::capacity>=mostNodes,"Home's node health must hold every node the handheld takes");
    static constexpr skateboard::Action NodeBase=0xD0000000u;
    ConnectionsApp(skateboard::Input& input,skateboard::Size size):input_(input),scrollInput_(input),size_(size),screen_(fleet_,model_),frame_(header_,screen_),ultraScreen_(ultraModel_),ultraFrame_(header_,ultraScreen_) {
        fleet_.accessoryState="UNKNOWN";fleet_.nodes=rows_.data();fleet_.facts=facts_.data();fleet_.channels=channels_.data();fleet_.previous=PreviousPage;fleet_.next=NextPage;
        header_.title="FLEET";header_.back=true;header_.navigate=skateboard::exitAction;
    }
    void state(bool nodes,bool bridge,unsigned reporting,bool missing,uint8_t phone,bool accept,NodeScanState scan=NodeScanState::Unknown,bool biscuit=false) {
        const uint32_t signature=uint32_t(nodes)|(uint32_t(bridge)<<1)|(uint32_t(missing)<<2)|(uint32_t(accept)<<3)|(uint32_t(phone)<<4)|(uint32_t(reporting)<<8)|(uint32_t(scan)<<16)|(uint32_t(biscuit)<<24);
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
    }
    // A row action carries the node identity so a refreshed roster cannot
    // redirect a tap to another board. Only the selected channel table is copied.
    const uint8_t* selectedNode() const {return fleet_.detail?selected_:nullptr;}
    NodeDiagnostics* rosterBuffer(){return nodes_.data();}
    NodeChannels& channelSnapshot(){return snapshot_;}
    void diagnostics(const NodeDiagnostics* list,size_t count) {
        count_=std::min(count,rows_.size());
        if(count_ && list!=nodes_.data())std::copy_n(list,count_,nodes_.begin());
        for(size_t i=0;i<count_;++i){
            const auto& d=list[i];auto& r=rows_[i];
            r.action=NodeBase|(uint32_t(d.id[0])<<16)|(uint32_t(d.id[1])<<8)|d.id[2];
            std::snprintf(r.name,sizeof r.name,"%02X%02X%02X",d.id[0],d.id[1],d.id[2]);
            // Short: three tiles share a row. A node asked to listen for Bluetooth says so here, not only on its own page.
            if(d.askedBluetooth)std::snprintf(r.state,sizeof r.state,"BLE  B%u  %lu S",unsigned(d.build),static_cast<unsigned long>(d.ageMs/1000));
            else std::snprintf(r.state,sizeof r.state,"BUILD %u  %lu S",unsigned(d.build),static_cast<unsigned long>(d.ageMs/1000));
            r.role=d.freshness()==NodeDiagnostics::Level::Good?skateboard::Role::Success:skateboard::Role::Warning;
        }
        fleet_.count=count_;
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
    void showUltra(bool show) {
        ultraOpen_=show;fleet_.detail=false;fleet_.offset=rosterOffset_;clampPage();ultraWanted_=false;ultraStatus_={};
        header_.title=show?"ULTRA":"FLEET";
        header_.navigate=show?BackToFleet:skateboard::exitAction;
        dirty_=true;
    }
    bool ultraWanted() const {return ultraOpen_ && ultraWanted_ && !bridgeEnabled_;}
    void toggleUltra(){if(!bridgeEnabled_){ultraWanted_=!ultraWanted_;ultraStatus_={};dirty_=true;}}
    bool ultraOpen() const {return ultraOpen_;}
    void focus(bool nodes){rosterOffset_=0;showUltra(false);dirty_=true;focusNodes_=nodes;model_.rows[0].focused=nodes;model_.rows[1].focused=!nodes;input_.reset();}
    const skateboard::ConnectionsModel& model() const{return model_;}
    const skateboard::FleetScreen& screen() const{return screen_;}
    skateboard::Rect contentArea(skateboard::Size s) const{return frame_.layout(s).content;}
    void paint(skateboard::Painter& p,skateboard::Size s,const skateboard::Theme& t) const override{if(ultraOpen_){buildUltra();ultraFrame_.paint(p,s,t);}else frame_.paint(p,s,t);}
    skateboard::HitList hits(skateboard::Size s) const override{if(ultraOpen_){buildUltra();return ultraFrame_.hits(s);}return frame_.hits(s);}
    const skateboard::Theme& theme() const override{return skateboard::slick;}
    skateboard::Action dispatch(skateboard::PointerEvent e,bool ready) override{
        if(!fleet_.detail && !ultraOpen_) {
            // The roster drags sideways, under the finger; a tap still opens a node.
            // The screen lays itself out in the frame's content area: its viewport, moved to the screen.
            const auto content=frame_.layout(size_).content;const skateboard::Size inner{content.w,content.h};
            skateboard::Rect view=screen_.rosterViewport(inner);view.x+=content.x;view.y+=content.y;
            const int limit=screen_.rosterLimit(inner),offset=int(fleet_.offset);
            if(limit) {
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
            if(action==EndRosterPan){snapRoster();input_.reset();}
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
        fleet_.offset=size_t(std::clamp(int(fleet_.offset),0,screen_.rosterLimit(inner())));
    }
    // A drag that ends between two grids settles on the nearer one, so a grid is never half seen.
    skateboard::Size inner() const {const auto c=frame_.layout(size_).content;return {c.w,c.h};}
    void snapRoster(){
        const int width=screen_.rosterViewport(inner()).w;
        if(width>0)fleet_.offset=size_t(std::clamp((int(fleet_.offset)+width/2)/width*width,0,screen_.rosterLimit(inner())));
        rosterOffset_=fleet_.offset;
    }
    void refreshDetail(){
        fleet_.live=false;fleet_.channelCount=0;
        for(size_t i=0;i<count_;++i){
            const auto& d=nodes_[i];
            if(std::memcmp(d.id,selected_,sizeof selected_))continue;
            fleet_.live=true;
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
            if(d.askedBluetooth)std::snprintf(values_[8],24,"BLUETOOTH");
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
            fleet_.factCount=facts_.size();fleet_.channelState=d.build<7?"REQUIRES NODE BUILD 7":"AWAITING REPORT";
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
    uint8_t selected_[3]{};char nodeTitle_[20]{},values_[16][24]{};
    NodeChannels snapshot_;
    std::array<NodeDiagnostics,mostNodes> nodes_{};
    std::array<skateboard::FleetRow,mostNodes> rows_{};
    std::array<skateboard::FleetChannel,NodeChannels::most> channels_{};
    std::array<skateboard::DiagnosticFact,16> facts_{};
    skateboard::FleetModel fleet_{};
    skateboard::FleetScreen screen_;skateboard::FrameScreen frame_;
    bool ultraOpen_=false,ultraWanted_=false,bridgeEnabled_=false;
    UltraStatus ultraStatus_{};
    mutable std::array<skateboard::DiagnosticFact,5> ultraFacts_{};
    mutable char ultraBattery_[8]{},ultraFirmware_[12]{},ultraSlot_[8]{};
    mutable skateboard::DiagnosticsModel ultraModel_{};
    skateboard::DiagnosticsScreen ultraScreen_;
    skateboard::FrameScreen ultraFrame_;
};
}
