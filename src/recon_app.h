#pragma once
#include "vendor_index.h"
#include "channel_waterfall.h"
#include "skateboard/last_observation.h"
#include "handheld_sections.h"
#include "hal_ble.h"
#include "hal_wifi.h"
#include "mock_jobs.h"
#include "recon_data.h"
#include "skateboard/frame.h"
#include "skateboard/ble_identity.h"
#include "skateboard/core/ble_signal.h"
#include "skateboard/core/client_link.h"
#include "skateboard/keyboard.h"
#include "skateboard/instruments.h"
#include "skateboard/runtime.h"
#include "skateboard/scroll.h"
#include "list_rest.h"
#include "skateboard/settings.h"
#include "skateboard/slick.h"
#include "skateboard/views.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
namespace lookout {
// The Wi-Fi and BLE recon pages of a handheld, laid out with Skateboard
// screens and bound to the mock tables in recon_data.h.
//
//   NETWORKS   scrolling list under two buttons: SORT steps through SIGNAL,
//              NAME and CH (channel); FIND opens the keyboard and filters by
//              name. A row opens that network: INFO, its CLIENTS, and a
//              SIGNAL history graph.
//   CLIENTS    scrolling list sorted by SIGNAL or RECENT; a row opens detail.
//   PROBES     scrolling list sorted by SIGNAL, RECENT or NAME; a row opens detail.
//   CHANNELS   percent busy per channel, 2.4 GHz and 5 GHz.
//   WATERFALL  2.4 GHz channel activity over time, newest at the top.
//   CAPTURE    state, packets, size, time, channel and file, with START / STOP.
//   WIFI FILTER  band, security, hidden networks; applied to NETWORKS.
//   DEVICES    scrolling list sorted by SIGNAL, NAME or RECENT. A row opens
//              that device: INFO and a SIGNAL history graph.
//   BLE FILTER  named only, minimum signal; applied to DEVICES.
//   HISTORY    the signal history of the last device opened.
//
// open() shows one of these as the first page; its back arrow then asks the
// host to close this application. The radio is reached only through the
// hal_wifi and hal_ble stubs, which do nothing: every reading comes from the
// mock tables, or for NETWORKS from the table a mock scanner publishes
// (mock_feed.h), which the pages read through a lease.
class ReconApp final : public skateboard::Application {
public:
    enum Page : uint32_t {Networks=1,Network,Clients,Client,Probes,Probe,Channels,Waterfall,Capture,WifiFilter,
                          Devices,Device,BleFilter,History,Search,PageCount};
    enum : skateboard::Action {Navigate=1,TabBase=ChannelPage::LowBand,Record=6,DragTo=7,DragEnd=8,SortNext=9,Find=10,ChooseList=11,Filter=12,ItemBase=20,OpenBase=100,KeyBase=200,ChannelBase=400,PanChannels=500,EndChannelPan=501,ViewNetworks=505,ViewFrames=506,ViewWaterfall=507,FindClient=508};
    inline static constexpr std::array<uint8_t,25> surveyHighChannels{{36,40,44,48,52,56,60,64,
        100,104,108,112,116,120,124,128,132,136,140,144,149,153,157,161,165}};
    static constexpr std::size_t searchCap=20;   // The find box holds this many characters.
    enum Sort : uint8_t {BySignal,ByName,ByChannel,ByRecent};
    struct WifiFilterValues {uint8_t band=0,security=0;bool hidden=true;};   // band: both, 2.4, 5. security: all, open, secured.
    struct BleFilterValues {bool namedOnly=false;int8_t minimum=-90;};
    static constexpr std::size_t maxRows=12,historyLength=32,waterfallRows=16;

    // `recorder` is the job behind CAPTURE: it keeps recording when these pages close.
    // `networks` is the scanner's table: NETWORKS, its detail and the filter count read it.
    // `pins`, if given, is how the pages ask the scanner to keep the network whose detail is open.
    // `devices`, if given, is a BLE scanner's table: DEVICES, its detail and the filter count read
    // it in place of the mock devices, and `devicePins` does for it what `pins` does for networks.
    // `probes`, if given, is a table of Wi-Fi devices heard asking for networks, each row's name
    // the network it asked for: PROBES and its detail read it in place of the mock probes.
    ReconApp(skateboard::Input& input,skateboard::Size size,hal_wifi::Radio& wifi,hal_ble::Radio& ble,RecorderJob& recorder,
             const recon::NetworkStore& networks,recon::NetworkPins* pins=nullptr,
             const recon::DeviceStore* devices=nullptr,recon::DevicePins* devicePins=nullptr,const recon::DeviceStore* probes=nullptr)
        : size_(size),input_(input),wifi_(wifi),ble_(ble),recorder_(recorder),networks_(networks),pins_(pins),devices_(devices),devicePins_(devicePins),probes_(probes),scrollInput_(input),list_(listModel_),detail_(detailModel_),
          settings_(settingsModel_),chart_(chartModel_),waterfall_(waterfallModel_),
          history_(historyModel_),capture_(captureModel_),keyboard_(keyboardModel_),page_(*this),frame_(frameModel_,page_) {
        keyboardModel_.base=KeyBase;keyboardModel_.hint="FIND BY NAME";
        for(std::size_t row=0;row<waterfallRows;++row)fillWaterfallRow(row,static_cast<uint32_t>(waterfallRows-row));
        refreshNetworks();refreshDevices();refreshProbes();refreshClients();
        valid_=true;
        for(uint32_t page=Networks;page<PageCount;++page) for(uint8_t tab=0;tab<3;++tab) {
            current_=top_=static_cast<Page>(page);tabs_[page]=tab;rebuild();
            valid_=valid_ && skateboard::validateList(listModel_) && skateboard::validateDetail(detailModel_) &&
                   skateboard::validateSettingsList(settingsModel_) && skateboard::validateChart(chartModel_) &&
                   skateboard::validateWaterfall(waterfallModel_) &&
                   skateboard::validateLineHistory(historyModel_) && skateboard::validateDashboard(captureModel_);
        }
        tabs_={};current_=top_=Networks;rebuild();
        valid_=valid_ && skateboard::supported(frame_.contentSize(size_));
    }
    ReconApp(const ReconApp&)=delete;
    ReconApp& operator=(const ReconApp&)=delete;

    bool valid() const {return valid_;}
    // Running as a section of a larger application: the first page's chip
    // becomes a back arrow that asks the host to close this one.
    void hosted(bool on) {hosted_=on;rebuild();}
    // A third tab, HUNT, on a device's page, for a host that can hunt one: the host takes the tap
    // (TabBase+2 while huntable() is not null) and opens its own hunt for that device.
    void huntTab(bool on) {huntTab_=on;rebuild();}
    // In the product, LISTS opens the host's four-way Nearby picker.
    void nearbyLists(bool on) {nearbyLists_=on;rebuild();}
    // The maker lookup wanted now: the open page's, or the next CLIENTS or PROBES row without a name.
    uint64_t vendorKey() const {return vendor_.wanted?vendor_.wanted:names_.wanted();}
    void vendorResult(const vendor::Result& result) {
        if(vendor_.wanted){vendor_.cached=result;rebuild();}
        else if(result.key==names_.wanted() && names_.result(result,beat_))rebuild();
    }
    // One known only by Bluetooth Classic too: its readings come from the node that heard it (AlertsApp::huntDevice).
    const recon::DeviceRow* huntable() const {
        return huntTab_ && devices_ && current_==Device?openDevice():nullptr;
    }
    // Which Bluetooth a row was heard by.
    static const char* bluetoothWord(const recon::DeviceRow& d) {return !d.classic?"BLE":d.lowEnergy?"BLE+BT":"BT";}
    // The same for a network's page: its third tab, FIND, is the host's.
    const recon::NetworkRow* findableNetwork() const {return huntTab_ && measuredHistory_ && current_==Network?openNetwork():nullptr;}
    uint32_t networkHeardAtMs() const {const auto* n=openNetwork();return nowMs_-uint32_t(n?n->lastSeconds:0)*1000;}
    // And a client's page: a FIND button (FindClient), the host's to act on. Its channel is in `service`.
    const recon::DeviceRow* findableClient() const {return huntTab_ && clients_ && current_==Client?openClient():nullptr;}
    uint32_t clientHeardAtMs() const {const auto* c=openClient();return nowMs_-uint32_t(c?c->lastSeconds:0)*1000;}
    uint32_t huntHeardAtMs() const {
        const auto* d=openDevice();
        return deviceObservedAt_-uint32_t(d?d->lastSeconds:0)*1000;
    }
    // The product's watchlist, or null: a network on it is marked in the list and named on its page.
    void watchlist(const recon::Watchlist* list) {watchlist_=list;rebuild();}
    // With tables from a real scanner: the SIGNAL chart of an open network or device is the
    // levels the scanner reported while its page has been open, one for each new table, with a
    // gap where a table came without it. Otherwise the chart is the mock line.
    // The same switch makes the rest of these pages show only what was measured: CHANNELS and
    // WATERFALL count the networks heard on each channel, and a network's page has no CLIENTS tab, since nothing hears which device is on which
    // network.
    void measuredHistory(bool on) {
        measuredHistory_=on;
        if(on){waterfallCount_=0;waterfallGeneration_=0;}
        rebuild();
    }
    bool measured() const {return measuredHistory_;}
    // A table of Wi-Fi devices heard exchanging data with a network, each row's name the
    // network's address: CLIENTS and its detail read it in place of the mock clients.
    void clients(const recon::DeviceStore* store) {clients_=store;refreshClients();rebuild();}
    std::size_t clientTotal() const {const auto* t=clientTable();return t?t->count:clients_?0:recon::clients.size();}
    std::size_t probeTotal() const {const auto* t=probeTable();return t?t->count:recon::probes.size();}
    std::size_t historySamples() const {return traceCount_;}
    // The open detail page's value for a label, or null: for tests, which cannot see below the fold.
    const char* fieldValue(const char* label) const {
        for(std::size_t i=0;i<fieldCount_;++i)if(!std::strcmp(fields_[i].label,label))return fields_[i].value;
        return nullptr;
    }
    const skateboard::LineHistoryModel& historyModel() const {return historyModel_;}
    // Show `top` as the first page and start whatever listening it needs.
    enum class ChannelView {Networks,Frames,Waterfall};
    void openDriveChannels(bool high) {
        instrumentBand_=high?1:0;
        open(Channels,busy_?ChannelView::Frames:ChannelView::Networks);
    }
    void open(Page top,ChannelView view=ChannelView::Networks) {
        close();
        historyPicker_=measuredHistory_ && top==History;
        if(historyPicker_)top=Devices;
        if(measuredHistory_ && top==Waterfall){top=Channels;view=ChannelView::Waterfall;}
        if(top==Channels)channelView_=view;
        opened_=true;
        top_=current_=top;topOffset_=subOffset_=0;tabs_[top]=(top==Channels || top==Waterfall)?instrumentBand_:0;searchBuf_[0]=0;searchShift_=false;++searchRevision_;
        const bool bleSide=top>=Devices;
        if(bleSide){ble_.scan(true);bleScanning_=true;}
        else if(top==Channels || top==Waterfall){wifi_.survey(true);surveying_=true;}
        else if(top!=Capture){wifi_.scan(true);scanning_=true;}
        refreshNetworks();refreshDevices();refreshProbes();refreshClients();
        rebuild();input_.reset();
    }
    // Stop the listening open() started. A capture in progress carries on.
    void close() {
        if(scanning_)wifi_.scan(false);
        if(surveying_)wifi_.survey(false);
        if(bleScanning_)ble_.scan(false);
        scanning_=surveying_=bleScanning_=false;
        opened_=false;keepOpenNetwork();keepOpenDevice();
    }
    // Where CHANNELS gets how busy a channel is: frames a second and the strongest frame lately,
    // or false when nothing has been counted there. Frames/s requires a live source.
    // A capture file of raw frames (pcap), where the product makes one: what it is doing now, and
    // the call that starts or stops it. Without one the CAPTURE page shows the desk's mock job.
    struct CaptureStatus {bool running=false;uint32_t frames=0,lost=0,bytes=0,seconds=0;uint8_t channel=0;int file=-1;bool card=false;};
    using CaptureRead=CaptureStatus(*)(void* context);
    using CaptureSwitch=void(*)(void* context,bool on);
    void captureSource(CaptureRead read,CaptureSwitch turn,void* context) {captureRead_=read;captureSwitch_=turn;captureContext_=context;rebuild();}
    bool capturesForReal() const {return captureRead_!=nullptr;}
    using Busy=bool(*)(void* context,uint8_t channel,uint16_t& framesPerSecond,int8_t& strongest);
    void channelSource(Busy source,void* context) {
        busy_=source;busyContext_=context;
        if(!source && channelView_==ChannelView::Frames)channelView_=ChannelView::Networks;
        rebuild();
    }
    bool showingFrames() const {return busy_ && channelView_==ChannelView::Frames;}
    Page page() const {return current_;}
    Page top() const {return top_;}
    uint8_t tab() const {return tabs_[current_];}
    bool capturing() const {return recorder_.active();}
    uint32_t packets() const {return recorder_.packets();}
    const WifiFilterValues& wifiFilter() const {return wifiFilter_;}
    const BleFilterValues& bleFilter() const {return bleFilter_;}
    // What the list is showing: how many, and which table entry each one is.
    std::size_t shown() const {return onNetworks()?netCount_:onLiveDevices()?devCount_:onLiveProbes()?probeCount_:onLiveClients()?clientCount_:orderCount_;}
    std::size_t item(std::size_t position) const {
        if(onNetworks())return position<netCount_?netOrder_[position]:0;
        if(onLiveDevices())return position<devCount_?devOrder_[position]:0;
        if(onLiveProbes())return position<probeCount_?probeOrder_[position]:0;
        if(onLiveClients())return position<clientCount_?clientOrder_[position]:0;
        return position<orderCount_?order_[position]:0;
    }
    // How many networks the scanner's table holds, and how often the list has been put in order.
    // Networks heard on a channel in the last thirty seconds (DRIVE's chart), or -1 with no table yet.
    int networksOn(uint8_t channel) const {return table()?static_cast<int>(heardOn(channel)):-1;}
    std::size_t networkTotal() const {const auto* t=table();return t?t->count:0;}
    uint32_t networkOrders() const {return netOrders_;}
    std::size_t deviceTotal() const {const auto* t=deviceTable();return t?t->count:recon::devices.size();}
    // The first row the list model holds, and how many: the window, not the whole list.
    skateboard::ListWindow window() const {return {listModel_.windowFirst,listModel_.windowCount};}
    const skateboard::ListModel& listModel() const {return listModel_;}
    const skateboard::DetailModel& detailModel() const {return detailModel_;}   // The rows in view, for a test to read.
    std::size_t network() const {return net_;}
    std::size_t device() const {return device_;}
    skateboard::Size size() const {return size_;}
    int scrollOffset() const {return current_==top_?topOffset_:subOffset_;}
    const skateboard::FrameScreen& frame() const {return frame_;}
    const skateboard::FrameModel& frameModel() const {return frameModel_;}
    const skateboard::ListScreen& list() const {return list_;}
    const skateboard::DetailScreen& detail() const {return detail_;}
    const skateboard::SettingsListScreen& settings() const {return settings_;}
    // For tests: the keyboard key control at `i` (empty action past the end).
    skateboard::Control reconKeyControl(std::size_t i) const {return keyboard_.keyControl(contentSize(),i);}
    skateboard::KeyboardLayout keyboardLayout() const {return keyboard_.layout(contentSize());}
    skateboard::Size contentSize() const {return frame_.contentSize(size_);}
    // Where the page inside the frame is drawn, for turning its rectangles into screen ones.
    skateboard::Point origin() const {const auto c=frame_.layout(size_).content;return {c.x,c.y};}
    skateboard::Rect scrollViewport() const {
        const Kind k=kind();
        skateboard::Rect r=k==Kind::List?list_.layout(contentSize()).viewport:k==Kind::Detail?detail_.layout(contentSize()).body:
                           k==Kind::Settings?settings_.layout(contentSize()).viewport:skateboard::Rect{};
        if(r.w){r.x+=origin().x;r.y+=origin().y;}
        return r;
    }
    int scrollLimit() const {
        const Kind k=kind();
        return k==Kind::List?skateboard::listScrollLimit(contentSize(),rowCount_,false,listModel_.rowLines):
               k==Kind::Detail?skateboard::detailScrollLimit(contentSize(),fieldCount_,false,clientFooter_):
               k==Kind::Settings?settings_.scrollLimit(contentSize()):0;
    }
    // The action a filter row sends, by position. A Step row sends this for minus and this plus one for plus.
    static skateboard::Action actionFor(std::size_t index) {return static_cast<skateboard::Action>(ItemBase+2*index);}

    // --- skateboard::Application
    void paint(skateboard::Painter& p,skateboard::Size s,const skateboard::Theme& t) const override {frame_.paint(p,s,t);}
    skateboard::HitList hits(skateboard::Size s) const override {return frame_.hits(s);}
    const skateboard::Theme& theme() const override {return theme_;}
    uint32_t generation() const override {return input_.generation();}
    uint32_t route() const override {return current_*4u+tabs_[current_];}
    skateboard::Action dispatch(skateboard::PointerEvent event,bool ready) override {
        if(!valid_)return 0;
        if(measuredHistory_ && instrumentBand_ && (current_==Channels || current_==Waterfall)) {
            const ChannelPage& instrument=current_==Waterfall || channelView_==ChannelView::Waterfall?
                static_cast<const ChannelPage&>(channelWaterfall_):static_cast<const ChannelPage&>(channelAnalyzer_);
            const auto content=frame_.layout(size_).content;
            auto view=instrument.viewport({content.w,content.h});
            view.x+=content.x;view.y+=content.y;
            // DragScroll tracks its vertical axis. Transpose only gesture coordinates;
            // tap hit-testing below stays in screen coordinates.
            const int offset=instrument.offset(view),limit=instrument.limit(view);
            if(event.phase==skateboard::PointerPhase::Down){panAnchor_=event.point.x+offset;panMoving_=false;}
            auto sideways=event;
            std::swap(sideways.point.x,sideways.point.y);
            const auto drag=channelDrag_.dispatch(sideways,{view.y,view.x,view.h,view.w},
                offset,limit,input_.generation(),ready);
            if(drag.consumed) {
                input_.dispatch({skateboard::PointerPhase::Cancel,event.point,event.generation},hits(size_),false);
                // Lists amplify travel on the handheld. Keep channel columns under the finger.
                if(drag.changed)panMoving_=true;
                const int position=panMoving_ && event.phase!=skateboard::PointerPhase::Cancel?
                    std::clamp(panAnchor_-event.point.x,0,limit):offset;
                pending_=ChannelPage::scrollUnits(position,view.w);
                pendingGeneration_=event.generation;
                return drag.ended?EndChannelPan:position!=offset?PanChannels:0;
            }
        }
        if(kind()==Kind::Other)return input_.dispatch(event,hits(size_),ready);
        const auto result=scrollInput_.dispatch(event,hits(size_),scrollViewport(),scrollOffset(),scrollLimit(),ready);
        rest_.touch(event.phase,result.scrolling,nowMs_);
        if(result.scrolling) {
            pending_=result.offset;pendingGeneration_=event.generation;
            return result.finished?DragEnd:DragTo;
        }
        return result.action;
    }
    bool liveScroll(skateboard::Action action) const override {return action==DragTo || action==DragEnd || action==PanChannels || action==EndChannelPan;}
    skateboard::Repaint perform(skateboard::Action action) override {
        if(action==PanChannels || action==EndChannelPan) {
            if(pendingGeneration_==input_.generation()){
                channelAnalyzer_.scrollPosition(pending_);
                channelWaterfall_.scrollPosition(pending_);
                if(action==EndChannelPan)input_.reset();
            }
            return {frame_.layout(size_).content,false,false};
        }
        if(liveScroll(action)) {
            if(pendingGeneration_==input_.generation() && scrollLimit()>0) {
                (current_==top_?topOffset_:subOffset_)=std::max(0,std::min(pending_,scrollLimit()));
                rebuild();
                if(action==DragEnd)input_.reset();
            }
            // Repaint the page area only: below the tabs, down to the bottom.
            const auto l=frame_.layout(size_);
            const int top=l.tabs.h?l.tabs.y+l.tabs.h:l.header.h;
            return {{0,top,size_.width,l.content.y+l.content.h-top},false,false};
        }
        rest_.clear();
        if(action==Navigate && current_==Devices && groupLabel_[0]) {
            groupLabel_[0]=0;++groupRevision_;topOffset_=0;
        } else if(action==Navigate) {
            if(current_!=top_){current_=current_==Client?clientFrom_:top_;subOffset_=0;}
        } else if(current_==Channels && measuredHistory_ && action>=ViewNetworks && action<=ViewWaterfall) {
            if(action==ViewNetworks)channelView_=ChannelView::Networks;
            if(action==ViewFrames && busy_)channelView_=ChannelView::Frames;
            if(action==ViewWaterfall)channelView_=ChannelView::Waterfall;
        } else if(action>=TabBase && action<TabBase+3) {
            tabs_[current_]=static_cast<uint8_t>(action-TabBase);
            if(measuredHistory_ && (current_==Channels || current_==Waterfall))
                instrumentBand_=tabs_[current_];

            (current_==top_?topOffset_:subOffset_)=0;
        } else if(action==Filter && nearbyLists_ && (current_==Networks || current_==Devices)) {
            current_=current_==Networks?WifiFilter:BleFilter;subOffset_=0;     // Back leads to the list it was opened from.
        } else if(action==SortNext && sortCount()) {
            tabs_[current_]=static_cast<uint8_t>((tabs_[current_]+1)%sortCount());topOffset_=0;
        } else if(action==Find && (current_==Networks || current_==Devices)) {
            // With a search in force the button clears it; otherwise it opens the keyboard.
            if(searchBuf_[0]){searchBuf_[0]=0;topOffset_=0;++searchRevision_;}
            else {current_=Search;searchShift_=false;}
        } else if(action>=KeyBase && action<KeyBase+skateboard::keyboardKeyCount(keyboardModel_)) {
            const auto edit=skateboard::keyboardEdit(keyboardModel_,searchShift_,searchBuf_,searchCap,action);
            if(edit==skateboard::KeyEdit::Changed)++searchRevision_;
            if(edit==skateboard::KeyEdit::Accept)current_=top_;
        } else if(action==Record) {
            if(captureRead_)captureSwitch_(captureContext_,!captureRead_(captureContext_).running);
            else if(recorder_.active())recorder_.stop();else recorder_.start();   // The job tells the radio.
        } else if(measuredHistory_ && (current_==Channels || current_==Waterfall) && action>=ChannelBase) {
            const std::size_t slot=action-ChannelBase;
            if(instrumentBand_ && slot<surveyHighChannels.size())selectedHigh_=surveyHighChannels[slot];
            if(!instrumentBand_ && slot<recon::lowChannels.size())selectedLow_=recon::lowChannels[slot];
        } else if(action>=OpenBase && action<OpenBase+maxRows) {
            // A row's action is its place in the window the model holds, not in the whole list.
            const std::size_t slot=action-OpenBase;
            if(current_==Networks) {
                const auto* t=table();const std::size_t position=listModel_.windowFirst+slot;
                if(t && position<netCount_){netId_=t->rows[netOrder_[position]].id;openRow(netId_-1u);}
            } else if(current_==Probes && probes_) {
                const auto* t=probeTable();const std::size_t position=listModel_.windowFirst+slot;
                if(t && position<probeCount_){probeId_=t->rows[probeOrder_[position]].id;openRow(0);}
            } else if(current_==Clients && clients_) {
                const auto* t=clientTable();const std::size_t position=listModel_.windowFirst+slot;
                if(t && position<clientCount_){clientId_=t->rows[clientOrder_[position]].id;openRow(0);}
            } else if(current_==Devices && devices_) {
                const auto* t=deviceTable();const std::size_t position=listModel_.windowFirst+slot;
                if(t && position<devCount_ && devGroupCount_[position]>1) {
                    // A group opens to its addresses; Back comes out to the list again.
                    const auto& d=t->rows[devOrder_[position]];
                    std::snprintf(groupLabel_.data(),groupLabel_.size(),"%s",skateboard::bleRowLabel(d.name,d.company,d.makerData));
                    ++groupRevision_;topOffset_=0;
                } else if(t && position<devCount_){devId_=t->rows[devOrder_[position]].id;openRow(0);}
            } else if(slot<orderCount_)openRow(order_[slot]);
        } else if(action>=ItemBase && action<ItemBase+16) {
            change((action-ItemBase)/2,(action-ItemBase)%2==1);
            rebuild();
            return {skateboard::Rect{},true,false};   // Same rows, same targets: input stays live.
        }
        rebuild();input_.reset();
        return {};
    }
    void resized(skateboard::Size size) override {
        size_=size;theme_=skateboard::sized(skateboard::slick,size_);topOffset_=subOffset_=0;
        rebuild();input_.reset();
    }
    void shellStatus(const skateboard::StatusItem& item,skateboard::Action action) override {shell_=item;shellAction_=action;rebuild();}
    // The mock readings move every two seconds. The filter pages have nothing that moves.
    bool tick(uint32_t nowMs) override {
        nowMs_=nowMs;
        recorder_.service(nowMs);
        const uint32_t beat=nowMs/2000;
        if(beat==beat_ || (kind()==Kind::List && rest_.resting(nowMs)))return false;      // What a resting list missed comes as soon as it is done.
        beat_=beat;
        refreshNetworks();refreshDevices();refreshProbes();refreshClients();   // Once a beat, not once a publish: the list should not shuffle under a finger.
        // The waterfall gains a row every beat from the mock, or every new table from a scanner.
        const bool newRow=!measuredHistory_ || (lease_ && lease_.generation()!=waterfallGeneration_);
        if(newRow) {
            waterfallGeneration_=lease_.generation();
            if(measuredHistory_) {
                sampleWaterfall(lowWaterfall_,recon::lowChannels);
                sampleWaterfall(highWaterfall_,surveyHighChannels);
                std::move_backward(waterfallAt_.begin(),waterfallAt_.end()-1,waterfallAt_.end());
                waterfallAt_[0]=nowMs;
                waterfallCount_=std::min(waterfallCount_+1,waterfallRows);
            } else {
                for(std::size_t row=waterfallRows-1;row>0;--row)
                    std::copy_n(&bins_[(row-1)*recon::lowChannels.size()],recon::lowChannels.size(),&bins_[row*recon::lowChannels.size()]);
                fillWaterfallRow(0,beat_);
            }
        }
        rebuild();
        return kind()!=Kind::Settings;
    }

private:
    enum class Kind {List,Detail,Settings,Other};
    Kind kind() const {
        const uint8_t tab=tabs_[current_];
        switch(current_) {
        case Networks: case Clients: case Probes: case Devices: return Kind::List;
        case Network: return tab==0?Kind::Detail:tab==1 && !measuredHistory_?Kind::List:Kind::Other;
        case Client: case Probe: return Kind::Detail;
        case Device: return tab==0?Kind::Detail:Kind::Other;
        case WifiFilter: case BleFilter: return Kind::Settings;
        case Search: return Kind::Other;
        default: return Kind::Other;
        }
    }
    struct PageScreen final : skateboard::Screen {
        explicit PageScreen(const ReconApp& app):app_(app){}
        void paint(skateboard::Painter& p,skateboard::Size s,const skateboard::Theme& t) const override {current().paint(p,s,t);}
        skateboard::HitList hits(skateboard::Size s) const override {return current().hits(s);}
        const skateboard::Screen& current() const {
            switch(app_.kind()) {
            case Kind::List: return app_.list_;
            case Kind::Detail: return app_.detail_;
            case Kind::Settings: return app_.settings_;
            default: break;
            }
            switch(app_.current_) {
            case Channels:
                if(app_.measuredHistory_ && app_.channelView_==ChannelView::Waterfall)return app_.channelWaterfall_;
                if(app_.measuredHistory_)return app_.channelAnalyzer_;
                return app_.chart_;
            case Waterfall:
                if(app_.measuredHistory_)return app_.channelWaterfall_;
                return app_.waterfall_;
            case Capture: return app_.capture_;
            case Search: return app_.keyboard_;
            default: return app_.history_;
            }
        }
        const ReconApp& app_;
    };
    static skateboard::Role signalRole(int dbm) {
        return dbm>=-60?skateboard::Role::Success:dbm>=-75?skateboard::Role::Warning:skateboard::Role::Muted;
    }
    static bool isOpen(const recon::Network& n) {return !std::strcmp(n.security,"OPEN");}
    static bool isOpen(const recon::NetworkRow& n) {return n.security==0;}
    bool onNetworks() const {return current_==Networks || current_==WifiFilter;}
    // --- The scanner's table. A lease pins one whole table; it is swapped for a newer one
    // between frames, never during one, so rows and names stay put while they are on screen.
    const recon::NetworkTable* table() const {return lease_?&lease_.value():nullptr;}
    void refreshNetworks() {
        if(lease_ && lease_.generation()==networks_.lastGeneration())return;
        auto next=networks_.acquire();
        if(!next)return;             // The scanner was publishing at that instant: keep this table, ask again next beat.
        lease_=std::move(next);
        networkSnapshotAt_=nowMs_;
    }
    // While a network's detail is showing, ask the scanner not to drop it; let go when it closes.
    void keepOpenNetwork() {
        const uint32_t wanted=opened_ && current_==Network?netId_:0;
        if(wanted==pinned_)return;
        if(pins_){pins_->unpin(pinned_);pins_->pin(wanted);}
        pinned_=wanted;
    }
    const recon::NetworkRow* openNetwork() const {
        const auto* t=table();if(!t)return nullptr;
        for(std::size_t i=0;i<t->count;++i)if(t->rows[i].id==netId_)return &t->rows[i];
        return nullptr;
    }
    // --- Devices heard asking for networks, when the product listens for them: held and read
    // as the networks' table is. Not pinned: one the scanner drops reads GONE.
    bool onLiveProbes() const {return probes_ && current_==Probes;}
    const recon::DeviceTable* probeTable() const {return probeLease_?&probeLease_.value():nullptr;}
    void refreshProbes() {
        if(!probes_ || (probeLease_ && probeLease_.generation()==probes_->lastGeneration()))return;
        auto next=probes_->acquire();
        if(next)probeLease_=std::move(next);
    }
    const recon::DeviceRow* openProbe() const {
        const auto* t=probeTable();if(!t)return nullptr;
        for(std::size_t i=0;i<t->count;++i)if(t->rows[i].id==probeId_)return &t->rows[i];
        return nullptr;
    }
    // --- Devices heard on a network, held and read the same way. A row's name is the
    // network's address; the network's own name is looked up in the networks' table.
    bool onLiveClients() const {return clients_ && current_==Clients;}
    const recon::DeviceTable* clientTable() const {return clientLease_?&clientLease_.value():nullptr;}
    void refreshClients() {
        if(!clients_ || (clientLease_ && clientLease_.generation()==clients_->lastGeneration()))return;
        auto next=clients_->acquire();
        if(next)clientLease_=std::move(next);
    }
    const recon::DeviceRow* openClient() const {
        const auto* t=clientTable();if(!t)return nullptr;
        for(std::size_t i=0;i<t->count;++i)if(t->rows[i].id==clientId_)return &t->rows[i];
        return nullptr;
    }
    const recon::NetworkRow* networkOf(const recon::DeviceRow& client) const {
        uint8_t bssid[6];const auto* t=table();
        if(!t || !skateboard::core::clientNetworkOf(client.name,bssid))return nullptr;
        for(std::size_t i=0;i<t->count;++i)if(!std::memcmp(t->rows[i].bssid,bssid,6))return &t->rows[i];
        return nullptr;
    }
    std::size_t clientsOn(const recon::NetworkRow& network) const {
        const auto* t=clientTable();if(!t)return 0;
        char name[13];skateboard::core::clientNetworkName(name,network.bssid);
        std::size_t count=0;
        for(std::size_t i=0;i<t->count;++i)count+=!std::strcmp(t->rows[i].name,name);
        return count;
    }
    void orderClients() {
        const uint8_t sortBy=tabs_[Clients];
        if(clientLease_.generation()==clientGeneration_ && sortBy==clientSort_ && clientOrdered_)return;
        clientGeneration_=clientLease_.generation();clientSort_=sortBy;clientOrdered_=true;clientCount_=0;
        const auto* t=clientTable();if(!t)return;
        const auto& rows=t->rows;
        for(std::size_t i=0;i<t->count;++i)clientOrder_[clientCount_++]=static_cast<uint16_t>(i);
        auto sort=[&](auto less) {
            std::sort(clientOrder_.begin(),clientOrder_.begin()+clientCount_,[&](uint16_t a,uint16_t b){return less(a,b) || (!less(b,a) && a<b);});
        };
        // The page's sorts, in its order: SIGNAL, RECENT.
        if(sortBy==1)sort([&](uint16_t a,uint16_t b){return rows[a].lastSeconds<rows[b].lastSeconds;});
        else sort([&](uint16_t a,uint16_t b){return rows[a].signal>rows[b].signal;});
    }
    void orderProbes() {
        const uint8_t sortBy=tabs_[Probes];
        if(probeLease_.generation()==probeGeneration_ && sortBy==probeSort_ && probeOrdered_)return;
        probeGeneration_=probeLease_.generation();probeSort_=sortBy;probeOrdered_=true;probeCount_=0;
        const auto* t=probeTable();if(!t)return;
        const auto& rows=t->rows;
        for(std::size_t i=0;i<t->count;++i)probeOrder_[probeCount_++]=static_cast<uint16_t>(i);
        auto sort=[&](auto less) {
            std::sort(probeOrder_.begin(),probeOrder_.begin()+probeCount_,[&](uint16_t a,uint16_t b){return less(a,b) || (!less(b,a) && a<b);});
        };
        // The page's sorts, in its order: SIGNAL, RECENT, NAME.
        if(sortBy==1)sort([&](uint16_t a,uint16_t b){return rows[a].lastSeconds<rows[b].lastSeconds;});
        else if(sortBy==2)sort([&](uint16_t a,uint16_t b){const char* x=rows[a].name;const char* y=rows[b].name;return x[0] && (!y[0] || std::strcmp(x,y)<0);});
        else sort([&](uint16_t a,uint16_t b){return rows[a].signal>rows[b].signal;});
    }
    // --- A BLE scanner's table, when the product has one: held and read as the networks' is.
    bool onLiveDevices() const {return devices_ && (current_==Devices || current_==BleFilter);}
    const recon::DeviceTable* deviceTable() const {return deviceLease_?&deviceLease_.value():nullptr;}
    void refreshDevices() {
        if(!devices_ || (deviceLease_ && deviceLease_.generation()==devices_->lastGeneration()))return;
        auto next=devices_->acquire();
        if(next){deviceLease_=std::move(next);deviceObservedAt_=nowMs_;}
    }
    void keepOpenDevice() {
        const uint32_t wanted=devices_ && opened_ && (current_==Device || current_==History)?devId_:0;
        if(wanted==devicePinned_)return;
        if(devicePins_){devicePins_->unpin(devicePinned_);devicePins_->pin(wanted);}
        devicePinned_=wanted;
    }
    const recon::DeviceRow* openDevice() const {
        const auto* t=deviceTable();if(!t)return nullptr;
        for(std::size_t i=0;i<t->count;++i)if(t->rows[i].id==devId_)return &t->rows[i];
        return nullptr;
    }
    bool passes(const recon::DeviceRow& d) const {return (!bleFilter_.namedOnly || d.name[0]) && (!skateboard::core::bleSignalAvailable(d.signal) || d.signal>=bleFilter_.minimum);}
    struct DeviceKey {
        uint32_t generation=0,search=0;uint8_t sort=0;bool named=false;int8_t minimum=0;bool valid=false;uint32_t group=0;
        bool operator==(const DeviceKey& o) const {
            return generation==o.generation && search==o.search && sort==o.sort && named==o.named && minimum==o.minimum && valid==o.valid && group==o.group;
        }
    };
    void orderDevices() {
        const uint8_t sortBy=current_==Devices?tabs_[Devices]:0;
        const DeviceKey key{deviceLease_.generation(),searchRevision_,sortBy,bleFilter_.namedOnly,bleFilter_.minimum,true,groupRevision_};
        if(key==deviceKey_)return;
        deviceKey_=key;devCount_=0;
        const auto* t=deviceTable();if(!t)return;
        const auto& rows=t->rows;
        const auto label=[&](const recon::DeviceRow& d){return skateboard::bleRowLabel(d.name,d.company,d.makerData);};
        // Opened from a group: that group's addresses only.
        const auto inView=[&](const recon::DeviceRow& d){return !groupLabel_[0] || (groupable(d) && !std::strcmp(label(d),groupLabel_.data()));};
        for(std::size_t i=0;i<t->count;++i)
            if(passes(rows[i]) && fresh(rows[i]) && inView(rows[i]) && nameMatches(label(rows[i])))devOrder_[devCount_++]=static_cast<uint16_t>(i);
        auto sort=[&](auto less) {
            std::sort(devOrder_.begin(),devOrder_.begin()+devCount_,[&](uint16_t a,uint16_t b){return less(a,b) || (!less(b,a) && a<b);});
        };
        if(sortBy==1)sort([&](uint16_t a,uint16_t b){const char* x=skateboard::bleRowLabel(rows[a].name,rows[a].company,rows[a].makerData);const char* y=skateboard::bleRowLabel(rows[b].name,rows[b].company,rows[b].makerData);return std::strcmp(x,y)<0;});
        else if(sortBy==2)sort([&](uint16_t a,uint16_t b){return rows[a].lastSeconds<rows[b].lastSeconds;});
        else sort([&](uint16_t a,uint16_t b){
            const bool haveA=skateboard::core::bleSignalAvailable(rows[a].signal),haveB=skateboard::core::bleSignalAvailable(rows[b].signal);
            return haveA!=haveB?haveA:haveA && rows[a].signal>rows[b].signal;
        });
        // Unnamed devices under random addresses (Apple's change every quarter hour or so) of one
        // kind make one row, where the first of them in this order stands for the rest.
        std::fill(devGroupCount_.begin(),devGroupCount_.begin()+devCount_,uint16_t(1));
        if(groupLabel_[0] || historyPicker_)return;
        std::size_t kept=0;
        for(std::size_t k=0;k<devCount_;++k) {
            const auto& d=rows[devOrder_[k]];
            std::size_t at=kept;
            if(groupable(d))for(std::size_t j=0;j<kept;++j)
                if(groupable(rows[devOrder_[j]]) && !std::strcmp(label(rows[devOrder_[j]]),label(d))){at=j;break;}
            if(at==kept){devOrder_[kept]=devOrder_[k];devGroupCount_[kept]=1;devGroupNewest_[kept]=d.lastSeconds;++kept;}
            else {++devGroupCount_[at];devGroupNewest_[at]=std::min(devGroupNewest_[at],d.lastSeconds);}
        }
        devCount_=kept;
    }
    // Rows the BLE list groups: no name, a random address, on no watch list, and a maker it knows
    // (an unknown thing is left on its own row rather than lumped with other unknowns).
    static bool groupable(const recon::DeviceRow& d) {return !d.name[0] && d.random && !d.watch && skateboard::bleManufacturerName(d.company);}
    // The BLE list leaves out what has not been heard for a minute (an address a device has moved
    // on from stops being heard), unless it is on the watch list or a history is being picked.
    static constexpr uint16_t listForSeconds=60;
    bool fresh(const recon::DeviceRow& d) const {return historyPicker_ || d.watch || d.lastSeconds<=listForSeconds;}
    bool passes(const recon::NetworkRow& n) const {
        const bool high=n.channel>14;
        return !(wifiFilter_.band==1 && high) && !(wifiFilter_.band==2 && !high) &&
               !(wifiFilter_.security==1 && !isOpen(n)) && !(wifiFilter_.security==2 && isOpen(n)) &&
               (wifiFilter_.hidden || n.name[0]);
    }
    // Which rows of the table the list shows, in order. This is the costly part of a long
    // list, so it is redone only when the table, the sort, the filter or the search changes:
    // scrolling never comes here.
    struct OrderKey {
        uint32_t generation=0,search=0;uint8_t sort=0,band=0,security=0;bool hidden=false,valid=false;
        bool operator==(const OrderKey& o) const {
            return generation==o.generation && search==o.search && sort==o.sort && band==o.band && security==o.security &&
                   hidden==o.hidden && valid==o.valid;
        }
    };
    void orderNetworks() {
        const uint8_t sortBy=current_==Networks?tabs_[Networks]:0;
        const OrderKey key{lease_.generation(),searchRevision_,sortBy,wifiFilter_.band,wifiFilter_.security,wifiFilter_.hidden,true};
        if(key==orderKey_)return;
        orderKey_=key;++netOrders_;netCount_=0;
        const auto* t=table();if(!t)return;
        const auto& rows=t->rows;
        for(std::size_t i=0;i<t->count;++i)if(passes(rows[i]) && nameMatches(rows[i].name))netOrder_[netCount_++]=static_cast<uint16_t>(i);
        // std::sort, with the table position settling ties: no allocation, and a steady order.
        auto sort=[&](auto less) {
            std::sort(netOrder_.begin(),netOrder_.begin()+netCount_,[&](uint16_t a,uint16_t b){return less(a,b) || (!less(b,a) && a<b);});
        };
        if(sortBy==1)sort([&](uint16_t a,uint16_t b){const char* x=rows[a].name;const char* y=rows[b].name;return x[0] && (!y[0] || std::strcmp(x,y)<0);});
        else if(sortBy==2)sort([&](uint16_t a,uint16_t b){return rows[a].channel<rows[b].channel;});
        else sort([&](uint16_t a,uint16_t b){return rows[a].signal>rows[b].signal;});
    }
    static const char* shownName(const char* name,const char* missing) {return name[0]?name:missing;}
    bool passes(const recon::Network& n) const {
        const bool high=n.channel>14;
        return !(wifiFilter_.band==1 && high) && !(wifiFilter_.band==2 && !high) &&
               !(wifiFilter_.security==1 && !isOpen(n)) && !(wifiFilter_.security==2 && isOpen(n)) &&
               (wifiFilter_.hidden || n.name[0]);
    }
    bool passes(const recon::Device& d,std::size_t index) const {
        return (!bleFilter_.namedOnly || d.name[0]) && recon::signalNow(d.signal,beat_,index)>=bleFilter_.minimum;
    }
    // How many of the scanner's networks, heard in the last half minute, are on `channel`.
    unsigned heardOn(uint8_t channel) const {
        unsigned n=0;
        if(const auto* t=table())for(std::size_t i=0;i<t->count;++i)n+=t->rows[i].channel==channel && uint32_t(t->rows[i].lastSeconds)+(nowMs_-networkSnapshotAt_)/1000<=30;
        return n;
    }
    template<std::size_t Count>
    void sampleWaterfall(std::array<uint8_t,waterfallRows*Count>& bins,const std::array<uint8_t,Count>& channels) {
        std::move_backward(bins.begin(),bins.end()-Count,bins.end());
        for(std::size_t i=0;i<Count;++i)
            bins[i]=static_cast<uint8_t>(std::min(254u,heardOn(channels[i])));
    }
    void fillWaterfallRow(std::size_t row,uint32_t beat) {
        for(std::size_t i=0;i<recon::lowChannels.size();++i)
            bins_[row*recon::lowChannels.size()+i]=static_cast<uint8_t>(recon::busy(false,i,beat)*255/100);
    }
    void openRow(std::size_t index) {
        subOffset_=0;
        switch(current_) {
        case Networks: net_=index;current_=Network;tabs_[Network]=0;break;
        case Network: case Clients: clientFrom_=current_;client_=index;current_=Client;break;
        case Probes: probe_=index;current_=Probe;break;
        case Devices: device_=index;current_=Device;tabs_[Device]=historyPicker_?1:0;break;
        default: break;
        }
    }
    void change(std::size_t index,bool plus) {
        if(current_==WifiFilter) {
            if(index==0){wifiFilter_.band=static_cast<uint8_t>((wifiFilter_.band+1)%3);wifi_.bands(static_cast<hal_wifi::Bands>(wifiFilter_.band));}
            else if(index==1)wifiFilter_.security=static_cast<uint8_t>((wifiFilter_.security+1)%3);
            else if(index==2)wifiFilter_.hidden=!wifiFilter_.hidden;
        } else if(current_==BleFilter) {
            if(index==0)bleFilter_.namedOnly=!bleFilter_.namedOnly;
            else if(index==1) {
                bleFilter_.minimum=static_cast<int8_t>(std::max(-100,std::min(-40,bleFilter_.minimum+(plus?10:-10))));
                ble_.minimumSignal(bleFilter_.minimum);
            }
        }
    }
    // Which table entries the page shows, in the order its sort header asks for.
    void buildOrder() {
        orderCount_=0;
        auto push=[&](std::size_t i){order_[orderCount_++]=static_cast<uint8_t>(i);};
        const uint8_t tab=tabs_[current_];
        auto sort=[&](auto less){std::stable_sort(order_.begin(),order_.begin()+orderCount_,less);};
        auto byName=[](const char* a,const char* b){return a[0] && (!b[0] || std::strcmp(a,b)<0);};   // Unnamed last.
        switch(current_) {
        case Network:
            for(std::size_t i=0;i<recon::clients.size();++i)if(recon::clients[i].network==static_cast<int>(net_))push(i);
            break;
        case Clients:
            if(clients_)break;       // The listener's table is put in order by orderClients().
            for(std::size_t i=0;i<recon::clients.size();++i)push(i);
            if(tab==1)sort([&](uint8_t a,uint8_t b){return since(recon::clients[a].signal,a)<since(recon::clients[b].signal,b);});
            else sort([&](uint8_t a,uint8_t b){return now(recon::clients[a].signal,a)>now(recon::clients[b].signal,b);});
            break;
        case Probes:
            if(probes_)break;        // The listener's table is put in order by orderProbes().
            for(std::size_t i=0;i<recon::probes.size();++i)push(i);
            if(tab==0)sort([&](uint8_t a,uint8_t b){return now(recon::probes[a].signal,a)>now(recon::probes[b].signal,b);});
            else if(tab==1)sort([&](uint8_t a,uint8_t b){return since(recon::probes[a].signal,a)<since(recon::probes[b].signal,b);});
            else sort([&](uint8_t a,uint8_t b){return byName(recon::probes[a].asked,recon::probes[b].asked);});
            break;
        case Devices: case BleFilter:
            if(devices_)break;       // The scanner's table is put in order by orderDevices().
            for(std::size_t i=0;i<recon::devices.size();++i)if(passes(recon::devices[i],i) && nameMatches(recon::devices[i].name))push(i);
            if(current_==Devices && tab==1)sort([&](uint8_t a,uint8_t b){return byName(recon::devices[a].name,recon::devices[b].name);});
            else if(current_==Devices && tab==2)sort([&](uint8_t a,uint8_t b){return since(recon::devices[a].signal,a)<since(recon::devices[b].signal,b);});
            else sort([&](uint8_t a,uint8_t b){return now(recon::devices[a].signal,a)>now(recon::devices[b].signal,b);});
            break;
        default: break;
        }
    }
    // The orders each list can be put in; the list's position in tabs_ picks one.
    std::size_t sortCount() const {return current_==Networks || current_==Probes || current_==Devices?3:current_==Clients?2:0;}
    const char* sortName() const {
        static constexpr const char* networks[]={"SIGNAL","NAME","CH"},*clients[]={"SIGNAL","RECENT"},
                                    *probes[]={"SIGNAL","RECENT","NAME"},*devices[]={"SIGNAL","NAME","RECENT"};
        const uint8_t which=tabs_[current_];
        return current_==Networks?networks[which%3]:current_==Clients?clients[which%2]:current_==Probes?probes[which%3]:devices[which%3];
    }
    unsigned since(int8_t base,std::size_t item) const {return recon::secondsSince(base,beat_,item);}
    bool nameMatches(const char* name) const {
        if(!searchBuf_[0])return true;
        if(!name[0])return false;                 // A hidden name never matches a query.
        auto lower=[](char c){return c>='A' && c<='Z'?static_cast<char>(c-'A'+'a'):c;};
        for(const char* at=name;*at;++at) {
            const char* a=at;const char* q=searchBuf_;
            while(*a && *q && lower(*a)==lower(*q)){++a;++q;}
            if(!*q)return true;
        }
        return false;
    }
    int now(int8_t base,std::size_t item) const {return recon::signalNow(base,beat_,item);}
    template <std::size_t N> static void shortAddress(std::array<char,N>& out,const uint8_t* a) {
        std::snprintf(out.data(),out.size(),"%02X:%02X:%02X",a[3],a[4],a[5]);
    }
    vendor::Detail vendor_{};
    void rebuild() {
        vendor_.wanted=0;names_.begin();
        using R=skateboard::Role;
        const skateboard::ControlModel hidden{"",0,skateboard::Availability::Hidden};
        const Kind k=kind();const uint8_t tab=tabs_[current_];
        buildOrder();

        if(onNetworks())orderNetworks();
        if(onLiveDevices())orderDevices();
        if(onLiveProbes())orderProbes();
        if(onLiveClients())orderClients();
        keepOpenNetwork();keepOpenDevice();

        // --- Details: label and value pairs for the one thing that was opened.
        fieldCount_=0;
        auto field=[&](const char* label,const char* value,bool highlighted=false){fields_[fieldCount_++]={label,value,highlighted};};
        auto print=[&](const char* format,auto... values) {
            auto& out=fieldText_[fieldCount_];std::snprintf(out.data(),out.size(),format,values...);return out.data();
        };
        auto address=[&](const uint8_t* a){return print("%02X:%02X:%02X:%02X:%02X:%02X",a[0],a[1],a[2],a[3],a[4],a[5]);};
        const recon::NetworkRow* const opened=current_==Network?openNetwork():nullptr;
        if(k==Kind::Detail && current_==Network && !opened) {
            field("NAME","GONE");                      // The scanner no longer lists it.
        } else if(k==Kind::Detail && current_==Network) {
            const auto& n=*opened;
            if(std::strlen(n.name)<=10)field("NAME",shownName(n.name,"HIDDEN"));
            else for(size_t at=0;at<std::strlen(n.name);at+=10) {
                const auto* part=print("%.10s",n.name+at);
                field(at?"":"NAME",part);
            }
            field("BSSID",address(n.bssid));field("VENDOR",measuredHistory_?vendor_.label(n.bssid):recon::vendorName(n.vendor));
            field("SECURITY",recon::securities[n.security%recon::securities.size()],isOpen(n));field("BAND",n.channel>14?"5 GHz":"2.4 GHz");
            field("CHANNEL",print("%u",n.channel));field("WIDTH",print("%u MHz",n.widthMhz));
            field("SIGNAL",print("%d dBm",n.signal));
            field("FIRST",print("%u min",n.firstMinutes));field("LAST",print("%u s",n.lastSeconds));
            field("SEEN",print("%ux",n.timesSeen));
            // What its beacon says of itself, where the scan reported it: a dash where it did not.
            field("CIPHER",recon::ciphers[n.cipher%recon::ciphers.size()]);
            {auto& out=fieldText_[fieldCount_];recon::modesText(n.modes,out.data(),out.size());field("MODES",out.data());}
            field("COUNTRY",n.country[0]?print("%c%c",n.country[0],n.country[1]):"-");
            field("WPS",n.flags&recon::networkWps?"OFFERED":"NO",(n.flags&recon::networkWps)!=0);
            // What its beacon claims, not a measured range: nothing here asks it for one.
            field("RANGING",n.flags&recon::networkFtm?"ANSWERS FTM":"NO",(n.flags&recon::networkFtm)!=0);
            // Devices heard exchanging data with it, where the product listens for that.
            if(clients_)field("CLIENTS",print("%u",static_cast<unsigned>(clientsOn(n))));
            if(n.watch && watchlist_)field("WATCH",watchlist_->label(n.watch),n.hit!=0);
        } else if(k==Kind::Detail && current_==Client && clients_) {
            if(const recon::DeviceRow* const c=openClient()) {
                const recon::NetworkRow* const on=networkOf(*c);
                uint8_t bssid[6]{};skateboard::core::clientNetworkOf(c->name,bssid);
                field("DEVICE",address(c->address));
                field("ADDR TYPE",c->random?"RANDOM":"PUBLIC");field("VENDOR",vendor_.label(c->address,c->random));
                // The network's name only when the scan lists it now; its address always.
                field("NETWORK",on?print("%.19s",shownName(on->name,"HIDDEN")):"NOT LISTED");
                field("BSSID",address(bssid));
                if(c->service)field("CHANNEL",print("%u",c->service));
                field("SIGNAL",print("%d dBm",c->signal));
                field("TIMES",print("%ux",c->timesSeen));
                field("FIRST",print("%u min",c->firstMinutes));field("LAST",print("%u s",c->lastSeconds));
                if(c->watch && watchlist_)field("WATCH",watchlist_->label(c->watch),c->hit!=0);
            } else field("DEVICE","GONE");             // The listener no longer lists it.
        } else if(k==Kind::Detail && current_==Client) {
            const auto& c=recon::clients[client_];
            field("ADDRESS",address(c.address));field("VENDOR",c.vendor);
            field("NETWORK",c.network<0?"NONE":shownName(recon::networks[c.network].name,"HIDDEN"),c.network<0);
            field("SIGNAL",print("%d dBm",recon::signalNow(c.signal,beat_,client_)));
            field("PACKETS",print("%u",c.packets));field("LAST",print("%u s",since(c.signal,client_)));
        } else if(k==Kind::Detail && current_==Probe && probes_) {
            if(const recon::DeviceRow* const p=openProbe()) {
                field("ASKED FOR",shownName(p->name,"ANY NETWORK"));field("DEVICE",address(p->address));
                field("ADDR TYPE",p->random?"RANDOM":"PUBLIC");field("VENDOR",vendor_.label(p->address,p->random));
                field("SIGNAL",print("%d dBm",p->signal));
                field("TIMES",print("%ux",p->timesSeen));
                field("FIRST",print("%u min",p->firstMinutes));field("LAST",print("%u s",p->lastSeconds));
                if(p->watch && watchlist_)field("WATCH",watchlist_->label(p->watch),p->hit!=0);
            } else field("ASKED FOR","GONE");          // The listener no longer lists it.
        } else if(k==Kind::Detail && current_==Probe) {
            const auto& p=recon::probes[probe_];const auto& c=recon::clients[p.client];
            field("ASKED FOR",shownName(p.asked,"ANY"));field("DEVICE",address(c.address));field("VENDOR",c.vendor);
            field("SIGNAL",print("%d dBm",recon::signalNow(p.signal,beat_,probe_)));
            field("TIMES",print("%ux",p.count));field("LAST",print("%u s",since(p.signal,probe_)));
        } else if(k==Kind::Detail && devices_) {
            if(const recon::DeviceRow* const d=openDevice()) {
                field("NAME",shownName(d->name,"UNNAMED"));field("ADDRESS",address(d->address));
                field("RADIO",!d->classic?"BLE":d->lowEnergy?"BLE + CLASSIC":"BT CLASSIC");
                field("ADDR TYPE",d->random?"RANDOM":"PUBLIC");
                field("ADDR VENDOR",d->random?"PRIVATE ADDRESS":vendor_.label(d->address));
                const char* company="NONE";
                if(d->company!=recon::noCompany) {
                    const char* name=skateboard::bleManufacturerName(d->company);
                    company=name?print("%s (0x%04X)",name,d->company):print("0x%04X",d->company);
                }
                field("ADVERTISED COMPANY",company);
                if(d->company==0x004C)if(const char* kind=skateboard::bleAppleMessage(d->makerData))field("APPLE MESSAGE",kind);
                if(d->service)field("SERVICE",print("0x%04X",d->service));
                field("SIGNAL",skateboard::core::bleSignalAvailable(d->signal)?print("%d dBm",d->signal):"NO SIGNAL");
                field("FIRST",print("%u min",d->firstMinutes));field("LAST",print("%u s",d->lastSeconds));
                field("SEEN",print("%ux",d->timesSeen));
                if(d->watch && watchlist_)field("WATCH",watchlist_->label(d->watch),d->hit!=0);
            } else field("NAME","GONE");               // The scanner no longer lists it.
        } else if(k==Kind::Detail) {
            const auto& d=recon::devices[device_];
            field("NAME",shownName(d.name,"UNNAMED"));field("ADDRESS",address(d.address));
            field("ADDR TYPE",d.randomAddress?"RANDOM":"PUBLIC");field("ADDR VENDOR",d.randomAddress?"PRIVATE ADDRESS":d.vendor);field("TYPE",d.type);
            field("SIGNAL",print("%d dBm",recon::signalNow(d.signal,beat_,device_)));field("SERVICES",d.services);
            field("FIRST",print("%u min",d.firstMinutes));field("LAST",print("%u s",since(d.signal,device_)));
        }
        clientFooter_=k==Kind::Detail && findableClient();          // FIND on a client's page is the host's.
        detailModel_={"",fields_.data(),fieldCount_,{{clientFooter_?skateboard::ControlModel{"FIND",FindClient}:hidden,hidden}},0,k==Kind::Detail?scrollOffset():0};

        // --- Filters: typed rows. SHOWN says how much of the table passes.
        using K=skateboard::SettingKind;
        std::size_t rows=0;
        auto setting=[&](const char* label,K kind,const char* value,bool on=false) {
            items_[rows]={static_cast<skateboard::ItemId>(rows+1),label,kind,value,kind==K::Info?skateboard::Action(0):actionFor(rows),on};
            ++rows;
        };
        static constexpr const char* bands[]={"BOTH","2.4 GHz","5 GHz"};
        static constexpr const char* securities[]={"ALL","OPEN","SECURED"};
        if(current_==WifiFilter) {
            std::snprintf(shownText_.data(),shownText_.size(),"%u/%u",static_cast<unsigned>(netCount_),static_cast<unsigned>(networkTotal()));
            setting("BAND",K::Choice,bands[wifiFilter_.band]);setting("SECURITY",K::Choice,securities[wifiFilter_.security]);
            setting("HIDDEN",K::Toggle,"",wifiFilter_.hidden);setting("SHOWN",K::Info,shownText_.data());
        } else if(current_==BleFilter) {
            std::snprintf(shownText_.data(),shownText_.size(),"%u/%u",static_cast<unsigned>(devices_?devCount_:orderCount_),static_cast<unsigned>(deviceTotal()));
            std::snprintf(minimumText_.data(),minimumText_.size(),"%d",bleFilter_.minimum);
            setting("NAMED ONLY",K::Toggle,"",bleFilter_.namedOnly);setting("MIN dBm",K::Step,minimumText_.data());
            setting("SHOWN",K::Info,shownText_.data());
        }
        settingsModel_={"",items_.data(),rows,k==Kind::Settings?scrollOffset():0,theme_.textScale};

        // --- Channel analyzer and waterfall.
        const bool high=(current_==Channels || (current_==Waterfall && measuredHistory_)) && tab==1;
        const auto* channelLabels=high && measuredHistory_?surveyHighChannels.data():
                                  high?recon::highChannels.data():recon::lowChannels.data();
        const std::size_t channels=high && measuredHistory_?surveyHighChannels.size():
                                   high?recon::highChannels.size():recon::lowChannels.size();
        const bool frames=current_==Channels && measuredHistory_ && showingFrames();
        channelAnalyzer_.showFrameRate(frames);
        if(frames) {
            // Frames a second on each channel, from whoever listened there; no bar where nobody has lately.
            uint16_t rate=0;int8_t strongest=-128;bool selectedKnown=false;const uint8_t selected=high?selectedHigh_:selectedLow_;
            for(std::size_t i=0;i<channels;++i) {
                uint16_t one=0;int8_t loud=-128;
                const bool known=busy_(busyContext_,channelLabels[i],one,loud);
                samples_[i]={static_cast<int32_t>(one),known};
                if(known && channelLabels[i]==selected){selectedKnown=true;rate=one;strongest=loud;}
            }
            if(!selectedKnown)std::snprintf(busyText_.data(),busyText_.size(),"CH %u: NOT LISTENED TO LATELY",unsigned(selected));
            else if(strongest==-128)std::snprintf(busyText_.data(),busyText_.size(),"CH %u: %u FRAMES/S",unsigned(selected),unsigned(rate));
            else std::snprintf(busyText_.data(),busyText_.size(),"CH %u: %u FRAMES/S, STRONGEST %d dBm",unsigned(selected),unsigned(rate),int(strongest));
        }
        else for(std::size_t i=0;i<channels;++i) {
            samples_[i]={measuredHistory_?static_cast<int32_t>(heardOn(channelLabels[i])):
                                          static_cast<int32_t>(recon::busy(high,i,beat_)),
                         !measuredHistory_ || (lease_ && lease_.generation()!=0 && nowMs_-networkSnapshotAt_<=30000)};
        }
        if(measuredHistory_) {
            const skateboard::ChannelAxis axis{channelLabels,high?selectedHigh_:selectedLow_,ChannelBase};
            // Keep a stable count scale. The selected channel readout shows the actual count.
            if(frames)chartModel_={"",samples_.data(),channels,0,framesScale,busyText_.data(),{{hidden,hidden}}};
            else chartModel_={"",samples_.data(),channels,0,12,lease_ && nowMs_-networkSnapshotAt_>30000?"STALE DATA":"RECENT NETWORKS (12+)",{{hidden,hidden}}};
            chartModel_.channels=axis;
            for(std::size_t row=0;row<waterfallCount_;++row)waterfallAge_[row]=(nowMs_-waterfallAt_[row])/1000;
            waterfallModel_={"NETWORK HISTORY",high?highWaterfall_.data():lowWaterfall_.data(),
                waterfallCount_,channels,waterfallCount_ && waterfallAge_[0]>30,axis,waterfallAge_.data()};
            channelAnalyzer_.history(frames?nullptr:&waterfallModel_);
        }
        else chartModel_={"",samples_.data(),channels,0,100,high?"CH 36-161, % BUSY":"CH 1-13, % BUSY",{{hidden,hidden}}};
        if(!measuredHistory_)waterfallModel_={"",bins_.data(),waterfallRows,recon::lowChannels.size(),false};

        // --- Signal history: for the open network, the open device, or the last device opened.
        const bool ofNetwork=current_==Network;
        const std::size_t subject=ofNetwork?net_:device_;
        const recon::DeviceRow* const openedDevice=devices_ && (current_==Device || current_==History)?openDevice():nullptr;
        const int8_t base=ofNetwork?(opened?opened->base:int8_t(-100)):devices_?(openedDevice?openedDevice->base:int8_t(-100)):recon::devices[device_].signal;
        const bool traced=measuredHistory_ && (ofNetwork || (devices_ && (current_==Device || current_==History)));
        if(traced) {
            const bool device=!ofNetwork;
            const uint32_t id=device?devId_:netId_,generation=device?deviceLease_.generation():lease_.generation();
            if(id!=traceId_ || device!=traceDevice_){traceId_=id;traceDevice_=device;traceCount_=0;traceGeneration_=generation-1;}
            if(generation!=traceGeneration_) {
                traceGeneration_=generation;
                // Heard in the pass this table came from: the scanner writes zero seconds since.
                const bool heard=device?(openedDevice && !openedDevice->lastSeconds && skateboard::core::bleSignalAvailable(openedDevice->signal)):(opened && !opened->lastSeconds);
                if(traceCount_==historyLength){std::copy(trace_.begin()+1,trace_.end(),trace_.begin());--traceCount_;}
                trace_[traceCount_++]={static_cast<int16_t>(heard?(device?openedDevice->signal:opened->signal):0),heard};
            }
            for(std::size_t i=0;i<historyLength;++i)line_[i]=i<traceCount_?trace_[i]:skateboard::LineSample{0,false};
        } else {
            traceId_=0;traceCount_=0;
            for(std::size_t i=0;i<historyLength;++i)
                line_[i]=skateboard::core::bleSignalAvailable(base)?skateboard::LineSample{static_cast<int16_t>(recon::signalNow(base,beat_+static_cast<uint32_t>(i),subject)),true}:skateboard::LineSample{0,false};
        }
        historyModel_={"",line_.data(),historyLength,-100,-30,-70,true,false,"dBm"};

        // --- Capture status.
        // The capture page shows the recorder job's snapshot; it holds none of this itself.
        bool capturing_=false;
        if(captureRead_) {
            // A real capture: what the product says, as it says it.
            const CaptureStatus c=captureRead_(captureContext_);capturing_=c.running;
            std::snprintf(captureText_[0].data(),captureText_[0].size(),"%lu",static_cast<unsigned long>(c.frames));
            if(c.bytes<1024u*1024u)std::snprintf(captureText_[1].data(),captureText_[1].size(),"%lu kB",static_cast<unsigned long>(c.bytes/1024));
            else std::snprintf(captureText_[1].data(),captureText_[1].size(),"%lu.%lu MB",static_cast<unsigned long>(c.bytes/1048576u),static_cast<unsigned long>(c.bytes%1048576u*10/1048576u));
            std::snprintf(captureText_[2].data(),captureText_[2].size(),"%02lu:%02lu",static_cast<unsigned long>(c.seconds/60),static_cast<unsigned long>(c.seconds%60));
            std::snprintf(captureText_[3].data(),captureText_[3].size(),"CAP %03d",c.file);
            if(c.channel)std::snprintf(captureText_[4].data(),captureText_[4].size(),"%u",unsigned(c.channel));
            std::snprintf(captureText_[5].data(),captureText_[5].size(),"%lu LOST",static_cast<unsigned long>(c.lost));
            cards_={{{"STATE",!c.card?"NO CARD":c.running?(c.lost?captureText_[5].data():"CAPTURING"):"IDLE"},{"FRAMES",captureText_[0].data()},{"SIZE",captureText_[1].data()},
                     {"TIME",captureText_[2].data()},{"CHANNEL",c.channel?captureText_[4].data():"-"},{"FILE",c.file>=0?captureText_[3].data():"NONE"}}};
        } else {
        RecorderJob::Snapshot shot{};
        if(const auto lease=recorder_.snapshots().acquire())shot=lease.value();
        capturing_=shot.running;const uint32_t packets_=shot.packets,captureSeconds_=shot.seconds;const unsigned captureFile_=shot.file;
        std::snprintf(captureText_[0].data(),captureText_[0].size(),"%lu",static_cast<unsigned long>(packets_));
        std::snprintf(captureText_[1].data(),captureText_[1].size(),"%lu kB",static_cast<unsigned long>(packets_*3/10));
        std::snprintf(captureText_[2].data(),captureText_[2].size(),"%02lu:%02lu",static_cast<unsigned long>(captureSeconds_/60),static_cast<unsigned long>(captureSeconds_%60));
        std::snprintf(captureText_[3].data(),captureText_[3].size(),"CAP-%02u",static_cast<unsigned>(captureFile_));
        cards_={{{"STATE",capturing_?"CAPTURING":"IDLE"},{"PACKETS",captureText_[0].data()},{"SIZE",captureText_[1].data()},
                 {"TIME",captureText_[2].data()},{"CHANNEL","HOP"},{"FILE",captureFile_?captureText_[3].data():"NONE"}}};
        }
        captureModel_={"",cards_.data(),cards_.size(),{{hidden,hidden}}};

        // --- The frame: title, back arrow, tabs (a sort header on the lists), and the capture footer.
        static constexpr const char* titles[PageCount]={"","NETWORKS","","CLIENTS","","PROBES","PROBE","CHANNELS","WATERFALL",
                                                        "CAPTURE","WIFI FILTER","DEVICES","","BLE FILTER","","FIND"};
        if(current_==Client && clients_) {
            if(const auto* c=openClient())shortAddress(title_,c->address);else std::snprintf(title_.data(),title_.size(),"GONE");
        } else if(current_==Client)shortAddress(title_,recon::clients[client_].address);
        keyboardModel_.value=searchBuf_;keyboardModel_.shift=searchShift_;
        frameModel_.title=current_==Network?(opened?(std::strlen(opened->name)>10?"NETWORK":shownName(opened->name,"HIDDEN")):"GONE"):current_==Client?title_.data():
                          current_==Search?"FIND":current_==Devices && historyPicker_?"PICK A DEVICE":current_==Devices && groupLabel_[0]?groupLabel_.data():
                          current_==Device || current_==History?
                              (devices_?(openedDevice?shownName(openedDevice->name,"UNNAMED"):"GONE"):shownName(recon::devices[device_].name,"UNNAMED")):titles[current_];
        const bool inGroup=current_==Devices && groupLabel_[0];      // Back from a group's addresses is to the list.
        frameModel_.back=current_!=top_ || hosted_ || inGroup;
        frameModel_.navigate=current_!=top_ || inGroup?skateboard::Action(Navigate):hosted_?skateboard::exitAction:skateboard::Action(0);
        {const auto& symbols=handheld::headerSymbols();frameModel_.indicators={{symbols[0],symbols[1],symbols[2],symbols[3],symbols[4]}};}
        skateboard::withShellStatus(frameModel_,shell_,shellAction_);
        auto tabsAre=[&](std::size_t count,const char* a,const char* b,const char* c="") {
            frameModel_.tabs={{{a,TabBase},{b,TabBase+1},{c,TabBase+2}}};frameModel_.tabCount=count;frameModel_.tab=tab;
            frameModel_.tabStyle=skateboard::TabStyle::Tabs;
        };
        // The lists carry buttons, not tabs: SORT steps through the orders, and on
        // the two searchable lists FIND opens the keyboard, or shows the search
        // in force and clears it.
        auto buttonsAre=[&](bool findable) {
            std::snprintf(sortText_.data(),sortText_.size(),"SORT: %s",sortName());
            if(searchBuf_[0])std::snprintf(findText_.data(),findText_.size(),"%.8s x",searchBuf_);
            if(nearbyLists_ && !historyPicker_) {
                // Five letters at most on each, so the row is drawn at the page's full size (the kit takes the one size
                // at which every button's word fits).
                std::snprintf(sortText_.data(),sortText_.size(),"SORT");
                if(searchBuf_[0])std::snprintf(findText_.data(),findText_.size(),"%.4sx",searchBuf_);
                frameModel_.tabs={{{"LISTS",ChooseList},{sortText_.data(),SortNext},{searchBuf_[0]?findText_.data():"FIND",Find},{"SHOW",Filter}}};
                frameModel_.tabCount=findable?4:2;frameModel_.tab=frameModel_.tabCount;
                frameModel_.tabStyle=skateboard::TabStyle::Buttons;
                return;
            }
            frameModel_.tabs={{{sortText_.data(),SortNext},{searchBuf_[0]?findText_.data():"FIND",Find}}};
            frameModel_.tabCount=findable?2:1;frameModel_.tab=findable && searchBuf_[0]?1:frameModel_.tabCount;
            frameModel_.tabStyle=skateboard::TabStyle::Buttons;
        };
        switch(current_) {
        case Networks: buttonsAre(true);break;
        case Clients: buttonsAre(false);break;
        case Probes: buttonsAre(false);break;
        case Devices: buttonsAre(true);break;
        case Network: if(measuredHistory_ && huntTab_)tabsAre(3,"INFO","SIGNAL","FIND");else if(measuredHistory_)tabsAre(2,"INFO","SIGNAL");else tabsAre(3,"INFO","CLIENTS","SIGNAL");break;
        case Device: if(huntable())tabsAre(3,"INFO","SIGNAL","FIND");else tabsAre(2,"INFO","SIGNAL");break;
        case Channels:
            if(measuredHistory_) {
                frameModel_.tabs[0]={"NETWORKS",ViewNetworks};
                frameModel_.tabCount=1;
                if(busy_)frameModel_.tabs[frameModel_.tabCount++]={"FRAMES/S",ViewFrames};
                frameModel_.tabs[frameModel_.tabCount++]={"WATERFALL",ViewWaterfall};
                frameModel_.tab=channelView_==ChannelView::Waterfall?frameModel_.tabCount-1:showingFrames()?1:0;
                frameModel_.tabStyle=skateboard::TabStyle::Tabs;
            } else tabsAre(2,"2.4 GHz","5 GHz");
            break;
        case Waterfall: if(measuredHistory_){tabsAre(2,"2.4 GHz","5 GHz");break;} [[fallthrough]];
        default: frameModel_.tabCount=0;frameModel_.tab=0;frameModel_.tabStyle=skateboard::TabStyle::Tabs;break;
        }
        const bool footer=current_==Capture;
        frameModel_.status={};
        if(historyPicker_ && current_==Devices && !devCount_)
            frameModel_.status[0]={skateboard::Glyph::None,deviceTotal()?"NO MATCHING DEVICES":"NO DEVICES HEARD",R::Muted};
        if(nearbyLists_ && current_==Clients && clients_ && !clientCount_)
            frameModel_.status[0]={skateboard::Glyph::None,"NO CLIENTS HEARD",R::Muted};
        if(nearbyLists_ && current_==Probes && probes_ && !probeCount_)
            frameModel_.status[0]={skateboard::Glyph::None,"NO PROBES HEARD",R::Muted};
        if(footer && capturing_)frameModel_.status[0]={skateboard::Glyph::Dot,captureText_[2].data(),R::Success};
        frameModel_.primary=footer?skateboard::ControlModel{capturing_?"STOP":"START",Record}:skateboard::ControlModel{nullptr,0};
        frameModel_.primaryGlyph=capturing_?skateboard::Glyph::Dot:skateboard::Glyph::Ring;
        frameModel_.primaryRole=capturing_?R::Danger:R::AccentHigh;
        buildRows();                 // Last: which rows are in view depends on the frame just set.
    }
    // The list's rows. Only the rows in view are built, each into one of a handful of
    // slots, however long the list is. A row's action is its slot.
    void buildRows() {
        using R=skateboard::Role;
        const skateboard::ControlModel hidden{"",0,skateboard::Availability::Hidden};
        const Kind k=kind();const uint8_t tab=tabs_[current_];
        const bool liveDevices=k==Kind::List && current_==Devices && devices_;
        const bool liveProbes=k==Kind::List && current_==Probes && probes_;
        const bool liveClients=k==Kind::List && current_==Clients && clients_;
        const bool feed=(k==Kind::List && current_==Networks) || liveDevices || liveProbes || liveClients;
        // Networks, devices and probes share one row: the name, a small line under it, and
        // at the right the signal as a figure and bars, both in the strength's colour. The rows
        // are the kit's dense ones: these lists run to hundreds on a drive.
        const int rowLines=(liveProbes || liveClients || current_==Networks || current_==Devices)?skateboard::denseListRows:1;
        rowCount_=k!=Kind::List?0:liveDevices?devCount_:liveProbes?probeCount_:liveClients?clientCount_:feed?netCount_:orderCount_;
        if(k==Kind::List) {
            int& offset=current_==top_?topOffset_:subOffset_;
            offset=std::max(0,std::min(offset,skateboard::listScrollLimit(contentSize(),rowCount_,false,rowLines)));
        }
        const int listOffset=k==Kind::List?scrollOffset():0;
        if(listOffset!=lastListOffset_){lastListOffset_=listOffset;listMovedAt_=nowMs_;}
        const bool listStill=nowMs_-listMovedAt_>=stillMs;
        const skateboard::ListWindow window=feed?skateboard::listWindow(contentSize(),rowCount_,listOffset,false,rowLines):skateboard::ListWindow{0,rowCount_};
        const auto* t=table();
        const bool narrow=size_.width<400;
        const bool sortedByFigure=(current_==Networks && tab==2) || (current_==Clients && tab==1) || (current_==Probes && tab==1) ||
                                  (current_==Devices && tab==2);
        for(std::size_t slot=0;slot<window.count && slot<rows_.size();++slot) {
            const std::size_t position=window.first+slot;
            const std::size_t i=liveDevices?devOrder_[position]:liveProbes?probeOrder_[position]:liveClients?clientOrder_[position]:feed?netOrder_[position]:order_[position];auto& text=rowText_[slot];
            auto id=static_cast<skateboard::ItemId>(position+1);
            const auto action=static_cast<skateboard::Action>(OpenBase+slot);
            auto dbm=[&](int8_t base){const int now=recon::signalNow(base,beat_,i);std::snprintf(text[2].data(),text[2].size(),"%ddBm",now);return now;};
            auto ago=[&](int8_t base){std::snprintf(text[1].data(),text[1].size(),"%us",since(base,i));};
            // Wide screens show two middle columns. Narrow ones have room for one,
            // so it shows whatever the list is sorted by.
            const auto row=[&](const char* label,const char* what,const char* figure,int now,R mark=R::Count,R whatRole=R::Muted) {
                const bool figureOnly=narrow && sortedByFigure;
                rows_[slot]={id,label,text[2].data(),action,skateboard::Availability::Available,mark,
                             figureOnly?figure:what,signalRole(now),figureOnly?R::Muted:whatRole,narrow?nullptr:figure,R::Muted};
            };
            // Turn the row just made into that shared form. `figure` is what text[2] already holds.
            const auto signalRow=[&](int signal,bool known=true) {
                auto& r=rows_[slot];
                r.detail=r.extra=nullptr;
                r.subtitle=rowSubtitles_[slot].data();
                r.signalBars=known?skateboard::lastSignalBars(signal):-1;
                r.signalRole=skateboard::lastSignalBarRole(signal,true);
                r.value=known?text[2].data():"--";
                if(!known)r.valueRole=R::Muted;
                r.smallerSecondary=true;r.elideTitle=true;
            };
            if(liveProbes) {
                // Who is asking, then under it the network asked for and how long ago. Who: the maker,
                // by the address's prefix, once the card has given its name, and until then the
                // prefix itself; a made-up address names no maker and reads RANDOM. A watched
                // probe names its watchlist entry before the network, as the other live lists
                // do, where the line has room for both.
                const auto& p=probeTable()->rows[i];id=p.id;
                const bool watched=p.watch && watchlist_;
                // No lookup while the list is moving: the card shares its bus with the screen.
                const char* maker=names_.name(vendor::key(p.address,p.random!=0),beat_,listStill);
                if(maker){std::snprintf(rowTitles_[slot].data(),rowTitles_[slot].size(),"%.27s",maker);maker=rowTitles_[slot].data();}
                else if(p.random)maker="RANDOM";
                else {std::snprintf(text[0].data(),text[0].size(),"%02X:%02X:%02X",p.address[0],p.address[1],p.address[2]);maker=text[0].data();}
                const char* const asked=shownName(p.name,"ANY NETWORK");
                const char* const entry=watched?watchlist_->label(p.watch):"";
                const bool entryFits=watched && int(std::strlen(entry))+2+int(std::strlen(asked))+probeAgoMost<=(narrow?probeLineNarrow:probeLineWide);
                std::snprintf(rowSubtitles_[slot].data(),rowSubtitles_[slot].size(),"%s%s%s  %u s AGO",
                              entryFits?entry:"",entryFits?"  ":"",asked,unsigned(p.lastSeconds));
                const R mark=!watched?R::Count:p.hit!=0?R::Danger:R::Warning;
                row(maker,nullptr,nullptr,p.signal,mark);
                std::snprintf(text[2].data(),text[2].size(),"%d dBm",p.signal);
                signalRow(p.signal);                       // A long maker's name is shortened to the row.
            } else if(liveClients) {
                // The device; the network it is on, by name if the scan lists it; how long ago.
                const auto& c=clientTable()->rows[i];id=c.id;
                const bool watched=c.watch && watchlist_;
                const recon::NetworkRow* const on=networkOf(c);
                // A made-up address names no maker: the small line says so.
                std::snprintf(rowSubtitles_[slot].data(),rowSubtitles_[slot].size(),"%s%.14s  %u s AGO",c.random && !watched?"RANDOM  ":"",
                              watched?watchlist_->label(c.watch):on?shownName(on->name,"HIDDEN"):c.name,unsigned(c.lastSeconds));
                const R mark=!watched?R::Count:c.hit!=0?R::Danger:R::Warning;
                // The maker's name leads once the card has given it; until then the address alone.
                shortAddress(text[0],c.address);
                // No lookup while the list is moving: the card shares its bus with the screen.
                const char* const maker=names_.name(vendor::key(c.address,c.random!=0),beat_,listStill);
                if(maker)std::snprintf(rowTitles_[slot].data(),rowTitles_[slot].size(),"%.14s %s",maker,text[0].data());
                row(maker?rowTitles_[slot].data():text[0].data(),nullptr,nullptr,c.signal,mark);
                std::snprintf(text[2].data(),text[2].size(),"%d dBm",c.signal);
                signalRow(c.signal);rows_[slot].elideTitle=maker!=nullptr;
            } else if(liveDevices) {
                const auto& d=deviceTable()->rows[i];id=d.id;
                const bool hasSignal=skateboard::core::bleSignalAvailable(d.signal);
                std::snprintf(text[2].data(),text[2].size(),"%d dBm",d.signal);
                const bool watched=d.watch && watchlist_;
                const R mark=!watched?R::Count:d.hit!=0?R::Danger:R::Warning;
                // A watched device names its watchlist entry; otherwise the kind of address. Then how long ago.
                const unsigned members=devGroupCount_[position];
                if(members>1) {
                    std::snprintf(rowSubtitles_[slot].data(),rowSubtitles_[slot].size(),"BLE %u ADDRESSES  %u s AGO",members,unsigned(devGroupNewest_[position]));
                    std::snprintf(groupText_[slot].data(),groupText_[slot].size(),"%s (%u)",skateboard::bleRowLabel(d.name,d.company,d.makerData),members);
                    row(groupText_[slot].data(),nullptr,nullptr,d.signal,mark);
                } else {
                    std::snprintf(rowSubtitles_[slot].data(),rowSubtitles_[slot].size(),"%s %s  %u s AGO",bluetoothWord(d),
                                  watched?watchlist_->label(d.watch):d.random?"RANDOM":"PUBLIC",unsigned(d.lastSeconds));
                    row(skateboard::bleRowLabel(d.name,d.company,d.makerData),nullptr,nullptr,d.signal,mark);
                }
                signalRow(d.signal,hasSignal);
            } else if(current_==Networks) {
                // Straight from the leased table: the name is read in place, the figures are the scanner's.
                const auto& n=t->rows[i];id=n.id;
                const bool watched=n.watch && watchlist_;
                // An alert entry is drawn as danger; a corroborating one as a warning, like an open network.
                const R mark=!watched?(isOpen(n)?R::Warning:R::Count):n.hit!=0?R::Danger:R::Warning;
                row(shownName(n.name,"HIDDEN"),nullptr,nullptr,n.signal,mark);
                auto& subtitle=rowSubtitles_[slot];
                std::snprintf(subtitle.data(),subtitle.size(),"%s  CH%u",
                              watched?watchlist_->label(n.watch):recon::securities[n.security%recon::securities.size()],
                              n.channel);
                std::snprintf(text[2].data(),text[2].size(),"%d dBm",n.signal);
                signalRow(n.signal);
            } else if(current_==Probes) {
                const auto& p=recon::probes[i];const int now=dbm(p.signal);ago(p.signal);
                row(shownName(p.asked,"ANY"),recon::clients[p.client].vendor,text[1].data(),now);
            } else if(current_==Devices) {
                const auto& d=recon::devices[i];const int now=recon::signalNow(d.signal,beat_,i);
                std::snprintf(text[2].data(),text[2].size(),"%d dBm",now);
                std::snprintf(rowSubtitles_[slot].data(),rowSubtitles_[slot].size(),"%s  %u s AGO",d.type,since(d.signal,i));
                row(shownName(d.name,"UNNAMED"),nullptr,nullptr,now);
                signalRow(now);
            } else {                                                  // Clients, on their own page or under one network.
                const auto& c=recon::clients[i];const int now=dbm(c.signal);ago(c.signal);
                shortAddress(text[0],c.address);
                row(text[0].data(),current_==Network?c.vendor:c.network<0?"NONE":shownName(recon::networks[c.network].name,"HIDDEN"),
                    text[1].data(),now,R::Count,c.network<0 && current_!=Network?R::Warning:R::Muted);
            }
        }
        listModel_={"",rows_.data(),rowCount_,static_cast<std::size_t>(listOffset/skateboard::listRowPitch(contentSize(),rowLines)),0,{{hidden,hidden}},listOffset,
                    feed?window.first:0,feed?window.count:0,rowLines};
    }

    skateboard::Size size_;skateboard::Input& input_;hal_wifi::Radio& wifi_;hal_ble::Radio& ble_;RecorderJob& recorder_;
    const recon::NetworkStore& networks_;recon::NetworkStore::SnapshotLease lease_;
    std::array<uint16_t,recon::networkCapacity> netOrder_{};std::size_t netCount_=0;
    OrderKey orderKey_{};uint32_t netOrders_=0,searchRevision_=0,netId_=1,pinned_=0;
    recon::NetworkPins* pins_=nullptr;bool opened_=true;
    const recon::DeviceStore* devices_=nullptr;recon::DevicePins* devicePins_=nullptr;recon::DeviceStore::SnapshotLease deviceLease_;
    std::array<uint16_t,recon::deviceCapacity> devOrder_{};std::size_t devCount_=0;
    std::array<uint16_t,recon::deviceCapacity> devGroupCount_{},devGroupNewest_{};
    std::array<char,24> groupLabel_{};uint32_t groupRevision_=0;
    std::array<std::array<char,24>,maxRows> groupText_{};
    DeviceKey deviceKey_{};uint32_t devId_=0,devicePinned_=0;
    const recon::DeviceStore* probes_=nullptr;recon::DeviceStore::SnapshotLease probeLease_;
    std::array<uint16_t,recon::deviceCapacity> probeOrder_{};std::size_t probeCount_=0;
    uint32_t probeGeneration_=0,probeId_=0;uint8_t probeSort_=0;bool probeOrdered_=false;
    const recon::DeviceStore* clients_=nullptr;recon::DeviceStore::SnapshotLease clientLease_;
    std::array<uint16_t,recon::deviceCapacity> clientOrder_{};std::size_t clientCount_=0;
    uint32_t clientGeneration_=0,clientId_=0;uint8_t clientSort_=0;bool clientOrdered_=false,clientFooter_=false;
    skateboard::ScrollInput scrollInput_;ListRest rest_;
    Page top_=Networks,current_=Networks,clientFrom_=Clients;
    std::array<uint8_t,PageCount> tabs_{};
    std::size_t net_=0,client_=0,probe_=0,device_=0,rowCount_=0,fieldCount_=0,orderCount_=0;
    int topOffset_=0,subOffset_=0,pending_=0;uint32_t pendingGeneration_=0,beat_=0;
    bool valid_=false,hosted_=false,huntTab_=false,nearbyLists_=false,scanning_=false,surveying_=false,bleScanning_=false;
    const recon::Watchlist* watchlist_=nullptr;
    uint32_t networkSnapshotAt_=0;
    uint32_t waterfallGeneration_=0;
    uint32_t nowMs_=0,deviceObservedAt_=0;
    bool historyPicker_=false,measuredHistory_=false,traceDevice_=false;uint32_t traceId_=0,traceGeneration_=0;std::size_t traceCount_=0;
    std::array<skateboard::LineSample,historyLength> trace_{};
    skateboard::StatusItem shell_{};skateboard::Action shellAction_=0;
    WifiFilterValues wifiFilter_{};BleFilterValues bleFilter_{};
    std::array<uint8_t,maxRows> order_{};
    std::array<std::array<char,48>,maxRows> rowSubtitles_{};
    std::array<std::array<char,28>,maxRows> rowTitles_{};
    vendor::Names<> names_;
    // A PROBES row's small line, in characters: what fits beside the signal on a narrow screen
    // and on a wide one (the text kept for it), and the longest "  65535 s AGO" at its end.
    // The desk test holds these against the kit's row.
    static constexpr int probeLineNarrow=28,probeLineWide=47,probeAgoMost=13;
    Busy busy_=nullptr;void* busyContext_=nullptr;ChannelView channelView_=ChannelView::Networks;std::array<char,44> busyText_{};
    static constexpr int32_t framesScale=200;                    // The bars' top; a busier channel fills its bar and the line under says how busy.
    static constexpr uint32_t stillMs=800;int lastListOffset_=0;uint32_t listMovedAt_=0;
    std::array<std::array<std::array<char,12>,3>,maxRows> rowText_{};
    std::array<std::array<char,20>,24> fieldText_{};
    std::array<char,12> title_{},shownText_{},minimumText_{};
    std::array<std::array<char,16>,6> captureText_{};  // Ten digits, a space, LOST and the terminator.
    CaptureRead captureRead_=nullptr;CaptureSwitch captureSwitch_=nullptr;void* captureContext_=nullptr;
    std::array<skateboard::ListRow,maxRows> rows_{};
    std::array<skateboard::DetailField,24> fields_{};
    std::array<skateboard::SettingItem,4> items_{};
    std::array<skateboard::ChartSample,surveyHighChannels.size()> samples_{};
    std::array<uint8_t,waterfallRows*13> bins_{};
    std::array<uint8_t,waterfallRows*recon::lowChannels.size()> lowWaterfall_{};
    std::array<uint8_t,waterfallRows*surveyHighChannels.size()> highWaterfall_{};
    std::array<uint32_t,waterfallRows> waterfallAt_{},waterfallAge_{};
    skateboard::DragScroll channelDrag_;
    int panAnchor_=0;bool panMoving_=false;
    std::size_t waterfallCount_=0;
    uint8_t instrumentBand_=0,selectedLow_=6,selectedHigh_=36;
    std::array<skateboard::LineSample,historyLength> line_{};
    std::array<skateboard::MetricCard,6> cards_{};
    skateboard::ListModel listModel_{};skateboard::DetailModel detailModel_{};skateboard::SettingsListModel settingsModel_{};
    skateboard::ChartModel chartModel_{};skateboard::WaterfallModel waterfallModel_{};
    skateboard::LineHistoryModel historyModel_{};skateboard::DashboardModel captureModel_{};skateboard::FrameModel frameModel_{};
    skateboard::ListScreen list_;skateboard::DetailScreen detail_;skateboard::SettingsListScreen settings_;
    ChannelAnalyzer channelAnalyzer_{chartModel_};
    ChannelWaterfall channelWaterfall_{waterfallModel_};
    skateboard::BarChartScreen chart_;skateboard::WaterfallScreen waterfall_;
    skateboard::LineHistoryScreen history_;skateboard::DashboardScreen capture_;
    char searchBuf_[searchCap]={};bool searchShift_=false;
    std::array<char,16> sortText_{};std::array<char,12> findText_{};
    skateboard::KeyboardModel keyboardModel_{};skateboard::KeyboardScreen keyboard_;
    PageScreen page_;skateboard::FrameScreen frame_;
    skateboard::Theme theme_=skateboard::sized(skateboard::slick,size_);
};
}
