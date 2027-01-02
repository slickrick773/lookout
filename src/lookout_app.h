#pragma once
// Lookout is free software under the GNU General Public License, version 3, with an additional permission
// under section 7 for Espressif's compiled libraries. The terms are in LICENSE and README.md.
#include <bitset>
#include "board_names.h"
#include "banner.h"
#include "alert_family.h"
#include "connections_app.h"
#include "device_tracker.h"
#include "upload_settings_app.h"
#include "node_update_app.h"
#include "board_update_app.h"
#include "pairing_app.h"
#include "crew_app.h"
#include "glossary_app.h"
#include "spectrum_app.h"
#include "alerts_app.h"
#include "drive_app.h"
#include "files_app.h"
#include "handheld_sections.h"
#include "lookout_marks.h"
#include "mapped_bar.h"
#include "own_bar.h"
#include "recon_app.h"
#include "air_alerts.h"
#include "told_alerts.h"
#include "told_things.h"
#include "settings_app.h"
#include "status_app.h"
#include "skateboard/frame.h"
#include "skateboard/instruments.h"
#include "skateboard/navbar.h"
#include "skateboard/overview.h"
#include "skateboard/runtime.h"
#include <algorithm>
#include <array>
#include <cstdio>
namespace lookout {
// Lookout's shell: a landing page, four destinations along the bottom of
// every page, a menu behind the button at the top left, and the four sections,
// each a separate application running inside this one.
//
//   HOME      how things stand: clear, or the worst alert near and its level; three counts; the latest matches
//   ALERTS    what matched, and the hunt meter
//   NEARBY    what is near, in one place: the networks or the devices, a button to switch between
//             them, and SORT, FIND and FILTER beside it
//   DRIVE     see, start or stop a wardrive, mark a place, or review its files
//   menu      STATUS, SETTINGS, FILES (what is on the card), PROBES (who is asking for networks),
//             and the instruments: CHANNELS, WATERFALL, HISTORY
//
// Everything shown comes from the tables it is handed (Feeds) and from what the
// board reports (power). It has no data of its own and shows none that was not
// measured. A match banner opens its alert detail. A node join banner dismisses on contact.
//
// This class draws only the landing page, the bar and the two tile pages. It passes painting,
// input and actions to whichever section is open and closes it when it sends
// skateboard::exitAction. They share this application's Input.
struct LookoutFeeds {
    const recon::NetworkStore* networks=nullptr;recon::NetworkPins* networkPins=nullptr;
    const recon::DeviceStore* devices=nullptr;recon::DevicePins* devicePins=nullptr;
    const recon::Watchlist* watchlist=nullptr;
    const recon::DeviceStore* probes=nullptr;    // Wi-Fi devices heard asking for networks.
    // The family (alert_family.h) of each watchlist entry, by its number less one. None: every
    // entry is told.
    const uint8_t* families=nullptr;std::size_t familyCount=0;
    const recon::DeviceStore* clients=nullptr;   // Wi-Fi devices heard exchanging data with a network.
    // What each entry's maker makes (alert_family.h's kindWord), by its number less one, as
    // many as familyCount. None: an alert's row does not say.
    const uint8_t* kinds=nullptr;
    const DroneFacts* drones=nullptr;const TagPlaces* tagPlaces=nullptr;      // For an alert's page (alerts_app.h).
    met::Ask metBefore=nullptr;              // On how many earlier drives a thing was told (met_before.h), for the same page.
    const airalert::Findings* air=nullptr;   // The handheld's own air events (air_alerts.h), told apart from the tables.
    // What the Bluetooth table is given for onStaying(): asked by the pages for a row that is on the holder's own list, which the
    // table no longer asks it of. In the loop's task.
    bool(*cameAlong)(void*,const recon::DeviceRow&)=nullptr;
};
class LookoutApp final : public skateboard::Application {
public:
    enum Page : uint8_t {Home=1,Nearby,Menu};
    enum Child : uint8_t {None=0,Recon,Settings,Alerts,Status,Files,Connections,Drive,Uploads,NodeUpdate,Crew,Glossary,Spectrum,BoardUpdate,Pairing};
    enum : skateboard::Action {Navigate=1,OpenMenu=2,WifiBase=50,BleBase=58,MenuBase=70,DismissAlert=0xFFFFFFE1u,
                               BarHome=0xFFFFFFD1u,BarAlerts,BarNearby,BarDrive,OldHighHistory,OpenNodes,OpenFiles,OpenStatus,OpenGps,HomeMatch,HomeSecondMatch,DismissNodeJoins,OpenChecks,OpenNoticeMatch,OpenCrew,
                               HomePoi=0xFFFFFFC1u,HomeDrive,HomeAck,DismissMapped};
    static_assert(OpenCrew<DismissAlert && DismissMapped<BarHome);      // No two the same.
    // The bar under the header clears itself: an alert after ten seconds, anything else after
    // four. What it said stays on HOME and in ALERTS; the next notice waiting then shows.
    static constexpr uint32_t alertBarMs=10000,noteBarMs=4000;
    static constexpr uint32_t holdMs=600;                // How long a press on the alert bar must last to open what it offers.
    static constexpr uint32_t nameTapGapMs=1200;         // Between two of the six taps on the name.
    static constexpr std::size_t wifiPages=8,blePages=3,places=4;
    static constexpr ReconApp::Page wifiPage[wifiPages]={ReconApp::Networks,ReconApp::Probes,ReconApp::Channels,ReconApp::Waterfall,
                                                         ReconApp::Networks,ReconApp::WifiFilter,ReconApp::Clients,ReconApp::Capture};   // Slot 4 was RADAR.
    static constexpr ReconApp::Page blePage[blePages]={ReconApp::Devices,ReconApp::BleFilter,ReconApp::History};
    using Feeds=LookoutFeeds;
    using Notices=skateboard::NoticeQueue<8>;
    // What the board knows about itself, for the header and STATUS: set it whenever it changes.
    // `battery` is a percentage or -1 for no reading; `card` is 1 mounted, 0 not, -1 not known;
    // `fix` is 1 with a position fix, otherwise 0, and the position symbol is then grey.
    struct Power {
        int8_t battery=-1;bool charging=false,external=false;int8_t card=-1;int8_t fix=0;
        uint16_t memoryFreeKb=0;uint32_t wifiPasses=0,blePasses=0;       // Internal memory free; scan passes finished.
        // Since start, across every source: sightings that reached a row or the log, sightings
        // that found no room, passes whose account did not balance, and the source that has
        // dropped most ("" when nothing has been dropped).
        uint32_t saved=0,dropped=0,unbalanced=0;const char* worstSource="";
        // The GPS: whether one has been heard at all, and the satellites used in the fix and in view.
        bool gps=false;uint8_t satellites=0,inView=0;
        uint8_t bridge=0;        // The phone bridge: 0 off, 1 waiting for a phone, 2 a phone connected, 3 streaming to it.
        // Radio nodes: whether this board is leaving the Wi-Fi sweep to them, and how many are reporting now.
        bool nodesOn=false;uint8_t nodes=0;
        bool managerNear=false;  // Another board has been heard managing nodes lately (src/manager_near.h): this board's having none is then no fault.
        NodeScanState nodeScan=NodeScanState::Unknown; // Successful sweep progress, not Hello liveness.
        bool nodesMissing=false,wifiFailed=false,bleFailed=false;
        // A board with no Wi-Fi scan of its own, holding no node: there is then no scan to be starting, failed or
        // stalled, and STATUS and Home say NO NODES. Never set by a handheld, which sweeps for itself. `nodes`
        // on such a board counts every board reporting, a handheld among them: with this set none of them is a
        // radio node, and with NODES on that is the nodes' wait, a warning, as a handheld's NODES on with none.
        bool wifiNone=false;
        // Such a board scanning for itself while it holds no node: 2.4 GHz alone. No node is then no fault, unless one was lost.
        bool wifiOwn=false;
        bool gpsDated=false;double latitude=0,longitude=0;
        bool cardError=false; // Confirmed storage failure, separate from absence/unknown.
    };
    static constexpr int lowBattery=15;

    LookoutApp(skateboard::Input& input,skateboard::Size size,Feeds feeds)
        : size_(size),input_(input),feeds_(feeds),recorder_(noWifi_),
          recon_(input,skateboard::navBarContent(size),noWifi_,noBle_,recorder_,feeds.networks?*feeds.networks:noNetworks_,feeds.networkPins,feeds.devices?feeds.devices:&emptyDevices_,feeds.devicePins,feeds.probes?feeds.probes:&emptyDevices_),
          settings_(input,skateboard::navBarContent(size)),alerts_(input,skateboard::navBarContent(size)),status_(input,skateboard::navBarContent(size)),
          files_(input,skateboard::navBarContent(size)),
          connections_(input,skateboard::navBarContent(size)),drive_(input,skateboard::navBarContent(size)),uploads_(input,skateboard::navBarContent(size)),nodeUpdate_(input,skateboard::navBarContent(size)),crew_(input,skateboard::navBarContent(size)),glossary_(input,skateboard::navBarContent(size)),spectrum_(input,skateboard::navBarContent(size)),
          sectionMenu_(sectionMenuModel_),overview_(overviewModel_),page_(*this),frame_(frameModel_,page_),shown_(*this),nav_(navModel_,shown_),banner_(bannerModel_,nav_) {
        symbols(power_);                                         // Nothing is known yet: the header says so until the board reports.
        if(feeds.watchlist)recon_.watchlist(feeds.watchlist);
        recon_.clients(feeds.clients?feeds.clients:&noClients_);   // Never the fixture clients: an empty table when nothing listens.
        recon_.measuredHistory(true);recon_.huntTab(true);recon_.nearbyLists(true);alerts_.live(nullptr,0);alerts_.facts(feeds.drones,feeds.tagPlaces);alerts_.metBefore(feeds.metBefore);
        recon_.hosted(true);settings_.hosted(true);alerts_.hosted(true);status_.hosted(true);files_.hosted(true);drive_.hosted(true);uploads_.hosted(true);uploads_.networks(feeds.networks);nodeUpdate_.hosted(true);crew_.hosted(true);glossary_.hosted(true);
        drive_.networkSource([](const void* recon,uint8_t channel){return static_cast<const ReconApp*>(recon)->networksOn(channel);},&recon_);
        status_.board(boardNow(),nowMs_);
        settings_.screen(size);files_.screen(size);glossary_.screen(size);              // Text is sized for the whole screen, bar included.
        rebuild();
        valid_=recon_.valid() && settings_.valid() && alerts_.valid() && status_.valid() && files_.valid() && drive_.valid() && uploads_.valid() && nodeUpdate_.valid() && crew_.valid() && glossary_.valid() && pagesValid();
    }
    LookoutApp(const LookoutApp&)=delete;
    LookoutApp& operator=(const LookoutApp&)=delete;

    void power(Power now) {power(now,nowMs_);}
    // The Wi-Fi scan, as each pass ends: when, on the board clock, and the one channel the scan
    // is set to stay on (zero: it sweeps them all). For STATUS and the no-nodes warning.
    void wifiPass(uint32_t atMs,uint8_t fixedChannel) {wifiChannel_=fixedChannel;status_.wifiPass(atMs,fixedChannel);}
    // The live radio nodes, for Fleet: what each reported and what was asked of it.
    void nodeDiagnostics(const NodeDiagnostics* list,std::size_t count) {
        uint16_t builds[NodeUpdateApp::mostLive];std::size_t nodes=0;                      // NODE UPDATE sets their builds beside the card's image.
        for(std::size_t i=0;i<count && nodes<NodeUpdateApp::mostLive;++i)if(!list[i].handheld)builds[nodes++]=list[i].build;
        nodeUpdate_.live(builds,nodes);
        connections_.diagnostics(list,count,nowMs_);        // After: it may put rows of its own, of nodes that have gone, in the same place.
    }
    // What the card holds that no flasher wrote (card_holds.h), for ABOUT and NODE UPDATE.
    void cardHolds(const cardholds::Holds& now) {settings_.cardHolds(now);nodeUpdate_.card(now);}
    // The way driven as the board draws it (drive_way.h), for DRIVE's live page. None: that page is as it was.
    void driveWay(DriveWay* way) {drive_.way(way);driveWay_=way;}
    // The same on a handheld: a page beside the channels, one tap apart, while the board says there is a map to draw
    // (DriveApp::choice). Said whenever it changes: a card put in or taken out.
    void driveMap(DriveWay* way) {driveWay(way);drive_.choice(way!=nullptr);drive_.overText(theme().textScale);rebuild();}
    void driveMapThere(bool there) {
        if(!drive_.mapThere(there))return;
        if(child_==Drive){input_.reset();drive_.refreshChannels(nowMs_);driveMoved_=true;}   // Another page is there: a touch begun on the last one is let go.
        rebuild();
    }
    // The card has a map, or readers on it to tell of, and the board no memory for them now: DRIVE says the one, SETTINGS the other.
    void driveMapNoRoom(bool none) {if(drive_.mapNoRoom(none) && child_==Drive)driveMoved_=true;}
    void mappedReadersNoRoom(bool none) {settings_.mappedNoRoom(none);}
    // The map for a saved drive's TRACK page, from the squares DRIVE's way is drawn from. Only one of the two has them at a
    // time (stepTrack()). Say so again when the squares are another card's. No squares: at once, nothing points into them after it.
    // `cameras`: the list DRIVE's way is marked from, or none. It goes with the squares, so its room is one page's at a time too.
    void trackMap(manager::MapTrail* drawing,manager::Squares* squares,manager::MappedCameras* cameras=nullptr) {
        trackDrawing_=drawing;trackSquares_=squares;trackCameras_=squares?cameras:nullptr;
        if(trackOn_){trackOn_=false;files_.trackMap(nullptr,nullptr);filesMoved_=true;}
        if(drawing)drawing->cameras(trackCameras_);
    }
    bool trackMapShown() const {return child_==Files && trackOn_;}
    // A saved drive's page is open and its files are not read through: what memory there is to spare is for that.
    bool driveReading() const {return child_==Files && files_.wantsDrive()>=0 && !files_.driveRead();}
    int homeScale() const {return homeScale_;}       // The text scale Home is painted at: the theme's, or larger on a large screen.
    static constexpr uint32_t noNodesWarnMs=30000;   // Design policy, not measured: how long NODES may be on with none live before it is said.
    // Board observations use the board clock even when UI ticks wait for touch/redraw.
    void power(Power now,uint32_t observedAtMs) {
        nowMs_=observedAtMs;
        // A node newly held has the stall's time to say something, if none was held for longer than that: one
        // that comes and goes faster would otherwise never be told as stalled.
        if(now.wifiNone && !power_.wifiNone)wifiNoneAt_=nowMs_;
        if(now.wifiPasses!=power_.wifiPasses || (power_.wifiNone && !now.wifiNone && uint32_t(nowMs_-wifiNoneAt_)>StatusApp::stallMs))wifiAt_=nowMs_;
        if(now.blePasses!=power_.blePasses)bleAt_=nowMs_;
        // So is a node.
        if(now.nodesOn && now.nodes>power_.nodes)notices_.post("NODE","JOINED",skateboard::Role::Success);
        else if(now.nodesOn && now.nodes<power_.nodes)notices_.post("NODE",now.nodes?"ONE LOST":"ALL LOST",skateboard::Role::Warning,OpenNodes);
        // A phone coming and going is told once each way.
        // NODES on and nobody reporting: say so once, after a node has had time to arrive. With
        // the switch on this board hears one Wi-Fi channel only, so nothing covers the others.
        if(now.nodesOn && !now.nodes && !now.managerNear) {   // With another board dealing the nodes, none here is as it should be.
            if(!noNodesTimed_){noNodesTimed_=true;noNodesTold_=false;noNodesSince_=nowMs_;}
            else if(!noNodesTold_ && uint32_t(nowMs_-noNodesSince_)>=noNodesWarnMs) {
                noNodesTold_=true;
                if(wifiChannel_)std::snprintf(noNodesText_,sizeof noNodesText_,"WIFI CH %u ONLY",static_cast<unsigned>(wifiChannel_));
                else std::snprintf(noNodesText_,sizeof noNodesText_,now.wifiOwn?"2.4 GHZ WIFI ONLY":"NONE REPORTING");
                notices_.post("NO NODES",noNodesText_,skateboard::Role::Warning,OpenNodes);
            }
        } else noNodesTimed_=false;
        if(now.bridge>=2 && power_.bridge<2)notices_.post("PHONE","CONNECTED",skateboard::Role::Success);
        else if(now.bridge<2 && power_.bridge>=2)notices_.post("PHONE",now.bridge?"GONE, WAITING":"BRIDGE OFF",skateboard::Role::Warning);
        const bool changed=now.nodes!=power_.nodes || now.nodesOn!=power_.nodesOn || now.nodeScan!=power_.nodeScan || now.nodesMissing!=power_.nodesMissing || now.managerNear!=power_.managerNear || now.bridge!=power_.bridge || now.battery!=power_.battery || now.charging!=power_.charging || now.external!=power_.external || now.card!=power_.card || now.cardError!=power_.cardError || now.fix!=power_.fix ||
                           now.gps!=power_.gps || now.satellites!=power_.satellites || now.inView!=power_.inView;
        power_=now;
        alerts_.here(now.fix==1 && now.gps,now.latitude,now.longitude);
        if(!now.nodesMissing || !now.nodesOn || !now.nodes)connectionAcceptPending_=false;
        status_.board(boardNow(),nowMs_);                               // The figures are on STATUS, where there is room for them.
        if(!changed)return;
        symbols(now);headerMoved_=true;
        drive_.refreshHeader();
        rebuild();
    }
    bool valid() const {return valid_;}
    Page page() const {return current_;}
#ifdef LOOKOUT_ALERT_TIMING_BENCH
    bool timingTargetShown(uint32_t key) const {
        if(!key)return false;
        if(bannerModel_.visible && !mappedShown() && inFront().tag==key)return true;
        return !child_ && current_==Home && topCount_ &&
               (alerts_.sameLine(top_[0].key,key) || alerts_.sameLine(secondaryKey_,key));
    }
#endif
    Child child() const {return child_;}
    bool alertShowing() const {return !notices_.empty() || own_.up();}
    bool bannerShown() const {return bannerModel_.visible;}      // Whether the bar under the header is drawn now.
    const char* bannerSays() const {return bannerModel_.visible?bannerModel_.message:"";}   // Its second line, for the desk.
    const char* bannerTitle() const {return bannerModel_.visible?bannerModel_.title:"";}
    const Notices& notices() const {return notices_;}
    // What has the bar, or has it once a mapped reader's is gone: the first in the line, or with none there one of the holder's
    // own (own_bar.h). Nothing: a notice with no title. What is on his list is HIGH in words and colour, also where it has the
    // place of a MED in the line.
    skateboard::Notice inFront() const {
        skateboard::Notice n;
        if(ownShown())n=ownNotice();
        else if(!notices_.empty())n=notices_.front();
        if(n.role==skateboard::Role::Warning && n.act==OpenNoticeMatch && !std::strcmp(n.title,skateboard::core::OwnWatch::label))
            n=notice(n.title,"HIGH ALERT",skateboard::Role::Danger,n.tag);
        return n;
    }
    // What the firmware acts on, chosen in SETTINGS.
    uint8_t brightness() const {return settings_.brightness();}
    bool portrait() const {return settings_.portrait();}
    uint32_t dimAfterMs() const {return settings_.dimAfterMs();}
    uint64_t vendorKey() const {
        return child_==Recon?recon_.vendorKey():child_==Alerts?alerts_.vendorKey():0;
    }
    void vendorResult(const vendor::Result& result) {
        if(result.key!=vendorKey())return;
        recon_.vendorResult(result);alerts_.vendorResult(result);vendorMoved_=!(child_==Alerts && alerts_.radarOpen());   // RADAR takes a maker's name at its next count.
    }
    const ReconApp& recon() const {return recon_;}
    // A capture file of raw frames (recon_app.h): what it is doing, and the call that starts or stops it.
    void captureSource(ReconApp::CaptureRead read,ReconApp::CaptureSwitch turn,void* context){recon_.captureSource(read,turn,context);rebuild();}
    // How busy each channel is, for CHANNELS (recon_app.h).
    void channelSource(ReconApp::Busy source,void* context) {recon_.channelSource(source,context);}
    const SettingsApp& settings() const {return settings_;}
    const Power& powerNow() const {return power_;}
    const AlertsApp& alerts() const {return alerts_;}
    AlertsApp& alerts() {return alerts_;}
    uint32_t acceptNodesRequests() const {return status_.acceptNodesRequests()+connectionAccepts_;}
    NodeDiagnostics* fleetRosterBuffer(){return connections_.rosterBuffer();}
    NodeChannels& fleetChannelSnapshot(){return connections_.channelSnapshot();}
    const ConnectionsApp& connections() const{return connections_;}
    // Which nodes go and come, for NODES (node_comings.h), in room of the board's own. Null: not followed, and the page is as it was.
    void followNodes(NodeComings* room,bool every=false) {connections_.follow(room,every);}
    UploadSettingsApp& uploadSettings(){return uploads_;}
    const NodeUpdateApp& nodeUpdate() const {return nodeUpdate_;}
    const CrewApp& crew() const {return crew_;}
    const GlossaryApp& glossary() const {return glossary_;}
    // What the node update is doing, for its page.
    void nodeUpdateView(const NodeUpdateApp::View& now) {nodeUpdate_.view(now);}
    // NODE UPDATE from anywhere: the board has restarted to update its nodes.
    void showNodeUpdate() {leave();current_=Menu;nodeUpdate_.open();child_=NodeUpdate;}
    // Whether that page is the one showing. A board that restarted to update does nothing else,
    // so its firmware brings the page back when another is opened: the others would look like
    // Lookout with nothing heard.
    bool onNodeUpdate() const {return current_==Menu && child_==NodeUpdate;}
    // Held there: nothing that leads away is taken, so no other page is half drawn before the
    // firmware brings this one back. STOP is the page's own and still counted.
    void holdNodeUpdate(bool held) {nodeUpdateHeld_=held;}
    // BOARD UPDATE (board_update_app.h): a board that takes a new image of its own firmware gives the page,
    // and SETTINGS then has its row beside NODE UPDATE. A handheld gives none: no row, and nothing opens it.
    // Shown, known to be showing and held as NODE UPDATE is.
    void boardUpdate(BoardUpdateApp* page) {if(child_==BoardUpdate)leave();boardUpdate_=page;if(page)page->hosted(true);settings_.boardUpdate(page!=nullptr);rebuild();}
    BoardUpdateApp* boardUpdate() {return boardUpdate_;}
    // PAIRING (pairing_app.h), given the same way by a board whose node link can be locked. `pairingState` each time it may have changed.
    void pairing(PairingApp* page) {if(child_==Pairing)leave();pairing_=page;if(page)page->hosted(true);settings_.pairing(page?PairingApp::word(page->view().state):nullptr,false);rebuild();}
    PairingApp* pairing() {return pairing_;}
    // `notPaired`: this board has no key and paired boards are near, or (the 4.3" board) a handheld near it has none
    // (PairingDesk). Home says so, NODES on a handheld too, and it is told once a start.
    void pairingState(pairing::State state,bool notPaired=false) {
        if(!pairing_)return;
        settings_.pairing(PairingApp::word(state),state==pairing::State::Locked);
        const bool offered=pairing_->offered();
        if(offered && !setUpOffered_ && child_!=Pairing)notices_.post("PAIRED","TAP TO SET UP",skateboard::Role::Success,SettingsApp::OpenPairing);
        setUpOffered_=offered;
        if(notPaired==notPaired_)return;
        notPaired_=notPaired;
        rebuild();
    }
    bool notPaired() const {return notPaired_;}
    void showBoardUpdate() {if(!boardUpdate_)return;leave();current_=Menu;boardUpdate_->open();child_=BoardUpdate;}
    bool onBoardUpdate() const {return current_==Menu && child_==BoardUpdate;}
    void holdBoardUpdate(bool held) {boardUpdateHeld_=held;}
    // FILES > UPLOAD the same way, for a board that stays up while it sends a drive (the 4.3" board): its
    // node link is put aside meanwhile, so nothing that leads away is taken until the run is over. CANCEL
    // is the page's own.
    bool onUploads() const {return child_==Files && files_.page()==FilesApp::Upload;}
    void holdUploads(bool held) {uploadsHeld_=held;}
    bool wantsUltra() const{return child_==Connections && connections_.ultraWanted();}
    void ultraStatus(ConnectionsApp::UltraStatus status){connections_.ultraStatus(status);}
    const StatusApp& status() const {return status_;}
    // The firmware reads what FILES asks for and hands it the card's list.
    FilesApp& files() {return files_;}
    // The card's list, for FILES. Through here, so that the page is drawn again when it arrives.
    void filesList(const FilesApp::Entry* entries,std::size_t count,std::size_t total,uint32_t totalKilobytes,bool card,bool readError=false) {
        files_.list(entries,count,total,totalKilobytes,card,readError);filesMoved_=true;
    }
    void filesUploads(const FilesApp::Uploads& now) {files_.uploads(now);filesMoved_=true;uploadRow();}
    // The drive FILES wants the figures of, or -1 when its page is not the one showing.
    int driveWanted() const {return child_==Files?files_.wantsDrive():-1;}
    void filesDrive(const FilesApp::DriveFacts& facts) {
        files_.markWords({feeds_.watchlist,feeds_.kinds,feeds_.familyCount,[](const void* app,uint16_t watch) {return static_cast<const LookoutApp*>(app)->familyOn(watch);},this});
        files_.driveFacts(facts);filesMoved_=true;
    }
    const DriveApp& drive() const {return drive_;}
    void driveReport(const DriveReport& next) {
        const auto previous=drive_.live().stage;
        const auto previousCard=drive_.live().card;
        settings_.drivingNow(next.paceAuto);
        if(!drive_.report(next,child_==Drive))return;
        if(drive_.inputChanged())input_.reset();
        if(drive_.live().stage==DriveReport::Writing)files_.dueChanged();      // One more to send, once it is over.
        if(previous!=drive_.live().stage || previousCard!=drive_.live().card){rebuild();driveMoved_=true;}
        else if(child_==Drive)driveMoved_=true;
    }
    void markResult(DriveApp::Mark result) {
        if(!drive_.markResult(result))return;
        if(child_==Drive)driveMoved_=true;
        else if(result==DriveApp::Mark::Logged)notices_.post("POI","SAVED",skateboard::Role::Success);
        else if(result==DriveApp::Mark::Failed)notices_.post("POI","NOT SAVED",skateboard::Role::Danger);
        rebuild();
    }
    void disableDrive(bool sending) {drive_.disable(sending);}
    // For CHARGE MODE, held on BOOT: the drive is ended as STOP ends it, and the bar says what
    // happens next.
    void stopDrive() {drive_.stop();rebuild();}
    // A manager asks this board to record or to stop (the node link's Drive frame): as REC and STOP here do
    // it, with no question asked. False if there was nothing to do, or a recording cannot start now.
    bool driveAsked(bool record) {
        if(record?!drive_.startDrive(false):!drive_.requested())return false;
        if(!record)drive_.stop();
        rebuild();driveMoved_=true;
        return true;
    }
    // On a board whose DRIVE asks another to record: what that board says it is doing (DriveApp::followed).
    void driveFollows(bool recording) {if(drive_.followed(recording)){rebuild();driveMoved_=true;}}
    // On such a board that writes files of its own beside that recording: the recording has ended and the page
    // waits to be told what the board's files came to (DriveApp::finishing), by a finished driveReport.
    void driveFinishing() {if(drive_.finishing()){rebuild();driveMoved_=true;}}
    // A board with nothing to send a drive over: its finished drive's page offers no SEND.
    // `stays`: the board stays up while it sends, and the question before it says what that costs instead.
    void driveSends(bool on,bool stays=false) {drive_.sends(on);drive_.sendStays(stays);rebuild();}
    // The 4.3" board, which is there to manage: what does nothing on it is not offered (SettingsApp, ConnectionsApp).
    void managerBoard() {manager_=true;settings_.manages(true);connections_.manages(true);alerts_.manages(true);rebuild();}
    // --- A manager's alerts, both ways (src/told_alerts.h; Skateboard's Alerts frame).
    // On a board that manages nodes: called for each alert as this board comes to it, the list's or the
    // air's, whatever TELL ME lets it say aloud here, to be said on to the handhelds beside it.
    using ToldOn=void(*)(void* context,const skateboard::core::nodelink::Alert& alert);
    void onTold(ToldOn call,void* context) {toldOn_=call;toldContext_=context;}
    // Each device joined to a network that is on the holder's own list, as it is raised (told_things.h), for the card's log:
    // its row as a table of a list's would have it, marked and numbered. In the loop's task; the other tables call their own.
    using OwnClient=void(*)(void* context,const recon::DeviceRow& row,uint16_t which);
    void onOwnClient(OwnClient call,void* context) {ownClient_=call;ownClientContext_=context;}
    // This board's sum of its list, for the frame. A listener whose own differs cannot name an entry by its number.
    uint16_t listSum() {if(!listSum_ && feeds_.watchlist)listSum_=told::listSum(*feeds_.watchlist);return listSum_;}
    // This board's word for one of those: its own label for the entry when the two lists have the same sum,
    // the air's word for what the air told, or that it cannot name it.
    const char* toldLabel(const skateboard::core::nodelink::Alert& in,uint16_t list) {
        namespace link=skateboard::core::nodelink;
        if(in.marks&link::AlertOffList){const char* word=told::airWord(in.entry);return word?word:told::unnamedWord;}
        const uint16_t watch=toldEntry(in,list);
        return watch?feeds_.watchlist->label(watch):told::unnamedWord;
    }
    // Or on that board, of an alert a handheld heard on another channel (told::handedOn): the same, its row saying a handheld heard it.
    // On a handheld beside one: an alert the manager told at `toldMs` by this board's clock. It is listed and
    // told as this board's own would be, at this board's TELL ME, its row saying the manager heard it. False,
    // and nothing done, when this board alerts on that address already by its own hearing, when it is the
    // holder's own, when its family is switched off here, or when its level or radio is one this build does
    // not know. The level, the name and the address are the manager's word, not this board's hearing.
    bool managerTold(const skateboard::core::nodelink::Alert& in,uint16_t list,uint32_t toldMs) {
        namespace link=skateboard::core::nodelink;
        using A=AlertsApp::LiveAlert;
        const char* radio=told::radioWord(in.radio);
        if(!feeds_.watchlist || !radio || (told::hisAlone(in)?!feeds_.watchlist->ownNumber():in.level!=link::AlertWarn && in.level!=link::AlertHigh))return false;
        const auto& w=*feeds_.watchlist;
        const bool air=in.marks&link::AlertOffList;
        const char* word=air?told::airWord(in.entry):nullptr;
        // On the holder's own list there, or here by what that board says: HIGH and MY LIST, and its place in the line is by what
        // Lookout's own list made of it there (noticeWatched's rule). `level` is that: 0 for one that is his alone.
        const bool his=told::ofHis(in) && w.ownNumber();const uint16_t watch=toldEntry(in,list),entry=his?listEntry(in,list):watch;
        if(air?!airSwitch(word):!his && !familyOn(watch))return false;
        uint8_t level=!his?in.level>=link::AlertHigh?2:1:familyOn(entry)?told::levelOfHis(in):0;const uint8_t evidence=his?2:level;
        if(alerts_.mine().has(in.address))return false;
        if(int32_t(nowMs_-toldMs)<0)toldMs=nowMs_;                   // Told since this board's last pass: now.
        // A truck goes into the group there is (truck_group.h). One that has stayed by the manager's hearing is told
        // here even when this board hears it too: its own row may be younger. It is that row the notice opens then,
        // and nothing else is listed or logged: two rows were one truck counted twice, and the manager's was gone from
        // the list at this board's next hearing, with the notice still up.
        const bool truck=entry && level>=2 && trucks::grouped(w.label(entry));
        using News=trucks::TruckGroup::News;auto& group=alerts_.trucks();
        const News news=truck?group.relayed(in.address,toldMs,trucks::maker(w.label(entry))):News::First;
        const uint8_t minimum=settings_.alertMinimum();
        if(news==News::Stay){if(minimum>=2)group.hush(in.address);group.say(in.address);}   // Said when the bar is free: tellStays().
        const bool here=!level || heardHere(in.address,level,word);
        if(here && (!his || heardHere(in.address,2,nullptr,true))) {
            if(news!=News::Stay)return false;
            for(std::size_t i=0;i<heldCount_;++i) {
                auto& h=held_[i].alert;
                if(!h.relayed && truckRow(h) && std::equal(h.address,h.address+6,in.address))truckStay(h,in.address);
            }
            alertsListed_=false;return false;
        }
        A a{};
        a.key=told::keySpace|in.number;a.raised=in.number;a.relayed=true;a.evidence=evidence;
        a.kind=word?word:radio;
        const char* said=toldLabel(in,list);
        std::snprintf(a.why,sizeof a.why,"%s",said!=told::unnamedWord?said:manager_?LOOKOUT_SMALL " ALERT":LOOKOUT_LARGE " ALERT");   // One it cannot name: whose it is.
        std::snprintf(a.name,sizeof a.name,"%s",word?word:in.name[0]?in.name:in.radio==link::AlertBluetooth?"UNNAMED":in.radio==link::AlertWifiClient?"ASKS FOR ANY":"HIDDEN");
        if(watch) {
            a.matched=matchedBy(watch);a.stayMinutes=w.alertAfterMinutes(watch);a.persistence=evidence>=2 && a.stayMinutes!=0;
            if(feeds_.kinds && watch<=feeds_.familyCount)a.what=family::kindWord(feeds_.kinds[watch-1]);
        } else if(word)a.matched=AlertsApp::ByAir;
        if(truck)truckStay(a,in.address);
        a.signal=in.signal;a.channel=in.channel;a.heardAtMs=toldMs;
        std::copy(in.address,in.address+6,a.address);a.ble=in.radio==link::AlertBluetooth;a.classic=in.marks&link::AlertClassic;a.randomAddress=in.marks&link::AlertRandomAddress;
        if(word && in.name[0])alerts_.airNamed(a.key,in.name);
        for(std::size_t i=0;i<heldCount_;++i)if(const auto& h=held_[i].alert;h.relayed && h.ble==a.ble && !std::strcmp(h.kind,a.kind) && std::equal(a.address,a.address+6,h.address))own_.drop(h.key);   // Its row has another key now.
        if(here)level=0;                                              // Its place in the line it has had, by this board's own hearing: this telling is of his.
        std::bitset<heldCap> none;hold(a,watch,{int8_t(level?level:-1),truck},none);
        relayed_[level?0:1].add(in.address,level,his,toldMs);
        alertsListed_=false;                                          // The list is made again at the next pass.
        const bool first=level && news==News::First;                  // Else one more of a group: counted on its line, and no notice. Or a stay, above.
        if(first && truck)group.told(trucks::maker(w.label(entry)));
        if(minimum>=2)return true;                                    // TELL ME: listed, and not said aloud.
        // What the air told of an address is another thing than what a list knows it by, and sounds for itself.
        auto* one=air?nullptr:things_.heard(in.radio==link::AlertBluetooth?ToldThings::Bluetooth:in.radio==link::AlertWifiClient?ToldThings::Client:ToldThings::Network,in.address,toldMs,true,level);
        const bool place=first && (level>=2 || minimum<1),loud=!one || !(his || one->his) || one->sounded<2 || (place && one->told);
        if(place) {
            ForLine it{0,entry,a.key,level,uint8_t(truck?trucks::maker(w.label(entry)):0),truck,entry && w.alertAfterMinutes(entry),his};it.word=a.why;
            makeWay(level<2,truck);post(it,loud || it.stays?evidence:0);
        } else if(his && news!=News::Stay)tellOwn(a.key,loud);
        else return true;
        if(one){if(place)ToldThings::sounds(*one,his?2:level);else one->sounded=2;}
        return true;
    }
    // SPECTRUM (spectrum_app.h): the firmware gives the page its room once the radio side is ready,
    // and its tile is on the menu only then. While the page is open the firmware sweeps.
    // A press in hand is let go only if it is on that page: a press on another page is not this room's.
    void spectrumRoom(SpectrumRoom* room) {spectrum_.room(room);if(child_==Spectrum && spectrum_.later())input_.reset();rebuild();}
    // A board whose radio cannot sweep gives SPECTRUM a page of its own instead (manager_spectrum.h): shown,
    // ticked and drawn in SpectrumApp's place. A handheld gives none.
    void spectrumGuest(SpectrumGuest* guest) {spectrumGuest_=guest;rebuild();}
    bool spectrumThere() const {return spectrumGuest_ || spectrum_.there();}
    bool spectrumOpen() const {return child_==Spectrum;}
    SpectrumApp& spectrum() {return spectrum_;}
    const SpectrumApp& spectrum() const {return spectrum_;}
    void tell(const char* label,const char* text) {notices_.post(label,text,skateboard::Role::Warning);}
    // FILES at its UPLOAD tab, from anywhere: the board has restarted to send, or has just sent.
    void showUploads() {leave();current_=Menu;files_.openUploads();child_=Files;filesMoved_=true;}
    const FilesApp& files() const {return files_;}
    const skateboard::FrameScreen& frame() const {return frame_;}
    const skateboard::FrameModel& frameModel() const {return frameModel_;}
    const skateboard::NavBarModel& navModel() const {return navModel_;}
    const skateboard::OverviewModel& overviewModel() const {return overviewModel_;}
    // The firmware services the drive's recording and mark requests.
    // Settings saved by the product go back in here, and what VERSION shows.
    void loadSettings(const SettingsApp::Values& saved) {settings_.load(saved);rebuild();}
    // What drones say of themselves, for a board that has it only after the pages are made; the map and an alert's page show it.
    void droneFacts(const DroneFacts* facts) {feeds_.drones=facts;alerts_.facts(feeds_.drones,feeds_.tagPlaces);}
    void version(const char* text) {settings_.version(text);}
    void battery(const battery::Shown& now) {if(settings_.battery(now) && child_==Settings)headerRedraw_=true;}
    void mapCredit(const char* text) {settings_.mapCredit(text);}
    void aboutLines(const SettingsApp::AboutLine* lines,std::size_t count) {settings_.aboutLines(lines,count);}
    void deviceAddress(const uint8_t wifi[6],const uint8_t ble[6]) {settings_.deviceAddress(wifi,ble);}
    void ownList(const ownwatch::Shown& now) {settings_.ownList(now);}       // What the holder's own watch names came to (own_watch.h).
    // The level being hunted, 0 to 100, while the HUNT page is showing something still heard; else -1.
    int huntLevel() const {return child_==Alerts?alerts_.huntLevel():-1;}
    // The Bluetooth device being hunted, for a firmware that can follow one closely, and the
    // fresher signal it gets by doing so.
    bool huntTarget(uint8_t address[6]) const {return child_==Alerts && alerts_.huntTarget(address);}
    bool seeksClassic(uint8_t address[6]) const {return child_==Alerts && alerts_.seeksClassic(address);}
    bool findWifiTarget(uint8_t address[6],uint8_t& channel) const {return child_==Alerts && alerts_.findWifiTarget(address,channel);}
    // A product whose own radio has 2.4 GHz alone: FIND gives it no target on 5 GHz to follow, and says so.
    void findNo5Ghz(bool none) {alerts_.findNo5Ghz(none);}
    // For a product that asks another radio to follow such a target (a lent node): the target, and what to say of the asking.
    bool findBeyondTarget(uint8_t address[6],uint8_t& channel) const {return child_==Alerts && alerts_.findBeyondTarget(address,channel);}
    void findLend(AlertsApp::FindLend now) {alerts_.findLend(now);}
    uint32_t huntTableAgeMs() const {return alerts_.huntTableAgeMs();}
    void huntSignal(int8_t dbm) {huntSignal(dbm,nowMs_);}
    void huntSignal(int8_t dbm,uint32_t heardAtMs,bool steady=true,int8_t own=0) {if(child_==Alerts && alerts_.huntSignal(dbm,heardAtMs,steady,own))huntMoved_=true;}
    void turnThere(bool on) {alerts_.turnThere(on);}
    bool wantsTurn() const {return child_==Alerts && alerts_.wantsTurn();}
    void turned(float degrees,uint32_t ms,bool listening=true) {if(child_==Alerts)alerts_.turned(degrees,ms,listening);}
    const Direction& direction() const {return alerts_.direction();}
    float facing() const {return alerts_.facing();}
    void huntClock(uint32_t nowMs) {if(alerts_.huntClock(nowMs))huntMoved_=true;}
    // RADAR, a tab of ALERTS (radar.h): the room for it, whether it is open, and every reading while it is.
    void radarRoom(Radar* room) {alerts_.radarRoom(room);}
    void radarManyRadios(bool many) {alerts_.radarManyRadios(many);}   // Its readings are many radios': the page says whose level a mark lies by.
    bool radarOpen() const {return child_==Alerts && alerts_.radarOpen();}
    uint32_t radarFrames() const {return alerts_.radarFrames();}
    const RadarView& radarView() const {return alerts_.radarView();}
    const AlertsApp::RadarFit& radarFit() const {return alerts_.radarFit();}
    uint32_t radarWholeFrames() const {return alerts_.radarWholeFrames();}
    // Why a whole page was drawn with RADAR open, since last asked: 1 the page itself, 2 the header, 4 a notice, 16 the drive, 32 the banner.
    uint8_t radarWhy() {const uint8_t why=radarWhy_;radarWhy_=0;return why;}
    void radarHeard(const uint8_t address[6],bool ble,int8_t dbm,uint32_t heardAtMs,const char* name=nullptr,uint8_t channel=0) {if(child_==Alerts)alerts_.radarHeard(address,ble,dbm,heardAtMs,name,channel);}
    uint32_t poiMarks() const {return drive_.marks();}
    // Alerts and warns told so far (a bar raised for each): the firmware gives each its sound.
    uint32_t alertsTold() const {return alertsTold_;}
    uint32_t warnsTold() const {return warnsTold_;}
    // Whatever was told so far, a plain notice too: for the firmware to light a dimmed screen and give a notice its note. Once for
    // each thing, as the two above: not when a bar comes for one that sounded before, nor when those in the line change places.
    uint32_t noticesTold() const {return notices_.posted()+unposted_;}
    // A plate reader on the card's map, or a police or city camera (`city`), that the board comes up to or is at (reader_ahead.h): a bar of its own and, when one is
    // due, a tone of its own. No alert: in no list, no count, no log, and told to nobody else.
    void mappedAhead(bool city,bool here,bool tone) {
        heardFirst();overPlain_=!heardInLine();
        mappedBar_.tell(city,here,tone,!overPlain_ && barShowing_ && !homeSays(notices_.front()),nowMs_);   // One just heard is not in Home's band yet: the next pass knows.
    }
    uint32_t mappedTones() const {return mappedBar_.tones();}
    uint32_t mappedCityTones() const {return mappedBar_.cityTones();}
    bool mappedShown() const {return mappedBar_.up() && !ownShown();}
    // What Home's tiles say now, for whoever is told of them elsewhere: networks and Bluetooth devices heard in
    // the last minute, and alerts of every level heard in it.
    uint32_t wifiNow() const {return near_[0].count;}
    uint32_t bluetoothNow() const {return near_[1].count;}
    uint32_t alertsNow() const {return nowLevel_[0]+nowLevel_[1]+nowLevel_[2];}
    bool recording() const {return drive_.requested();}
    const skateboard::MenuModel& sectionMenuModel() const {return sectionMenuModel_;}

    // --- skateboard::Application
    void paint(skateboard::Painter& p,skateboard::Size s,const skateboard::Theme& t) const override {banner_.paint(p,s,t);}
    void beginFrame() override {if(child_==Spectrum)open()->beginFrame();touchableDrawn_=touchable();}
    skateboard::Repaint refreshed() override {
        if(radarOnly_ && child_==Alerts && alerts_.radarOpen()) {      // Only what the beam crossed.
            skateboard::Repaint r=alerts_.radarRepaint();r.thenHeader=radarHeader_;radarHeader_=false;
            return r;
        }
        radarHeader_=false;
        alerts_.radarWhole(true);
        // DRIVE's map is drawn again as it goes by, with every button where it was: a tap is taken at once, not after the frame.
        if(const uint32_t now=touchable();now && now==touchableDrawn_)return {{},true,false};
        return plotsOnly_ && child_==Spectrum?open()->refreshed():skateboard::Repaint{};
    }
    skateboard::HitList hits(skateboard::Size s) const override {return banner_.hits(s);}
    const skateboard::Theme& theme() const override {return settings_.theme();}       // One theme for all of it: the one chosen in SETTINGS.
    uint32_t generation() const override {return input_.generation();}
    uint32_t route() const override {return child_?child_*1000u+open()->route():current_;}
    bool priority(skateboard::Point point) const override {
        return joinBanner() && skateboard::contains(skateboard::bannerBounds(size_),point.x,point.y);
    }
    skateboard::Action dispatch(skateboard::PointerEvent event,bool ready) override {
        if(!valid_)return 0;
        if(event.phase==skateboard::PointerPhase::Down) {
            onBanner_=bannerModel_.visible && skateboard::contains(skateboard::bannerBounds(size_),event.point.x,event.point.y);
            pressedNotice_=bannerId();
            // A join notice only dismisses. Accept the first contact even if the
            // touch driver later cancels it, and consume the rest of that press.
            joinPress_=onBanner_ && joinBanner();
            if(joinPress_)return event.generation==input_.generation()?DismissNodeJoins:0;
            onBar_=skateboard::contains(skateboard::navBarBounds(size_),event.point.x,event.point.y);
            tappedMatch_={};
            // Six quick taps on the name open the crew's number pad. Nothing on the page says so.
            if(!child_ && current_==Home && !onBanner_ && skateboard::contains(frame_.layout(size_).title,event.point.x,event.point.y)) {
                nameTaps_=nameTaps_ && uint32_t(nowMs_-nameTapAt_)<=nameTapGapMs?nameTaps_+1:1;nameTapAt_=nowMs_;
                crewPress_=nameTaps_>=6;if(crewPress_)nameTaps_=0;
            } else {nameTaps_=0;crewPress_=false;}
            if(!child_ && current_==Home && !onBanner_ && !onBar_) {
                const auto action=hits(size_).at(event.point);
                if(action==HomeAck)alerts_.press();
                if(action==HomeMatch && topCount_)tappedMatch_=top_[0];
                if(action==HomeSecondMatch && topCount_>1)tappedMatch_=top_[1];
            }
        }
        // It opens as the sixth tap is let go. A tap made while the page is being drawn is held by the kit and given
        // back when the frame is done, and then only what the letting go returns is acted on, never the press.
        if(crewPress_ && (event.phase==skateboard::PointerPhase::Up || event.phase==skateboard::PointerPhase::Cancel)) {
            crewPress_=false;
            if(event.phase==skateboard::PointerPhase::Up && event.generation==input_.generation() && !child_ && current_==Home)return OpenCrew;
        }
        if(joinPress_) {
            if(event.phase==skateboard::PointerPhase::Up || event.phase==skateboard::PointerPhase::Cancel)joinPress_=false;
            return 0;
        }
        if(onBanner_) {
            skateboard::HitList bannerHits;
            if(bannerModel_.visible)bannerHits.add(skateboard::bannerBounds(size_),bannerModel_.action,true,bannerId());
            return input_.dispatch(event,bannerHits,ready || joinBanner());
        }
        if(child_ && !onBar_)return open()->dispatch(event,ready);
        return input_.dispatch(event,hits(size_),ready);
    }
    bool liveScroll(skateboard::Action action) const override {return child_ && open()->liveScroll(action);}
    skateboard::Action held(uint32_t heldMs,skateboard::Point at) override {
        if(joinPress_)return 0;
        if(bannerModel_.visible && skateboard::contains(skateboard::bannerBounds(size_),at.x,at.y))
            return onBanner_ && pressedNotice_==bannerId() && heldMs>=holdMs?mappedShown()?skateboard::Action(BarDrive):inFront().act:0;
        if(skateboard::contains(skateboard::navBarBounds(size_),at.x,at.y))return 0;
        return child_?open()->held(heldMs,at):0;
    }
    skateboard::Repaint perform(skateboard::Action action) override {
        alerts_.radarWhole();radarOnly_=false;
        if(nodeUpdateHeld_ && onNodeUpdate() && (action==skateboard::exitAction || skateboard::isNavigate(action) || action>=BarHome))
            return {{},true,false};
        if(uploadsHeld_ && onUploads() && (action==skateboard::exitAction || skateboard::isNavigate(action) || action>=BarHome))
            return {{},true,false};
        if(boardUpdateHeld_ && onBoardUpdate() && (action==skateboard::exitAction || skateboard::isNavigate(action) || action>=BarHome))
            return {{},true,false};
        if(child_==Uploads && uploads_.leaving() && action==SectionApp::No) {
            uploads_.closed();
            return perform(uploadsLeave_);
        }
        if(leavesUploads(action) && uploads_.unsaved()){uploadsLeave_=action;uploads_.askFirst();}
        else if(action==OpenNoticeMatch) {
            const auto n=inFront();const auto key=n.tag;
            if(n.act!=OpenNoticeMatch)return {{},true,false};
            read();
            normalAlerts();
            listAlerts();
            if(const auto* match=noticed(key))openMatchShortcut(*match);
        }
        else if(skateboard::isNavigate(action)) {
            if(!notices_.empty() && notices_.front().act==action)notices_.pop();   // The notice that offered it is answered.
            go(skateboard::navigateSection(action),skateboard::navigateTarget(action));
        }
        else if(action==OpenNodes || action==SettingsApp::OpenConnections){
            if(action==OpenNodes && !notices_.empty() && notices_.front().act==OpenNodes)notices_.pop();
            if(enterShortcut(Connections))connections_.focus(true);
        }
        else if(action==SettingsApp::OpenUploads){if(enterShortcut(Files))files_.openUploads(true);}
        else if(child_==Files && action>=FilesApp::OpenKeys && action<=FilesApp::OpenKeys+FilesApp::Uploads::services) {
            // WiGLE needs two values, a name and a token: its page shows both. The others go straight to their key.
            const auto service=action-FilesApp::OpenKeys;
            if(enterShortcut(Uploads)) {
                if(service==1)uploads_.open(UploadSettingsApp::Field::WardriftKey);
                else if(service==2)uploads_.open(UploadSettingsApp::Field::WdgwarsKey);
                else uploads_.open();
            }
        }
        else if(action==OpenCrew){leave();current_=Home;crew_.open();child_=Crew;}
        else if(action==SettingsApp::OpenNodeUpdate){if(enterShortcut(NodeUpdate))nodeUpdate_.open();}
        else if(action==SettingsApp::OpenBoardUpdate){if(boardUpdate_ && enterShortcut(BoardUpdate))boardUpdate_->open();}
        else if(action==SettingsApp::OpenPairing){
            if(!notices_.empty() && notices_.front().act==action)notices_.pop();
            if(pairing_ && enterShortcut(Pairing))pairing_->open();
        }
        else if(action==OpenFiles || action==OpenStatus || action==OpenGps || action==OpenChecks) {
            const Child destination=action==OpenFiles?Files:Status;
            const auto statusPage=action==OpenGps?StatusApp::Gps:action==OpenChecks?StatusApp::Diagnostics:StatusApp::Status;
            if(enterShortcut(destination,statusPage)){
                if(destination==Files)files_.open();else status_.open(statusPage);
            }
        }
        else if(child_==Connections && action==ConnectionsApp::OpenUltra)connections_.showUltra(true);
        else if(child_==Connections && action==ConnectionsApp::BackToFleet)connections_.showUltra(false);
        else if(child_==Connections && action==ConnectionsApp::ToggleUltra)connections_.toggleUltra();
        else if(child_==Connections && action==ConnectionsApp::ToggleNodes) {
            // Off with nodes held is asked first (NODES OFF?): one tap astray must not let a fleet go. On, and off with none held, are at once.
            if(settings_.nodes() && connections_.nodesHeld())connections_.askNodesOff();else settings_.setNodes(!settings_.nodes());
        }
        else if(child_==Connections && action==ConnectionsApp::LetNodesGo){if(connections_.asking()){connections_.answered();settings_.setNodes(false);}}
        else if(child_==Connections && action==ConnectionsApp::KeepNodes)connections_.answered();
        else if(child_==Connections && action==ConnectionsApp::ToggleTakeAll)settings_.setTakeAll(!settings_.takeAll());
        else if(child_==Connections && action==ConnectionsApp::ToggleShare)settings_.setSharePosition(!settings_.sharePosition());
        else if(child_==Connections && action==ConnectionsApp::TogglePassive)settings_.setListenOnly(!settings_.listenOnly());
        else if(child_==Connections && action==ConnectionsApp::NextPlan)settings_.nextWifiDwell();
        else if(child_==Connections && action==ConnectionsApp::OpenBridges)connections_.showBridges(true);
        else if(child_==Connections && action==ConnectionsApp::OpenUpdate){if(enterShortcut(NodeUpdate))nodeUpdate_.open();}
        else if(child_==Connections && action==ConnectionsApp::OpenBridgeSelector)connections_.focus(false);
        else if(child_==Connections && (action==ConnectionsApp::BridgeOff || action==ConnectionsApp::BridgeWarDriveGo ||
                                         action==ConnectionsApp::BridgeBiscuit)) {
            const auto revision=settings_.revision();
            if(action==ConnectionsApp::BridgeOff)settings_.setBridge(false);
            else settings_.selectBridgeApp(action==ConnectionsApp::BridgeBiscuit?
                SettingsApp::BridgeApp::Biscuit:SettingsApp::BridgeApp::WarDriveGo);
            if(settings_.revision()!=revision)power_.bridge=0;
        }
        else if(child_==Connections && action==ConnectionsApp::AcceptLoss){if(settings_.nodes() && power_.nodesOn && power_.nodesMissing && power_.nodes>0 && !connectionAcceptPending_){++connectionAccepts_;connectionAcceptPending_=true;}}
        else if(action==DismissNodeJoins) {
            while(joinNoticeAtFront())notices_.pop();
        }
        else if(action==DismissAlert)read();                                        // The page under it stays as it was.
        else if(action==DismissMapped)mappedBar_.drop();
        else if(!child_ && current_==Home && (action==HomeMatch || action==HomeSecondMatch)) {
            const unsigned index=action==HomeSecondMatch?1:0;
            const auto match=tappedMatch_.key?tappedMatch_:index<topCount_?top_[index]:AlertsApp::LiveAlert{};
            tappedMatch_={};
            if(match.key)openMatchShortcut(match);
        }
        else if(action==HomePoi) {
            if(drive_.live().card==0)tell("POI","NO CARD");
            else drive_.poi();
        }
        else if(action==HomeDrive) {
            if(drive_.requested()){leave();current_=Home;drive_.open();drive_.refreshChannels(nowMs_);child_=Drive;drive_.askStop();}   // Asks before it ends one.
            else if(drive_.startDrive(false))driveMoved_=true;
        }
        else if(action==HomeAck){alerts_.ackAll();if(ackShown_!=alerts_.ackRevision())acknowledged();}
        else if(action==OldHighHistory){leave();historyOnly_=true;current_=Home;alerts_.history(true);alerts_.open(AlertsApp::Alerts);child_=Alerts;alertsListed_=false;listAlerts();}
        else if(action>=BarHome && action<=BarDrive)bar(action);
        else if(child_==Drive && (action==DriveApp::OpenLowBand || action==DriveApp::OpenHighBand) &&
                (drive_.page()==DriveApp::Live || drive_.page()==DriveApp::Saved)) {
            recon_.openDriveChannels(action==DriveApp::OpenHighBand);
            child_=Recon;fromDrive_=true;
        }
        else if(child_==Drive && drive_.page()==DriveApp::Saved && action==DriveApp::OpenSavedFiles) {
            files_.openSaved(drive_.csv(),drive_.track());child_=Files;fromDrive_=true;
        }
        else if(child_==Drive && drive_.page()==DriveApp::Upload && action==SectionApp::Yes) {
            char file[32];std::snprintf(file,sizeof file,"lookout_wardrive_%03d.csv",drive_.csv());
            if(drive_.canUpload() && files_.sendRecording(file)){child_=Files;fromDrive_=true;}
            else drive_.perform(SectionApp::No);
        }
        else if(nearbyOpen_ && child_==Recon && recon_.page()==recon_.top() && action==ReconApp::ChooseList) {
            // Keep the list alive behind the picker so Back preserves sort, search and scroll.
            child_=None;current_=Nearby;
        }
        else if(!child_ && (current_==Nearby || (current_==Home &&           // A live count on the landing page opens the list it counts.
                (action==WifiBase || action==BleBase || action==WifiBase+6 || action==WifiBase+1)))) {
            if(action==Navigate)nearby(nearbyList_);
            else if(action==WifiBase)nearby(ReconApp::Networks);
            else if(action==BleBase && feeds_.devices)nearby(ReconApp::Devices);
            else if(action==WifiBase+6 && feeds_.clients)nearby(ReconApp::Clients);
            else if(action==WifiBase+1 && feeds_.probes)nearby(ReconApp::Probes);
        }
        else if(child_==Recon && action==ReconApp::TabBase+2 && recon_.findableNetwork()) {
            // FIND on a network: the finder sits the radio on its channel.
            const recon::NetworkRow n=*recon_.findableNetwork();
            const uint32_t heardAt=recon_.networkHeardAtMs();
            enterShortcut(Alerts);
            alerts_.findWifi(n.name[0]?n.name:"HIDDEN",n.bssid,n.channel,n.signal,heardAt);
        }
        else if(child_==Recon && action==ReconApp::FindClient && recon_.findableClient()) {
            // FIND on a client: the radio sits on the channel it was heard on, as for a network.
            const recon::DeviceRow c=*recon_.findableClient();
            const uint32_t heardAt=recon_.clientHeardAtMs();
            char name[16];std::snprintf(name,sizeof name,"CLIENT %02X%02X%02X",c.address[3],c.address[4],c.address[5]);
            enterShortcut(Alerts);
            alerts_.findWifi(name,c.address,static_cast<uint8_t>(c.service<=177?c.service:0),c.signal,heardAt);
        }
        else if(child_==Recon && action==ReconApp::TabBase+2 && recon_.huntable()) {
            // Keep the selected device, list filters and scroll position behind Hunt.
            const recon::DeviceRow d=*recon_.huntable();
            const uint32_t heardAt=recon_.huntHeardAtMs();
            enterShortcut(Alerts);
            classicRead_=feeds_.devices?feeds_.devices->lastGeneration():0;      // The list as it stands is the reading FIND begins with.
            alerts_.huntDevice(d.name,d.address,d.signal,heardAt,classicRow(d));
        }
        else if(child_) {
            const bool backFromMatch=child_==Alerts && shortcutMatch_ && alerts_.page()==AlertsApp::Alert &&
                                     action==SectionApp::Navigate;
            if(action!=skateboard::exitAction && !backFromMatch){
                const bool historyList=historyOnly_ && alerts_.listing();
                const auto result=open()->perform(action);
                if(child_==Pairing && pairing_->wants().setUp!=setUps_) {      // SET UP: the two switches a paired handheld needs beside the other boards.
                    setUps_=pairing_->wants().setUp;
                    settings_.setNodes(true);settings_.setSharePosition(true);
                    rebuild();
                }
                if(child_==Crew)if(const int code=crew_.take();code!=CrewApp::none) {
                    settings_.crew(code);leave();current_=Home;
                    if(code>=0)notices_.post(crewName(static_cast<std::size_t>(code)),"THEME ADDED",skateboard::Role::Success);
                    else notices_.post("CREW","THEMES HIDDEN",skateboard::Role::Success);
                    rebuild();input_.reset();return {};
                }
                if(child_==Alerts && historyOnly_ && historyList!=alerts_.listing()){
                    // Detail and Hunt follow a match even if it becomes recent again.
                    alertsListed_=false;listAlerts();
                }
                if(ackShown_!=alerts_.ackRevision())acknowledged();
                if(child_==Drive) {
                    if(drive_.requested())autoStarted_=settings_.autoRec();
                    rebuild();
                }
                return result;
            }
            const bool keys=child_==Uploads;
            if(keys && uploads_.card()==UploadSettingsApp::Card::Saved)files_.keysSaved();
            if(keys)uploads_.closed();
            if(returnCount_){
                if(child_==Alerts)shortcutMatch_=false;
                if(child_==Alerts && alerts_.huntingDevice())alerts_.open(AlertsApp::Alerts);
                restoreShortcut(--returnCount_);
                if(keys && child_==Files && files_.page()==FilesApp::Upload)files_.recount();   // A key may have been added.
            }else{
                const bool returnToDrive=fromDrive_;
                leave();
                if(returnToDrive){drive_.open();drive_.refreshChannels(nowMs_);child_=Drive;}
            }
        }
        else if(action==OpenMenu)current_=Menu;
        else if(action==Navigate)current_=Home;
        else if(action==MenuBase+0){status_.open();child_=Status;}
        else if(action==MenuBase+1){settings_.open();child_=Settings;}
        else if(action==MenuBase+2){files_.open();child_=Files;}
        else if(action==MenuBase+4){glossary_.open();child_=Glossary;}
        else if(action==MenuBase+5 && alerts_.radarThere()){alerts_.openRadar();child_=Alerts;}
        else if(action==MenuBase+3 && spectrumThere()) {
            const auto& heat=heatChoices[settings_.values().theme%heatChoices.size()];
            if(spectrumGuest_)spectrumGuest_->open(settings_.theme(),heat);else spectrum_.open(settings_.theme(),heat);
            child_=Spectrum;
        }
        else if(action>=WifiBase && action<WifiBase+wifiPages && (action!=WifiBase+1 || feeds_.probes) && (action!=WifiBase+6 || feeds_.clients) && (action!=WifiBase+7 || recon_.capturesForReal())){recon_.open(wifiPage[action-WifiBase]);child_=Recon;}
        else if(action>=BleBase && action<BleBase+blePages){recon_.open(blePage[action-BleBase]);child_=Recon;}
        rebuild();input_.reset();
        return {};
    }
    void resized(skateboard::Size size) override {
        size_=size;
        for(skateboard::Application* app:everyone())app->resized(skateboard::navBarContent(size));
        if(boardUpdate_)boardUpdate_->resized(skateboard::navBarContent(size));
        if(pairing_)pairing_->resized(skateboard::navBarContent(size));
        settings_.screen(size);files_.screen(size);glossary_.screen(size);
        stepWay();                                               // The first frame of the other shape is drawn before the next tick.
        rebuild();input_.reset();
    }
    // Every pass: each section's own clock, a notice for each new match, the alerts list, the
    // battery. Asks for a repaint only when what is on the screen changed.
    bool tick(uint32_t nowMs) override {
        nowMs_=nowMs;huntClock(nowMs);
        const bool beamOnly=child_==Alerts && alerts_.radarClockFrame();radarOnly_=false;   // RADAR's clock asked for a frame of the beam's.
        if(child_==Drive && drive_.refreshChannels(nowMs))driveMoved_=true;
        if(stepWay() && child_==Drive)driveMoved_=true;
        const uint32_t seenNotices=notices_.revision();
        alerts_.trucks().tick(nowMs);
        bool inner=vendorMoved_;vendorMoved_=false;
        // A new sweep on SPECTRUM, and nothing else: only its plots are drawn again (refreshed()).
        bool sweepOnly=child_==Spectrum && !inner;plotsOnly_=false;
        for(skateboard::Application* app:everyone()){const bool changed=app->tick(nowMs);if(app==open())inner|=changed;}
        if(boardUpdate_){const bool changed=boardUpdate_->tick(nowMs);if(child_==BoardUpdate)inner|=changed;}
        if(pairing_){const bool changed=pairing_->tick(nowMs);if(child_==Pairing)inner|=changed;}
        sweepOnly=sweepOnly && inner;
        things_.tick(feeds_.watchlist && feeds_.watchlist->own?feeds_.watchlist->own->sum():0,nowMs);
        if(feeds_.networks)noticeWatched(*feeds_.networks,networkWatch_,0);
        if(feeds_.devices)noticeWatched(*feeds_.devices,deviceWatch_,0x80000000u);
        if(feeds_.probes)noticeWatched(*feeds_.probes,probeWatch_,0x40000000u);
        readClassicTarget();
        noticeClients();
        tellAir();
        // AUTO REC: one recording started by itself, once there is a fix and a card to write to.
        // Stopped by hand it stays stopped; the setting switched off and on arms it again.
        if(!settings_.autoRec())autoStarted_=false;
        else if(!autoStarted_ && drive_.live().fixed && drive_.live().card!=0 && drive_.startDrive(true)) {
            autoStarted_=true;
            notices_.post("DRIVE","AUTO START",skateboard::Role::Warning);
            rebuild();
        }
        const bool driveChanged=driveMoved_;driveMoved_=false;
        const bool listed=listAlerts();
        tellStays();
        if(power_.battery>=0 && power_.battery<=lowBattery && !power_.external && !lowBatteryTold_) {
            lowBatteryTold_=true;
            char message[16];std::snprintf(message,sizeof message,"%d%% LEFT",power_.battery);
            notices_.post("BATTERY LOW",message,skateboard::Role::Warning);
        }
        if(power_.external || power_.battery>lowBattery+10)lowBatteryTold_=false;
        heardFirst();
        const bool mappedMoved=mappedBar_.step(nowMs),ownMoved=stepOwn();
        {
            // revision less size moves only when a notice leaves, so it names the one in front.
            const uint32_t front=notices_.revision()-static_cast<uint32_t>(notices_.size());
            // Under a mapped reader's bar a notice's time has not begun, but for one that Home says: that has no bar to wait for.
            if(notices_.empty() || (mappedBar_.up() && notices_.front().act!=OpenNoticeMatch))barShowing_=false;
            else if(!barShowing_ || front!=barFront_){barShowing_=true;barFront_=front;barSince_=nowMs;}
            else if(nowMs-barSince_>=(notices_.front().role==skateboard::Role::Danger?alertBarMs:noteBarMs)){notices_.pop();barShowing_=false;}
            while(TruckBar* bar=frontTruck()){if(!bar->passed)break;passTruck(*bar);}
            if(notices_.empty())truckBars_.fill(TruckBar{});
        }
        const uint32_t homeState=(nowMs/60000*256+scanHealth()+(starting()?16:0)+
            (power_.nodesOn?uint32_t(power_.nodeScan)*32+(power_.nodesMissing?128:0):0))^(wifiState()==ScanState::None?0x80000000u:0)^(power_.wifiOwn?0x40000000u:0)^(notPaired_?0x20000000u:0)^(nodesElsewhere()?0x10000000u:0);
        const bool homeMoved=homeState!=homeShown_ && !child_ && current_==Home;
        homeShown_=homeState;
        const bool noticesChanged=notices_.revision()!=seenNotices || mappedMoved || ownMoved;
        const uint32_t beat=nowMs/2000;const bool beatChanged=beat!=beat_;beat_=beat;
        const bool nearMoved=beatChanged && countNear() && !child_ && current_==Home;
        if(!homeMoved && !noticesChanged && !beatChanged && !listed){const bool moved=huntMoved_ || (filesMoved_ && child_==Files);huntMoved_=filesMoved_=false;plotsOnly_=sweepOnly && !moved && !driveChanged;radarOnly_=beamOnly && !inner && !driveChanged;if(beamOnly)radarWhy_|=(inner?1:0)|(driveChanged?16:0);return inner || moved || driveChanged;}
        const auto previousSecondaryDetail=secondaryDetail_;
        const bool wasOldBanner=bannerOld_;char previousBannerAge[sizeof bannerAge_];
        std::memcpy(previousBannerAge,bannerAge_,sizeof bannerAge_);rebuild();
        // The bar and the menus carry figures from the scanners' tables: when one has moved the
        // page has to be drawn again, or it shows what was true when it was opened.
        const uint32_t figures[5]={static_cast<uint32_t>(recon_.networkTotal()),static_cast<uint32_t>(feeds_.devices?recon_.deviceTotal():0),
                                   static_cast<uint32_t>(feeds_.probes?recon_.probeTotal():0),static_cast<uint32_t>(alerts_.unseen()),static_cast<uint32_t>(feeds_.clients?recon_.clientTotal():0)};
        bool figuresChanged=false;
        for(int i=0;i<5;++i){figuresChanged=figuresChanged || figures[i]!=figuresShown_[i];figuresShown_[i]=figures[i];}
        if(beamOnly)figuresChanged=false;                    // RADAR shows none of them, and a whole page drawn again stops the beam.
        const bool hunted=(huntMoved_ || (filesMoved_ && child_==Files));huntMoved_=filesMoved_=false;   // The meter moved, or the card's list came: draw it.
        // The landing page counts minutes: it is drawn again when one passes, or a part's state changes.
        const bool headerRedraw=headerRedraw_ && child_;headerRedraw_=false;
        const bool other=inner || homeMoved || nearMoved || (headerRedraw && !beamOnly) || noticesChanged || figuresChanged || driveChanged ||
               (!child_ && current_==Home && overviewModel_.secondaryVisible && previousSecondaryDetail!=secondaryDetail_) || wasOldBanner!=bannerOld_ || (bannerOld_ && std::strcmp(previousBannerAge,bannerAge_)) ||
               (listed && !beamOnly && (child_==Alerts || (!child_ && current_==Home)));   // RADAR takes the alerts at its next count.
        radarOnly_=beamOnly && hunted && !other;radarHeader_=radarOnly_ && headerRedraw;   // The header alone: its band follows the beam's frame.
        if(beamOnly && other)radarWhy_|=(inner?1:0)|(noticesChanged?4:0)|(driveChanged?16:0)|((wasOldBanner!=bannerOld_ || (bannerOld_ && std::strcmp(previousBannerAge,bannerAge_)))?32:0);
        return other || hunted;
    }

private:
    // Product health policy: each local scan must advance independently. Nodes
    // are required only while enabled, including every previously observed identity.
    using ScanState=StatusApp::ScanState;
    ScanState wifiState() const {return StatusApp::scanState(power_.wifiPasses,power_.wifiFailed,wifiAt_,nowMs_,power_.wifiNone);}
    ScanState bleState() const {return StatusApp::scanState(power_.blePasses,power_.bleFailed,bleAt_,nowMs_);}
    // Radio nodes held: on a board whose Wi-Fi is theirs alone and that holds none (wifiNone), none, whoever else reports.
    unsigned radioNodes() const {return power_.wifiNone || power_.wifiOwn?0:power_.nodes;}
    // Another board runs the nodes and this one works for it: none of its own is then as it should be, on every page as in the header.
    bool nodesElsewhere() const {return power_.nodesOn && !power_.nodes && power_.managerNear;}
    uint8_t scanHealth() const {
        const auto wifi=wifiState();   // No Wi-Fi scan to have (ScanState::None) is no fault of Wi-Fi's: NODES on with none is the nodes' to say.
        return (wifi!=ScanState::Healthy && wifi!=ScanState::None?1:0) | (bleState()!=ScanState::Healthy?2:0) |
               ((power_.nodesOn && !nodesElsewhere() && (power_.nodesMissing || (power_.wifiOwn?power_.nodeScan==NodeScanState::Stalled:!radioNodes() || power_.nodeScan!=NodeScanState::Healthy)))?4:0) |
               (!feeds_.watchlist?8:0);
    }
    // Acknowledged: its notice has been read too, and the list and the landing page are made again.
    void acknowledged() {
        ackShown_=alerts_.ackRevision();
        while(!notices_.empty() && notices_.front().act==OpenNoticeMatch && notices_.front().tag &&
              noticed(notices_.front().tag) && noticed(notices_.front().tag)->seen)notices_.pop();
        for(const uint32_t key:{own_.key(),own_.waits()})if(const auto* row=key?noticed(key):nullptr;row && row->seen)own_.drop(key);
        alertsListed_=false;listAlerts();rebuild();
    }
    bool joinNoticeAtFront() const {
        return !ownShown() && !notices_.empty() && notices_.front().role==skateboard::Role::Success &&
               !std::strcmp(notices_.front().title,"NODE") && !std::strcmp(notices_.front().message,"JOINED");
    }
    bool joinBanner() const {return bannerModel_.visible && !mappedBar_.up() && joinNoticeAtFront();}
    // Which bar is up: the notice in front by its place among all posted, a mapped reader's, or one of the holder's own.
    uint32_t bannerId() const {return ownShown()?own_.id():mappedBar_.up()?mappedBar_.id():notices_.posted()-static_cast<uint32_t>(notices_.size());}
    static skateboard::Notice notice(const char* title,const char* message,skateboard::Role role,uint32_t key) {
        skateboard::Notice n;std::snprintf(n.title,sizeof n.title,"%s",title);std::snprintf(n.message,sizeof n.message,"%s",message);
        n.role=role;n.act=OpenNoticeMatch;n.tag=key;return n;
    }
    // The bar in front has been read, or its page opened.
    void read() {if(ownShown())own_.drop(own_.key());else notices_.pop();}
    // Something heard has the bar before a mapped reader does, at once, and before the plain notices that bar lay over: those come
    // after it, in the order they had. BATTERY LOW is told once, so none may be lost.
    // While Home's band says the one in front it has no bar, and a mapped reader's may have the place: given up for that one, there
    // was no bar at all. It lies over nothing that has a bar then. What the band says is another thing with a list of the holder's own,
    // and the order and the times of the line are the same with either.
    void heardFirst() {
        if(!mappedBar_.up())return;
        if(overPlain_ && heardInLine()) {
            overPlain_=false;
            std::array<skateboard::Notice,8> line;std::size_t count=0;   // As many as Notices holds.
            for(;!notices_.empty() && count<line.size();notices_.pop())line[count++]=notices_.front();
            for(const bool heard:{true,false})for(std::size_t i=0;i<count;++i) {
                const auto& n=line[i];
                if((n.act==OpenNoticeMatch)==heard)notices_.post(n.title,n.message,n.role,n.act,n.tag);
            }
            unposted_-=static_cast<uint32_t>(count);         // Told before, each of them.
        }
        if(!overPlain_ && !notices_.empty() && !homeSays(notices_.front()))mappedBar_.drop();
    }
    // By what is in the line, up or waiting, and not by how many were told: one of the holder's own is counted as it is heard, and
    // its bar may come later (own_bar.h). By the count, a mapped reader's bar lay over his, or was gone for nothing.
    bool heardInLine() const {
        for(auto line=notices_;!line.empty();line.pop())if(line.front().act==OpenNoticeMatch)return true;
        return false;
    }
    // Whether Home, open now, says this one in its main band, in either persistent warning: that exact entry, or the group it is
    // one of. It has no bar there.
    bool homeSays(const skateboard::Notice& n) const {
        if(child_ || current_!=Home || !topCount_ || !n.tag || n.act!=OpenNoticeMatch)return false;
        return alerts_.sameLine(n.tag,top_[0].key) || (homeSecond() && alerts_.sameLine(n.tag,top_[1].key));
    }
    bool homeSecond() const {return topCount_>1 && top_[1].evidence>=2 && size_.width<largeScreen;}
    bool starting() const {
        const auto wifi=wifiState(),ble=bleState();
        return (wifi==ScanState::Starting || ble==ScanState::Starting || (power_.nodesOn && radioNodes() && power_.nodeScan==NodeScanState::Starting)) &&
            feeds_.watchlist && !(power_.nodesOn && !nodesElsewhere() && (power_.nodesMissing || power_.nodeScan==NodeScanState::Stalled)) &&
            wifi!=ScanState::Failed && ble!=ScanState::Failed && wifi!=ScanState::Stalled && ble!=ScanState::Stalled;
    }
    // The squares go to TRACK while it is open and to DRIVE's way else. Here, between two drawings.
    void stepTrack() {
        const bool on=trackDrawing_ && trackSquares_ && child_==Files && files_.trackMapWanted();
        const bool squares=on && trackSquares_->came(nowMs_),cameras=on && trackCameras_ && trackCameras_->due(nowMs_);   // Both asked, so one drawing has both.
        // What the marks are is said for as long as on DRIVE, from when one is there and TRACK itself is open, not its list or a match; then what is not drawn so far out.
        if(on && !trackOn_){trackSaid_=false;trackDrawing_->credited(true);}
        if(on && !(trackOn_ && trackDrawing_->noted() && files_.page()==FilesApp::Track))trackAt_=nowMs_;
        const bool said=on && !trackSaid_ && nowMs_-trackAt_>=manager::MapTrail::creditMs;
        if(said){trackSaid_=true;trackDrawing_->credited(false);}
        if(on==trackOn_ && !squares && !cameras && !said)return;
        if(on && !trackOn_ && driveWay_)driveWay_->rest();
        trackOn_=on;files_.trackMap(on?trackDrawing_:nullptr,on?trackSquares_:nullptr,theme().textScale);
        if(files_.page()==FilesApp::Track)filesMoved_=true;
    }
    // The way's room and the text over it, and what has moved in it. True if the page that shows it has to be drawn again.
    bool stepWay() {
        stepTrack();
        if(!driveWay_ || trackOn_)return false;
        drive_.overText(theme().textScale);driveWay_->room(drive_.wayRoom(),theme().textScale);
        const auto clear=drive_.wayClear();driveWay_->clear(clear.part.data(),clear.count);
        driveWay_->drones(settings_.values().droneId?feeds_.drones:nullptr);   // DRONE ID off: none on the map either.
        return driveWay_->moved(nowMs_) && drive_.mapShown();
    }
    // What can be touched on DRIVE's map page (DriveApp::touchable), and whether a notice lies over it, and which.
    uint32_t touchable() const {
        const uint32_t page=child_==Drive?drive_.touchable():0;
        return page?page^(bannerModel_.visible?(bannerId()+1)<<20:0):0;
    }
    // The page inside this application's own frame.
    struct PageScreen final : skateboard::Screen {
        explicit PageScreen(const LookoutApp& app):app_(app){}
        void paint(skateboard::Painter& p,skateboard::Size s,const skateboard::Theme& t) const override {
            if(app_.current_==Home && app_.homeScale_!=t.textScale){skateboard::Theme large=t;large.textScale=static_cast<uint8_t>(app_.homeScale_);current().paint(p,s,large);}
            else current().paint(p,s,t);
        }
        skateboard::HitList hits(skateboard::Size s) const override {return current().hits(s);}
        const skateboard::Screen& current() const {return app_.current_==Home?static_cast<const skateboard::Screen&>(app_.overview_):app_.sectionMenu_;}
        const LookoutApp& app_;
    };
    // What is under the alert bar: the open section, or this application's frame.
    struct Shown final : skateboard::Screen {
        explicit Shown(const LookoutApp& app):app_(app){}
        void paint(skateboard::Painter& p,skateboard::Size s,const skateboard::Theme& t) const override {current().paint(p,s,t);}
        skateboard::HitList hits(skateboard::Size s) const override {return current().hits(s);}
        const skateboard::Screen& current() const {return app_.child_?static_cast<const skateboard::Screen&>(*app_.open()):app_.frame_;}
        const LookoutApp& app_;
    };
    std::array<skateboard::Application*,12> everyone() {return {{&recon_,&settings_,&alerts_,&status_,&files_,&connections_,&drive_,&uploads_,&nodeUpdate_,&crew_,&glossary_,spectrumGuest_?static_cast<skateboard::Application*>(spectrumGuest_):&spectrum_}};}   // In the order of Child.
    skateboard::Application* open() {if(child_==Pairing)return pairing_;return child_==BoardUpdate?boardUpdate_:child_?everyone()[child_-1]:nullptr;}   // BOARD UPDATE and PAIRING are a board's own pages, not two of everyone's.
    const skateboard::Application* open() const {return const_cast<LookoutApp*>(this)->open();}
    // One of the four destinations on the bar.
    void bar(skateboard::Action action) {
        if(action==BarHome){leave();current_=Home;}
        else if(action==BarAlerts){historyOnly_=false;alertsListed_=false;listAlerts();alerts_.history(false);leave();current_=Home;alerts_.open(AlertsApp::Alerts);child_=Alerts;}
        else if(action==BarNearby){
            if(current_!=Nearby || returnCount_)leave();
            nearby(nearbyList_);
        }
        else if(action==BarDrive && child_!=Drive){leave();current_=Home;drive_.open();drive_.refreshChannels(nowMs_);child_=Drive;}
    }
    // Every tap that leads out of WI-FI + KEYS: its back arrow, the bar, the header's symbols,
    // a notice. Answering a notice without going anywhere is not one.
    bool leavesUploads(skateboard::Action action) const {
        return child_==Uploads && (action==skateboard::exitAction || skateboard::isNavigate(action) ||
                                   (action>=BarHome && action<=OpenNoticeMatch && action!=DismissNodeJoins));
    }
    void openMatchShortcut(const AlertsApp::LiveAlert& match) {
        if(child_!=Alerts)shortcutMatch_=enterShortcut(Alerts);
        alerts_.openMatch(match);
        alertsListed_=false;listAlerts();
    }
    void normalAlerts() {
        if(historyOnly_){historyOnly_=false;alertsListed_=false;listAlerts();alerts_.history(false);}
    }
    // Each section owns its view state. Leaving it alive preserves the folder,
    // selected row, text input and scroll offset. Status has several independent
    // header targets, so remember its exact tab as well.
    struct ShortcutOrigin {
        Child section;StatusApp::Page status;
        bool matches(Child other,StatusApp::Page tab) const {
            return section==other && (section!=Status || status==tab);
        }
    };
    size_t originIndex(Child section,StatusApp::Page tab) const {
        for(size_t i=0;i<returnCount_;++i)if(origins_[i].matches(section,tab))return i;
        return returnCount_;
    }
    void restoreShortcut(size_t index) {
        const auto origin=origins_[index];
        child_=origin.section;
        if(child_==Status && status_.page()!=origin.status)status_.open(origin.status);
    }
    bool enterShortcut(Child section,StatusApp::Page status=StatusApp::Status) {
        if(child_==section && (section!=Status || status_.page()==status))return false;
        // A shortcut to a suspended section returns to its live view. Collapsing
        // that loop also bounds the history by the number of distinct destinations.
        const size_t previous=originIndex(section,status);
        if(previous<returnCount_){
            returnCount_=previous;restoreShortcut(previous);return false;
        }
        // The user may also have reached a remembered Status tab by its tab bar.
        // Keep one origin per tab even when mixing tab and header navigation.
        returnCount_=originIndex(child_,status_.page());
        origins_[returnCount_++]={child_,status_.page()};
        child_=section;
        return true;
    }
    void leave() {
        normalAlerts();
        uploads_.closed();                                       // Nothing typed for SEND stays behind.
        bool reconOpen=child_==Recon || nearbyOpen_;
        for(size_t i=0;i<returnCount_;++i)reconOpen|=origins_[i].section==Recon;
        if(reconOpen)recon_.close();
        returnCount_=0;shortcutMatch_=false;
        if(current_==Nearby)current_=Home;
        child_=None;nearbyOpen_=false;fromDrive_=false;
    }
    // NEARBY: straight to a list, the one last looked at. Its back arrow leads home.
    void nearby(ReconApp::Page list) {
        if(!nearbyOpen_ || nearbyList_!=list)recon_.open(list);
        nearbyList_=list;current_=Home;child_=Recon;nearbyOpen_=true;
    }
    // Open a section, and within WIFI and BLE the list a notice points at.
    void go(uint8_t section,uint16_t target) {
        (void)target;                                            // NEARBY has one list for each radio now: the section says which.
        leave();
        switch(section) {
        case handheld::Wifi: nearby(ReconApp::Networks);break;     // A notice points at a list: NEARBY, on that list.
        case handheld::Ble: nearby(ReconApp::Devices);break;
        case handheld::Alerts: current_=Home;alerts_.open(AlertsApp::Alerts);child_=Alerts;break;
        case handheld::Settings: current_=Menu;settings_.open();child_=Settings;break;   // The device pages SETTINGS can ask for are not part of Lookout.
        case handheld::Status: current_=Menu;status_.open();child_=Status;break;
        default: break;                                          // A section Lookout does not have.
        }
    }
    bool pagesValid() {
        const Page keep=current_;bool ok=skateboard::supported(frame_.contentSize(skateboard::navBarContent(size_)));
        for(Page p:{Nearby,Menu}){current_=p;rebuild();ok=ok && skateboard::validateMenu(sectionMenuModel_);}
        current_=keep;rebuild();
        return ok && skateboard::validateNavBar(navModel_) && skateboard::validateOverview(overviewModel_);
    }
    StatusApp::Board boardNow() const {
        return {power_.battery,power_.charging,power_.card,power_.memoryFreeKb,power_.wifiPasses,power_.blePasses,
                recon_.networkTotal(),feeds_.devices?recon_.deviceTotal():0,feeds_.probes?recon_.probeTotal():0,true,
                power_.saved,power_.dropped,power_.unbalanced,power_.worstSource,
                !power_.gps?-1:power_.fix>0?1:0,power_.satellites,power_.inView,
                power_.nodesOn && power_.nodesMissing && power_.nodes>0,
                power_.nodesOn,power_.nodes,power_.nodesMissing,power_.nodeScan,power_.gpsDated,power_.latitude,power_.longitude,
                power_.wifiFailed,power_.bleFailed,wifiAt_,bleAt_,power_.wifiNone,nodesElsewhere()};
    }
    // The header symbols, from what the board reports. Radio nodes and the phone bridge show
    // only while switched on: amber while nothing is connected, green once something is (the
    // node count under the nodes). The nodes with none of this board's own are cyan while another
    // board is heard managing them, which is as it should be, and amber again once it is not. Then the position symbol grey until
    // there is a fix, the card by its state once something has tried it, the battery filled and
    // coloured by its level, with a bolt through it while the power chip says it is charging.
    static void symbols(const Power& now) {
        using R=skateboard::Role;
        const bool known=now.battery>=0;
        const R level=!known?R::Muted:now.battery<=lowBattery?R::Danger:now.battery<=30?R::Warning:R::Success;
        const auto none=skateboard::Glyph::None;
        // The percentage sits under the battery, in the smallest text; nothing when there is no reading.
        static char percent[6],sats[4],nodeCount[4];
        std::snprintf(nodeCount,sizeof nodeCount,"%u",static_cast<unsigned>(now.nodes));
        // One green over the whole header says all is well, so a handheld whose nodes another board runs wears it too.
        const skateboard::StatusItem nodes{none,nullptr,!now.nodesOn?R::Muted:!now.nodes && now.managerNear?R::Success:!now.nodes || now.nodesMissing?R::Warning:now.nodeScan==NodeScanState::Healthy?R::Success:now.nodeScan==NodeScanState::Stalled?R::Warning:R::Muted,skateboard::Symbol::Nodes,100,now.nodesOn?nodeCount:"OFF",OpenNodes};
        if(known)std::snprintf(percent,sizeof percent,"%d%%",now.battery);else percent[0]=0;
        // The position ring: grey with no GPS heard, amber while it looks for a fix, green with one. Under it,
        // the satellites in the fix, or in view while there is none.
        if(now.gps)std::snprintf(sats,sizeof sats,"%u",static_cast<unsigned>(now.fix>0?now.satellites:now.inView));else sats[0]=0;
        handheld::headerSymbols()={{nodes,{},
                                    {none,nullptr,now.fix>0?R::Success:now.gps?R::Warning:R::Muted,skateboard::Symbol::Position,100,sats,OpenGps},
                                    {none,nullptr,now.cardError?R::Danger:now.card>0?R::Success:R::Muted,skateboard::Symbol::Card,100,nullptr,OpenFiles},
                                    {none,nullptr,level,known && now.charging?skateboard::Symbol::BatteryCharging:skateboard::Symbol::Battery,static_cast<uint8_t>(known?now.battery:0),percent,OpenStatus}}};
    }
    // How uploads stand, on SETTINGS' list: only what is known, and nothing until a count has been made.
    void uploadRow() {
        const auto& u=files_.uploadsNow();
        char words[12]="";
        if(files_.dueKnown()) {
            if(!u.network)std::snprintf(words,sizeof words,"SET UP");
            else if(u.due())std::snprintf(words,sizeof words,"%u DUE",unsigned(u.recordings()));
        }
        if(settings_.uploadState(words,skateboard::Role::Warning) && child_==Settings)headerRedraw_=true;
    }
    // On a screen larger than the handheld's Home is drawn in the largest text that fits it whole, and keeps that size whatever
    // is up, so that the tiles do not grow and shrink as bars come and go. A notice's bar moves the page down only as
    // far as there is room for, a pixel or two short of its own height at 800x480, where it lies on the band's edge; a second
    // high alert has no row of its own there and is counted on the band's line. A handheld's size is its theme's.
    void fitHome() {
        homeScale_=settings_.theme().textScale;
        if(size_.width>=largeScreen) {
            const auto room=frame_.contentSize(skateboard::navBarContent(size_));
            const auto whole=[&]{const auto l=overview_.layout(room,homeScale_);return l.tile[0].h>0 && l.tile[0].y+l.tile[0].h<=l.button[0].y;};
            const int bar=overviewModel_.inset;overviewModel_.inset=0;
            for(homeScale_=mostHomeScale;homeScale_>1 && !whole();)--homeScale_;
            for(overviewModel_.inset=bar;overviewModel_.inset>0 && !whole();)--overviewModel_.inset;
        }
        overview_.textScale(homeScale_);
    }
    void rebuild() {
        files_.timeZone(settings_.zone());alerts_.timeZone(settings_.zone());
        if(child_!=Connections)connections_.answered();   // NODES OFF? left unanswered is a NO: it is not there to come back to.
        connections_.state(settings_.nodes(),settings_.bridge(),power_.nodes,power_.nodesMissing,power_.bridge,
                           settings_.nodes() && power_.nodesOn && power_.nodesMissing && power_.nodes>0 && !connectionAcceptPending_,power_.nodeScan,settings_.bridgeApp()==SettingsApp::BridgeApp::Biscuit,
                           settings_.sharePosition(),settings_.listenOnly(),wifidwell::label(settings_.wifiDwell()),settings_.takeAll(),notPaired_ && !manager_,nodesElsewhere());
        if(pairing_)pairing_->switches(settings_.nodes(),settings_.sharePosition());
        uploadRow();
        // The open section draws the header's symbols as they were when it was last made: make it
        // again when it is opened and when they have changed.
        if(open() && (headerMoved_ || child_!=headerFor_))open()->shellStatus({},0);
        headerFor_=child_;headerRedraw_=headerRedraw_ || headerMoved_;headerMoved_=false;
        using R=skateboard::Role;
        enum {NetworkCount,ProbeCount,DeviceCount,Unseen,ClientCount};
        auto print=[&](int slot,unsigned long value){std::snprintf(text_[slot].data(),text_[slot].size(),"%lu",value);};
        print(NetworkCount,recon_.networkTotal());print(ProbeCount,feeds_.probes?recon_.probeTotal():0);
        print(DeviceCount,feeds_.devices?recon_.deviceTotal():0);print(ClientCount,feeds_.clients?recon_.clientTotal():0);print(Unseen,alerts_.unseen());
        // The bar shows the current destination. A red Drive mark means the recorder is writing.
        using G=skateboard::Glyph;
        const auto stage=drive_.live().stage;
        const bool writing=stage==DriveReport::Writing;
        const bool driveBusy=drive_.requested() || drive_.waitingForFinish();
        navModel_.items={{{"HOME",BarHome,"",R::Count,G::Home,R::Count,&marks::home},
                          {"ALERTS",BarAlerts,"",R::Count,G::Bell,R::Count,&marks::alerts},
                          {"NEARBY",BarNearby,"",R::Count,G::Scan,R::Count,&marks::nearby},
                          {"DRIVE",BarDrive,"",R::Count,writing?G::Dot:G::Ring,writing?R::Danger:driveBusy?R::Warning:R::Count,writing?&marks::recOn:&marks::rec}}};
        navModel_.underline=false;
        navModel_.count=places;
        navModel_.selected=child_==Alerts && alerts_.radarOpen()?places:child_==Alerts?1:(nearbyOpen_ && (child_==Recon || child_==None))?2:(child_==Drive || (child_==Recon && fromDrive_))?3:!child_ && current_==Home?0:places;
        // The landing page: the worst thing near, three counts, the latest matches.
        {
            auto age=[](char* out,std::size_t room,unsigned seconds){if(seconds<120)std::snprintf(out,room,"%u s",seconds);else std::snprintf(out,room,"%u min",seconds/60);};
            auto& m=overviewModel_;m.fullWidthDetail=true;
            char ago[12];
            const uint8_t health=scanHealth();
            const bool unknownNode=health==4 && power_.nodesOn && radioNodes() && !power_.nodesMissing && power_.nodeScan==NodeScanState::Unknown;
            const char* healthDetail=(health&8)?"NO WATCHLIST":
                (health&7)==7?"WIFI / BLE / NODES":(health&7)==3?"WIFI / BLE":
                (health&7)==5?"WIFI / NODES":(health&7)==6?"BLE / NODES":
                (health&1)?"WIFI":(health&2)?"BLE":"NODES";
            if(topCount_) {
                // Every match is an alert, of one of three levels. The band names the worst one in
                // large letters and says its level under it: high fills the band red, medium
                // amber, and low leaves it quiet.
                const auto& worst=top_[0];const bool alert=worst.evidence>=2,warn=worst.evidence==1;
                char title[AlertsApp::titleRoom];std::snprintf(state_.data(),state_.size(),"%s",AlertsApp::titled(title,worst));
                age(ago,sizeof ago,uint32_t(nowMs_-worst.heardAtMs)/1000);
                if(worst.persistence)std::snprintf(detail_.data(),detail_.size(),"HIGH PERSISTENCE %s",ago);
                // An air alert's kind is its own word, which the large letters above already say: the small line names the radio.
                else std::snprintf(detail_.data(),detail_.size(),"%s %s %d dBm %s",alert?"HIGH":warn?"MEDIUM":"LOW",worst.matched==AlertsApp::ByAir?AlertsApp::rowRadio(worst.kind):worst.classic?"BT":worst.kind,worst.signal,ago);
                m.state=state_.data();m.detail=detail_.data();m.role=alert?R::Danger:warn?R::Warning:R::Muted;m.filled=alert || warn;m.glyph=alert?G::Warn:G::Bell;
                m.act="OPEN";m.action=HomeMatch;
            } else {
                const bool seen=!health && seenNear_;               // Acknowledged and still near is not CLEAR.
                if(seen)std::snprintf(detail_.data(),detail_.size(),"%lu STILL NEARBY",static_cast<unsigned long>(seenNear_));
                m.state=starting()?"STARTING":unknownNode?"UNKNOWN":health?"CHECK SCAN":seen?"ALL SEEN":"CLEAR";m.detail=health?healthDetail:seen?detail_.data():"NO RECENT MATCHES";m.role=starting() || unknownNode?R::Muted:health?R::Warning:seen?R::Text:R::Success;m.filled=false;m.glyph=starting() || unknownNode?G::None:health?G::Warn:G::Check;
                m.action=(health&8)?0:(health&3)?skateboard::Action(OpenChecks):
                         (health&4)?skateboard::Action(OpenNodes):seen?skateboard::Action(BarAlerts):0;
                if(notPaired_) {                                    // Before what the scan says: this is why no node comes, or no place.
                    m.state=manager_?LOOKOUT_SMALL " HANDHELD NOT PAIRED":"NOT PAIRED";m.detail=manager_?"IT HAS NO KEY":"PAIRED BOARDS NEARBY";
                    m.role=R::Warning;m.filled=false;m.glyph=G::Warn;m.action=SettingsApp::OpenPairing;
                }
                m.act=m.action?">":"";
            }
            const bool second=topCount_>1 && top_[1].evidence>=2;
            m.secondaryVisible=homeSecond();
            if(second && !m.secondaryVisible) {const std::size_t used=std::strlen(detail_.data());std::snprintf(detail_.data()+used,detail_.size()-used,"  +%lu MORE HIGH",static_cast<unsigned long>(moreHighs_+1));}
            secondaryKey_=m.secondaryVisible?top_[1].key:0;
            if(m.secondaryVisible) {
                const auto& other=top_[1];
                char title[AlertsApp::titleRoom];std::snprintf(secondaryName_.data(),secondaryName_.size(),"%s",AlertsApp::titled(title,other));
                age(ago,sizeof ago,uint32_t(nowMs_-other.heardAtMs)/1000);
                if(other.persistence)std::snprintf(secondaryDetail_.data(),secondaryDetail_.size(),"HIGH PERSISTENCE %s",ago);
                else std::snprintf(secondaryDetail_.data(),secondaryDetail_.size(),"HIGH %s %s",other.kind,ago);
                if(moreHighs_)std::snprintf(secondaryDetail_.data(),secondaryDetail_.size(),"+%lu MORE HIGH",static_cast<unsigned long>(moreHighs_));
                m.secondary={secondaryName_.data(),secondaryDetail_.data(),R::Danger,HomeSecondMatch};
            } else m.secondary={};
            // Under the band: the alerts not acknowledged, what is being heard now, and, where
            // there is room, whether each part is working. No lists: those are ALERTS and NEARBY.
            m.tilesCaption="";m.tileCount=2;
            // With the Wi-Fi sweep left to radio nodes, the scan is only as good as the nodes reporting.
            std::snprintf(nodeText_.data(),nodeText_.size(),"%u",static_cast<unsigned>(power_.nodes));
            const bool nodeTile=!(health&3) && ((health&4) || (!(health&8) && power_.nodesOn));
            const char* scanLabel=(health&3)==3?"WIFI + BLE":(health&1)?"WIFI":(health&2)?"BLE":
                nodeTile?"NODES":(health&8)?"WATCHLIST":"SCAN";
            const bool lostRadio=((health&1) && (power_.wifiPasses || power_.wifiFailed)) || ((health&2) && (power_.blePasses || power_.bleFailed));
            const char* scanIssue=(health&3)?(lostRadio?"LOST":"WAIT"):
                (health&4)?(power_.nodesMissing?"LOST":power_.wifiOwn && power_.nodeScan==NodeScanState::Stalled?"STALLED":!radioNodes()?"WAIT":power_.nodeScan==NodeScanState::Unknown?"UNKNOWN":
                    power_.nodeScan==NodeScanState::Starting?"STARTING":power_.nodeScan==NodeScanState::Stalled?"STALLED":"WAIT"):"NONE";
            // Nothing wrong and no Wi-Fi scan to have: the tile says which, in place of OK or a count of none.
            const bool noWifi=!health && wifiState()==ScanState::None;
            const bool ownWifi=!health && power_.wifiOwn;     // Its own scan, which has not the other band.
            m.tiles={{{noWifi || ownWifi?"WIFI":scanLabel,noWifi?"NO NODES":ownWifi?"2.4 ONLY":health?scanIssue:power_.nodesOn && !nodesElsewhere()?nodeText_.data():"OK",
                       noWifi || starting() || unknownNode?R::Muted:health?R::Warning:R::Success,noWifi || nodeTile?OpenNodes:(health&3)?OpenChecks:MenuBase+0},
                      {"DRIVE",drive_.live().label(),writing?R::Danger:driveBusy || drive_.live().card==0?R::Warning:R::Muted,BarDrive}}};
            // NOT PAIRED on the first tile, the same on either board: an alert has the band then, and a row of its own pushed the
            // foot of the page off the 4.3" board. How many nodes there are is in the header.
            if(notPaired_)m.tiles[0]={"PAIRING","NOT PAIRED",R::Warning,SettingsApp::OpenPairing};
            // With the phone bridge switched on, whether a phone is there and being sent to: on a
            // ride that is asked at a glance, and no other page says it without a tap.
            // Three tiles fit the wide screen; upright there is room for two, so it is the line over them.
            if(settings_.bridge()) {
                const char* phone=power_.bridge>=3?"SENDING":power_.bridge==2?"CONNECTED":"WAITING";
                if(size_.width>size_.height) {
                    m.tiles[2]={"PHONE",phone,power_.bridge>=2?R::Success:R::Warning,OpenNodes};
                    m.tileCount=3;
                } else {
                    std::snprintf(phoneLine_.data(),phoneLine_.size(),"PHONE %s",phone);
                    m.tilesCaption=phoneLine_.data();
                }
            }
            std::snprintf(oldHighText_.data(),oldHighText_.size(),"%lu",static_cast<unsigned long>(oldHighs_));
            auto figure=[&](int i,uint32_t n){std::snprintf(nowText_[i],sizeof nowText_[i],"%lu",static_cast<unsigned long>(std::min<uint32_t>(n,9999)));return nowText_[i];};
            // HIGH, MED and LOW were heard in the last minute, OLD HIGH before it. The last is also the way to its page.
            m.countsCaption="ALERTS";m.countCount=4;
            m.counts={{{"HIGH",figure(0,nowLevel_[2]),BarAlerts,nowLevel_[2]?R::Danger:R::Muted},{"MED",figure(1,nowLevel_[1]),BarAlerts,nowLevel_[1]?R::Warning:R::Muted},
                       {"LOW",figure(2,nowLevel_[0]),BarAlerts,nowLevel_[0]?R::Text:R::Muted},{"OLD HIGH",oldHighText_.data(),OldHighHistory,R::Muted}}};
            // A list this board does not keep says so, as its tile on NEARBY does. With a scan at
            // fault the counts under it are short: the line over them says which.
            auto near=[&](int i,const char* label,skateboard::Action open,const void* feed)->skateboard::OverviewCount {
                if(!feed)return {label,"-",0,R::Muted};
                return {label,figure(3+i,near_[i].count),open,R::Count};
            };
            const bool fault=health && !starting() && !unknownNode;
            std::snprintf(nowLine_.data(),nowLine_.size(),fault?"NOW  %s %s":"NOW",scanLabel,scanIssue);
            if(notPaired_)std::snprintf(nowLine_.data(),nowLine_.size(),"NOW  %s",manager_?LOOKOUT_SMALL " HANDHELD NOT PAIRED":"NOT PAIRED");
            m.moreCaption=nowLine_.data();m.moreRole=fault || notPaired_?R::Warning:R::Muted;m.moreCount=4;
            m.more={{near(0,"WI-FI",WifiBase,feeds_.networks),near(1,"BLE",BleBase,feeds_.devices),
                     near(2,"CLIENTS",WifiBase+6,feeds_.clients),near(3,"PROBES",WifiBase+1,feeds_.probes)}};
            // What is wanted without looking for it: a place marked, a drive begun or ended, the alerts read.
            using V=skateboard::Availability;
            m.buttonCount=3;
            // ACK ALL first and POI last.
            m.buttons={{{"ACK ALL",HomeAck,alerts_.unseen()?V::Available:V::Disabled},
                        {drive_.requested()?"STOP":"REC",HomeDrive,drive_.requested() || drive_.canStart()?V::Available:V::Disabled},
                        {"POI",HomePoi,drive_.canPoi()?V::Available:V::Disabled}}};
            m.rows=nullptr;m.rowCount=0;m.empty="";
        }
        // The two tile pages.
        if(current_==Menu) {
            // The radio's instruments, then things heard, then what was saved, then the board itself.
            // RADAR first.
            sectionTiles_={{{12,"RADAR",MenuBase+5},{5,"CHANNELS",WifiBase+2},{10,"SPECTRUM",MenuBase+3},{9,"CAPTURE",WifiBase+7},{7,"FIND",BarNearby},
                            {8,"HISTORY",BleBase+2},{3,"FILES",MenuBase+2},{1,"STATUS",MenuBase+0},{2,"SETTINGS",MenuBase+1},{11,"GLOSSARY",MenuBase+4}}};
            std::size_t tiles=10;
            if(!spectrumThere()){std::copy(sectionTiles_.begin()+3,sectionTiles_.end(),sectionTiles_.begin()+2);--tiles;}
            if(!alerts_.radarThere()){std::copy(sectionTiles_.begin()+1,sectionTiles_.end(),sectionTiles_.begin());--tiles;}
            sectionMenuModel_={"",sectionTiles_.data(),tiles};
        } else {
            sectionTiles_={{{1,"WI-FI",WifiBase,text_[NetworkCount].data()},{2,"BLE",BleBase,text_[DeviceCount].data()},
                            {6,"CLIENTS",WifiBase+6,text_[ClientCount].data()},{3,"PROBES",WifiBase+1,text_[ProbeCount].data()}}};
            sectionMenuModel_={"",sectionTiles_.data(),4};
        }
        // A missing listener is unavailable. The catalog receives an empty live store so
        // its standalone fixture fallback cannot be used by this product.
        for(auto& tile:sectionTiles_)if((tile.action==WifiBase+1 && !feeds_.probes) || (tile.action==WifiBase+6 && !feeds_.clients) || (tile.action==WifiBase+7 && !recon_.capturesForReal()) || (tile.action==BleBase && !feeds_.devices)) {
            tile.figure="NONE";tile.state=skateboard::Availability::Unavailable;
        }
        // Suppress a detection banner on Home only when the main band shows that
        // exact entry in either persistent warning, or the group it is one of. Other notices remain visible.
        const bool onHome=!child_ && current_==Home;
        const bool mapped=mappedShown();banner_.outlined(mapped);
        const auto& n=bannerNotice_=inFront();
        bannerModel_.visible=mapped || (alertShowing() && !homeSays(n));
        overviewModel_.inset=bannerModel_.visible && onHome?skateboard::bannerBounds(size_).h:0;
        fitHome();
        bannerOld_=false;
        if(mapped){bannerModel_.title=mappedBar_.title();bannerModel_.message=mappedBar_.message();bannerModel_.role=skateboard::Role::Accent;}
        else if(bannerModel_.visible){bannerModel_.title=n.title;bannerModel_.message=n.message;bannerModel_.role=n.role;
            if(n.tag) {
                uint32_t age=0;bool found=false;
                auto find=[&](const auto* store,uint32_t stamped) {
                    if(!store)return;const auto lease=store->acquire();if(!lease)return;
                    for(std::size_t i=0;i<lease->count;++i)if(lease->rows[i].id==(n.tag&0x3fffffffu)) {
                        age=uint32_t(nowMs_-stamped)/1000+lease->rows[i].lastSeconds;found=true;break;
                    }
                };
                if(told::keyed(n.tag) || airalert::keyed(n.tag) || ToldThings::keyed(n.tag) || things_.client(n.tag)) {
                    // What a manager told: as old as its telling. What the air told: as old as its last frame. Neither
                    // is a table's row; an air key has the Bluetooth table's bit set, and looked for there it was
                    // never found, so a flood still running was painted NOT RECENT. And one of the holder's that two
                    // tables may hold: as old as the later hearing.
                    for(std::size_t i=0;i<heldCount_ && !found;++i)if(held_[i].alert.key==n.tag){age=airalert::since(nowMs_,held_[i].alert.heardAtMs)/1000;found=true;}
                    if(const auto* row=found?nullptr:alerts_.findMatch(n.tag)){age=airalert::since(nowMs_,row->heardAtMs)/1000;found=true;}   // Told this tick, listed before it is kept.
                }
                else if(n.tag&0x80000000u)find(feeds_.devices,alertDeviceAt_);
                else if(n.tag&0x40000000u)find(feeds_.probes,alertProbeAt_);
                else find(feeds_.networks,alertNetworkAt_);
                if(!found || age>=AlertsApp::recentMs/1000) {
                    bannerOld_=true;
                    if(found){char ageText[12];skateboard::lastHeardAge(ageText,sizeof ageText,age);
                        std::snprintf(bannerAge_,sizeof bannerAge_,"LAST HEARD %s",ageText);}
                    else std::snprintf(bannerAge_,sizeof bannerAge_,"NOT RECENT");
                    bannerModel_.message=bannerAge_;bannerModel_.role=skateboard::Role::Muted;
                }
            }
        }
        bannerModel_.action=mapped?DismissMapped:joinNoticeAtFront()?DismissNodeJoins:
            n.act==OpenNoticeMatch?OpenNoticeMatch:
            n.act==SettingsApp::OpenPairing?skateboard::Action(SettingsApp::OpenPairing):DismissAlert;
        static constexpr const char* titles[]={"","LOOKOUT","NEARBY","MENU"};
        frameModel_.title=titles[current_];
        frameModel_.titleMark=current_==Home?&marks::name:nullptr;   // The landing page carries the drawn name,
        frameModel_.chipScale=current_==Home?static_cast<uint8_t>(std::max(3,settings_.theme().textScale+1)):0;   // and a larger menu mark beside it.
        frameModel_.tabCount=0;
        frameModel_.back=current_!=Home;                         // On the landing page the button is the menu.
        frameModel_.navigate=current_==Home?OpenMenu:Navigate;
        {const auto& now=handheld::headerSymbols();frameModel_.indicators={{{},now[0],now[1],now[2],now[3],now[4]}};}
        frameModel_.status={};
        frameModel_.primary=skateboard::ControlModel{nullptr,0};
    }
    struct Watched {uint32_t generation=0;uint16_t hit=0;uint32_t atMs=0;};      // atMs: when the last table was looked at.
    // THE RULE for the holder's own list (MY LIST): the line of notices is Lookout's own, and is as it would be with no list of his.
    //   A row on his list is tried against Lookout's list alone, and that decides its place in the line, its level there and its time.
    //   What that list made of it stands for as long as the row does, as the table's own mark does (told_things.h).
    //   Being his changes one thing: its words are MY LIST.
    //   What is his and has no place in the line has the bar while the line is empty (own_bar.h).
    //   A thing sounds and lights the screen once each time it is told, whichever list has it first (told_things.h). One that both
    //   lists have, and that Lookout's tells again after two minutes, sounds again as it does with no list, though CLIENTS had it all the while.
    //   Where room runs out, in ALERTS (hold), on a saved drive (drive_route.h), in what is remembered of another board's telling
    //   (Relayed) and on the way to that board (told_alerts.h, drone_sayer.h), what is his alone gives way first and takes nothing of Lookout's.
    // So nothing of Lookout's own is told later, weaker, for shorter or not at all for a list of his.
    // One for the line: `entry` is of Lookout's own list, 0 for one that another board named and this one cannot. Of two alike the
    // newer goes by the row's id: a list of his numbers the hits otherwise, and gave the bar to the other of the two.
    struct ForLine {uint32_t id=0;uint16_t entry=0;uint32_t key=0;uint8_t level=0,maker=0;bool truck=false,stays=false,his=false;const char* word=nullptr;ToldThings::One* one=nullptr;};
    // One notice per new table: highest eligible level, newest row within that level.
    // FIND on a Classic device that is on no alert: its reading is the list's, as each new one comes.
    uint32_t classicRead_=0;
    void readClassicTarget() {
        uint8_t target[6];
        if(child_!=Alerts || !feeds_.devices || !alerts_.findClassicTarget(target) || feeds_.devices->lastGeneration()==classicRead_)return;
        const auto lease=feeds_.devices->acquire();if(!lease)return;
        classicRead_=lease.generation();
        for(std::size_t i=0;i<lease->count;++i)if(!std::memcmp(lease->rows[i].address,target,6))
            {alerts_.classicHeard(lease->rows[i].signal,nowMs_-uint32_t(lease->rows[i].lastSeconds)*1000);huntMoved_=true;return;}
    }
    template <typename Store> void noticeWatched(const Store& store,Watched& seen,uint32_t keySpace) {
        if(!feeds_.watchlist)return;
        const auto lease=store.acquire();
        if(!lease || lease.generation()==seen.generation)return;
        seen.generation=lease.generation();const uint32_t before=seen.atMs;seen.atMs=nowMs_;
        // Remember every new hit, including suppressed ones, so changing settings cannot replay it.
        uint16_t newest=seen.hit;const uint8_t minimum=settings_.alertMinimum();const auto& list=*feeds_.watchlist;
        recon::Watchlist plain=list;plain.own=nullptr;                                     // Lookout's own list alone.
        using Trucks=trucks::TruckGroup;auto& group=alerts_.trucks();const auto radio=ToldThings::radio(keySpace);
        ForLine chosen{};std::array<ForLine,trucks::makers> firsts{};uint8_t loud=0;        // Each maker's first, said or not. `loud`: the highest level of those that have not sounded.
        std::size_t stay=lease->count;uint16_t stayEntry=0;
        struct His {uint16_t hit=0;uint32_t key=0;} alone{},both{};bool hisLoud=false;       // The newest of his: with no place in the line, and with one.
        for(std::size_t i=0;i<lease->count;++i) {
            const auto& r=lease->rows[i];
            if(r.hit>newest)newest=r.hit;
            const bool waits=!r.hit && list.alertAfterMinutes(r.watch);   // Told once it has stayed: since when is kept, for a list of his that is read later.
            if(!r.hit && !waits)continue;
            const uint8_t* address=addressOf(r);const uint32_t heardAt=nowMs_-uint32_t(r.lastSeconds)*1000;
            const bool his=list.isOwn(r.watch),fresh=r.hit>seen.hit;
            if((his || waits) && !fresh && int32_t(heardAt-before)<0)continue;       // Not heard since the last table: nothing new of it.
            // What Lookout's own list makes of it, and whether that is news: the table says so of a row it marked by that list.
            // One that is his, or was, is kept account of here. With no place for it there, it is his alone.
            const uint16_t tried=his?triedBy(plain,r,keySpace):r.watch;
            auto* one=things_.heard(radio,address,heardAt,fresh || his || waits,tried && (list.tier(tried)!=recon::watchCorroborate || list.alertAfterMinutes(tried)));
            if(one)ToldThings::marked(*one,plain,r.id,heardAt,tried,!his && r.hit,his || one->was,[&]{return along(r,keySpace);});
            const bool here=his || (one && one->was);
            const uint8_t level=here?one?ToldThings::level(*one,plain):0:waits?0:list.tier(r.watch)==recon::watchWarn?1:2;
            const uint16_t entry=!level?0:here?one->mark:r.watch;const bool stays=list.alertAfterMinutes(entry)!=0;
            const bool news=one && ToldThings::raised(*one,heardAt,fresh,level,stays),raised=here?news:fresh;
            if(waits && !here)continue;
            const bool truck=entry && trucks::grouped(list.label(entry));
            const uint8_t maker=truck?trucks::maker(list.label(entry)):0;
            // A row left from long ago. Its seconds stop at eighteen hours, and would then move on with the clock as if heard.
            if(truck && !raised && r.lastSeconds>=trucks::quietMs/1000)continue;
            // One of his that asks for networks keeps the key it was first told by, which may be a client's.
            if(one && !(one->his && radio==ToldThings::Client))one->key=r.id | keySpace;
            const uint32_t key=one?one->key:r.id | keySpace;
            const bool mine=alerts_.mine().has(address);bool sayIt=false;
            const bool place=(truck || raised) && familyOn(entry) && !mine && [&] {
                // Every new one is counted for the trip, whatever TELL ME lets through.
                const bool warn=level<2;Trucks::News what=Trucks::News::First;
                if(truck) {
                    // Looked at in every table, new or not: its stay is read from its times, since the detector raises
                    // a row again only after two minutes away and never one heard all the while (truck_group.h).
                    what=group.heard(address,heardAt,raised,maker);
                    if(group.due(address)) {
                        if(minimum>=2)group.hush(address);                    // TELL ME: listed as one that stayed, not said aloud, and not later.
                        if(stay==lease->count){stay=i;stayEntry=entry;}       // Raised in this table too, it is still said on once, as a stay.
                        return false;
                    }
                }
                sayIt=raised;                                                  // A board that manages says it on (told_alerts.h).
                if(what!=Trucks::News::First)return false;                     // One more of the group: counted, and no notice.
                if(managerToldLately(address,level,truck?trucks::awayMs-trucks::roundMs:AlertsApp::ackEndsMs))return false;   // A manager told of it already: once is enough.
                if(minimum>=2 || (warn && minimum>=1)){if(truck)group.told(maker);return false;}
                if(!truck || his) {                                            // A truck sounds as it is told, below: beside another alert it is not.
                    const bool sounds=!one || ToldThings::sounds(*one,his?2:level);
                    if(!his || sounds || stays)loud=std::max(loud,his?uint8_t(2):level);
                }
                const ForLine it{r.id,entry,key,level,maker,truck,stays,his,nullptr,one};
                if(truck && r.id>firsts[maker].id)firsts[maker]=it;
                // The worst of the table, and of those alike the newest; but a truck never in place of anything else.
                if(!chosen.level || level>chosen.level || (level==chosen.level && (chosen.truck!=truck?chosen.truck:r.id>chosen.id)))chosen=it;
                return true;
            }();
            const bool hisNews=his && fresh && (!one || !one->raised || one->away);
            if(his && one){one->his=one->was=true;if(one->later)one->joined=false;if(hisNews)one->raised=r.hit;}
            if(toldOn_ && (sayIt || (hisNews && !mine)))sayOn(r,keySpace,sayIt?entry:0,his,one && one->channel?one->channel:channelOf(r));
            if(!hisNews || mine || minimum>=2 || managerToldHis(address))continue;
            if(place){if(r.hit>both.hit)both={r.hit,key};continue;}
            if(!one || one->sounded<2)hisLoud=true;
            if(one)one->sounded=2;
            if(r.hit>alone.hit)alone={r.hit,key};
        }
        seen.hit=newest;
        // One to a table: a manager has few places for what it says on, and a lot full of trucks would take them all.
        if(stay<lease->count)truckStays(lease->rows[stay],keySpace,stayEntry);
        if(chosen.level) {
            makeWay(chosen.level<2,chosen.truck);
            const auto told=[&](const ForLine& it){group.told(it.maker);if(!it.his){loud=std::max(loud,it.level);if(it.one)ToldThings::sounds(*it.one,it.level);}};
            if(chosen.truck)told(chosen);                                      // Only once it is the one said: a first beside another alert is left to the next truck.
            post(chosen,loud);if(chosen.key==both.key)both={};
            // A first of another maker's in the same table has a bar of its own behind it: left to that maker's next truck,
            // one that kept beside this one was not told of until its ten minutes were up.
            if(chosen.truck)for(uint8_t m=0;m<trucks::makers;++m)if(m!=chosen.maker && firsts[m].id) {
                told(firsts[m]);post(firsts[m],loud);if(firsts[m].key==both.key)both={};
            }
        }
        if(both.hit>alone.hit)alone=both;
        if(alone.key)tellOwn(alone.key,hisLoud);
    }
    // One of Lookout's own takes its place in the line. `loud`: the level it sounds at, or 0.
    void post(const ForLine& it,uint8_t loud) {
        const bool warn=it.level<2;
        const bool in=notices_.post(it.his?skateboard::core::OwnWatch::label:it.word?it.word:feeds_.watchlist->label(it.entry),warn?"MED ALERT":it.stays?"NEAR AGAIN":"HIGH ALERT",
                                    warn?skateboard::Role::Warning:skateboard::Role::Danger,OpenNoticeMatch,it.key);
        // TELL ME decides what raises the bar and a sound: warns and alerts, alerts only, or nothing.
        if(loud)++(loud<2?warnsTold_:alertsTold_);else if(in)--unposted_;
        if(it.truck && !warn)truckBar(it.key);
        if(it.his){if(in)own_.drop(it.key);else{own_.tell(it.key);if(loud)++unposted_;}}      // It has one bar; and with no room in the line, his own.
    }
    // One of the holder's own that has no place in the line.
    void tellOwn(uint32_t key,bool loud) {own_.tell(key);if(loud){++alertsTold_;++unposted_;}}
    // The holder's own list against CLIENTS (told_things.h): of each new table, what was heard since the last one was looked
    // at, to a second or so. Told as one of his in another table is, and Lookout's own list is not tried. A row left from
    // before that is not looked at: with a changed list it would tell of what has gone.
    void noticeClients() {
        const auto* own=feeds_.watchlist?feeds_.watchlist->own:nullptr;
        if(!feeds_.clients || !own)return;
        const auto lease=feeds_.clients->acquire();
        if(!lease || lease.generation()==clientWatch_.generation)return;
        clientWatch_.generation=lease.generation();const uint32_t before=clientWatch_.atMs;clientWatch_.atMs=nowMs_;
        if(!own->sum())return;
        uint32_t key=0;bool loud=false;
        for(std::size_t i=0;i<lease->count;++i) {
            const auto& r=lease->rows[i];const uint32_t heardAt=nowMs_-uint32_t(r.lastSeconds)*1000;
            if(int32_t(heardAt-before)<0 || !own->address(r.address))continue;
            auto* const known=things_.heard(ToldThings::Client,r.address,heardAt,true);
            if(!known)continue;                                            // More of his about than there are places: told_things.h.
            auto& one=*known;
            if(!one.key)one.key=r.id | ToldThings::keySpace;
            one.his=one.was=true;if(one.later)one.joined=true;
            if(r.service && r.service<=177)one.channel=static_cast<uint8_t>(r.service);     // A client's row has the channel it was heard on where a Bluetooth device's has a service.
            if(one.raised && !one.away)continue;
            one.raised=things_.number();
            alertsListed_=false;                                           // Its row is listed for being known here.
            recon::DeviceRow row=r;row.watch=feeds_.watchlist->ownNumber();row.hit=one.raised;
            if(ownClient_)ownClient_(ownClientContext_,row,row.watch);
            if(alerts_.mine().has(r.address))continue;
            if(toldOn_)sayOn(row,ToldThings::keySpace,0,true,one.channel);
            if(settings_.alertMinimum()>=2 || managerToldHis(r.address))continue;
            if(one.sounded<2)loud=true;
            one.sounded=2;key=one.key;
        }
        if(key)tellOwn(key,loud);                                          // One notice for each new table, as of the others.
    }
    // A truck that has stayed: a line of its own from now on, and a board that manages says it on again.
    template<class Row> void truckStays(const Row& r,uint32_t keySpace,uint16_t entry) {
        alerts_.trucks().stays(addressOf(r));alerts_.trucks().say(addressOf(r));alertsListed_=false;
        if(toldOn_)sayOn(r,keySpace,entry,feeds_.watchlist->isOwn(r.watch),channelOf(r));
    }
    // Its notice, once the list has its row and no other notice is up or waiting: trucks parked all round reach
    // their ten minutes together, and one after the other they filled the queue, so that a police camera's bar came
    // most of a minute late or never. The row is looked up now, not when it stayed: tables number rows anew.
    void tellStays() {
        auto& group=alerts_.trucks();
        if(settings_.alertMinimum()>=2){group.hushAll();return;}
        if(!notices_.empty() || !alertsListed_)return;
        while(const uint8_t* address=group.next()) {
            const AlertsApp::LiveAlert* row=nullptr;
            for(std::size_t i=0;i<heldCount_;++i) {
                const auto& h=held_[i].alert;
                if(h.persistence && truckRow(h) && familyOn(held_[i].watch) && std::equal(address,address+6,h.address) &&
                   (!row || int32_t(h.heardAtMs-row->heardAtMs)>0))row=&h;
            }
            for(std::size_t i=0;!row && alerts_.listed(i);++i) {               // One the kept rows had no place for.
                const auto* a=alerts_.listed(i);
                if(a->persistence && truckRow(*a) && std::equal(address,address+6,a->address))row=a;
            }
            group.said(address);
            if(!row || alerts_.stillSeen(*row))continue;                      // Switched off, or acknowledged while it waited.
            ++alertsTold_;truckBar(row->key);own_.drop(row->key);
            notices_.post(row->why,"NEAR AGAIN",skateboard::Role::Danger,OpenNoticeMatch,row->key);
            return;
        }
    }
    // The bar of one of the holder's own: up while the line is empty, or waits under a mapped reader's bar. That one runs as it would
    // with no list of his, and his lies over it, unless Home says his: taken away for his, it let a plain notice have the bar before the next alert.
    // One of his that waits is passed over once it is acknowledged or made his own, or TELL ME says nothing aloud.
    bool ownShown() const {return own_.up() && (mappedBar_.up()?!homeSays(ownNotice()):notices_.empty());}
    skateboard::Notice ownNotice() const {return notice(skateboard::core::OwnWatch::label,"HIGH ALERT",skateboard::Role::Danger,own_.key());}
    bool stepOwn() {
        while(const uint32_t key=own_.waits()) {
            const auto* row=noticed(key);
            if(settings_.alertMinimum()<2 && !(row && row->seen))break;
            own_.drop(key);
        }
        return own_.step(notices_.empty() || mappedBar_.up(),nowMs_);
    }
    // Whether a tracker has come along by more than the clock (the Bluetooth table's onStaying).
    bool along(const recon::NetworkRow&,uint32_t) const {return false;}
    bool along(const recon::DeviceRow& r,uint32_t keySpace) const {return keySpace==0x80000000u && feeds_.cameAlong && feeds_.cameAlong(nullptr,r);}
    // The entry a row would be marked by, by this list.
    static uint16_t triedBy(const recon::Watchlist& list,const recon::NetworkRow& r,uint32_t) {return NetworkKind::match(list,r);}
    static uint16_t triedBy(const recon::Watchlist& list,const recon::DeviceRow& r,uint32_t keySpace) {
        return keySpace==0x40000000u?ProbeKind::match(list,r):DeviceKind::match(list,r);
    }
    // Before every bar of Lookout's own list or from the air, a MED's too: a truck's makes way for the next alert. It has
    // sounded and has its row, and police gear raised two seconds after it waited eight more behind it. A pack's first gives
    // way to a HIGH alone, a stay to any.
    void makeWay(bool warn,bool truck) {
        if(TruckBar* bar=frontTruck())if(!std::strcmp(notices_.front().message,"NEAR AGAIN") || (!warn && !truck))passTruck(*bar);
        if(warn || truck)return;                               // Not for a MED: a HIGH may still come.
        while(TruckBar* bar=frontTruck())passTruck(*bar);
        for(auto& bar:truckBars_)if(bar.key)bar.passed=true;   // Behind another bar: passed over when it comes to the front.
    }
    // The trucks' bars that are up or waiting, by their rows: two makers can each have one. No more than the queue holds.
    struct TruckBar {uint32_t key=0;bool passed=false;};
    // One of the holder's own that goes so before it has been up four seconds has its own bar after.
    void passTruck(TruckBar& bar) {
        const auto n=notices_.front();const bool read=barShowing_ && barFront_==notices_.revision()-static_cast<uint32_t>(notices_.size()) && nowMs_-barSince_>=OwnBar::enoughMs;
        notices_.pop();bar=TruckBar{};
        if(!read && !own_.waits() && !std::strcmp(n.title,skateboard::core::OwnWatch::label))own_.tell(n.tag);
    }
    TruckBar* frontTruck() {
        if(!notices_.empty() && notices_.front().act==OpenNoticeMatch)for(auto& bar:truckBars_)if(bar.key && bar.key==notices_.front().tag)return &bar;
        return nullptr;
    }
    void truckBar(uint32_t key) {
        TruckBar* free=nullptr;
        for(auto& bar:truckBars_){if(bar.key==key){bar.passed=false;return;}if(!free && !bar.key)free=&bar;}
        if(free)*free={key,false};
    }
    // The row a notice is about. One a manager told is left out of the list once this board has heard the same thing
    // itself, which can be while its notice is up: it is this board's row then.
    const AlertsApp::LiveAlert* noticed(uint32_t key) const {
        if(const auto* match=alerts_.findMatch(key))return match;
        for(std::size_t i=0;i<heldCount_;++i)if(held_[i].alert.relayed && held_[i].alert.key==key)return alerts_.findOwn(held_[i].alert);
        return nullptr;
    }
    // And how its row is listed: in the words a tracker that stayed has. Its number is its stay's, not the
    // detector's: going out of earshot for two minutes and coming back is still the one stay.
    // A truck's row by its words, or by the group's for one that is on the holder's list too.
    bool truckRow(const AlertsApp::LiveAlert& a) const {return a.evidence>=2 && (trucks::grouped(a.why) || (a.matched==AlertsApp::ByOwnList && alerts_.trucks().stayed(a.address)));}
    void truckStay(AlertsApp::LiveAlert& a,const uint8_t address[6]) const {
        const auto& group=alerts_.trucks();
        if(!group.stayed(address))return;
        a.persistence=true;a.stayMinutes=trucks::stayMinutes;a.raised=group.stayNumber(address);
    }
    // The air events (src/air_alerts.h) tell the same way a table match does: one notice per occurrence, at the
    // event's own level, with the key that opens it. A later frame of the same episode is not told again.
    void tellAir() {
        if(!feeds_.air)return;
        const uint8_t minimum=settings_.alertMinimum();
        airalert::Findings::Event ev[airalert::Findings::maxEvents];
        const std::size_t m=feeds_.air->events(ev,airalert::Findings::maxEvents,nowMs_);
        for(std::size_t i=0;i<m;++i) {
            const auto& e=ev[i];
            if(!airSwitch(e.label) || alerts_.mine().has(e.address))continue;
            if(!std::strcmp(e.label,airalert::floodWord))floodedHere(e.address,e.heardAtMs);
            if(toldOn_ && airSaidOn_.fresh(e.key,e.raised)){auto on=e;floodedNetwork(on);toldOn_(toldContext_,told::fromAir(on));}   // A board that manages says it on, once.
            if(managerToldLately(e.address,e.evidence)){airTold_.fresh(e.key,e.raised);continue;}    // A manager told of it already.
            const bool warn=e.evidence<2;                  // A medium (Pwnagotchi, twin) warns; a high (flood) alerts.
            if(minimum>=2 || (warn && minimum>=1))continue; // TELL ME: alerts only, or nothing.
            if(!airTold_.fresh(e.key,e.raised))continue;     // Told once per episode, not every frame.
            makeWay(warn,false);
            if(warn){++warnsTold_;notices_.post(e.label,"MED ALERT",skateboard::Role::Warning,OpenNoticeMatch,e.key);}
            else {++alertsTold_;notices_.post(e.label,"HIGH ALERT",skateboard::Role::Danger,OpenNoticeMatch,e.key);}
        }
    }
    // The floods this board itself last had live, and when each was last heard: heardHere().
    struct FloodHere {uint8_t address[6]{};uint32_t atMs=0;bool used=false;};
    std::array<FloodHere,airalert::Findings::floodSlots> floodsHere_{};
    void floodedHere(const uint8_t address[6],uint32_t heardAtMs) {
        FloodHere* pick=&floodsHere_[0];
        for(auto& f:floodsHere_)if(f.used && std::equal(address,address+6,f.address)){f.atMs=heardAtMs;return;}
        for(auto& f:floodsHere_) {
            if(!f.used){pick=&f;break;}
            if(int32_t(f.atMs-pick->atMs)<0)pick=&f;
        }
        std::copy(address,address+6,pick->address);pick->atMs=heardAtMs;pick->used=true;
    }
    // Which network a flood is aimed at, from the list of networks: its name, and the channel it says it is on, where a radio
    // beside that channel hears the frames too. One not on the list keeps its address and the channel it was heard on.
    void floodedNetwork(airalert::Findings::Event& e) const {
        if(!feeds_.networks || std::strcmp(e.label,airalert::floodWord))return;
        const auto lease=feeds_.networks->acquire();
        if(!lease)return;
        for(std::size_t i=0;i<lease->count;++i) {
            const auto& r=lease->rows[i];
            if(std::memcmp(addressOf(r),e.address,6))continue;
            std::snprintf(e.name,sizeof e.name,"%s",r.name);if(channelOf(r))e.channel=channelOf(r);
            return;
        }
    }
    // The ALERTS section's list: every marked row of every table, alerts before corroborating
    // matches, then strongest first. Redone when a table is new.
    // Whether the settings page has this entry's family switched on. An entry in no family always is.
    bool familyOn(uint16_t watch) const {
        if(!watch || !feeds_.families || watch>feeds_.familyCount)return true;
        const auto& v=settings_.values();
        switch(feeds_.families[watch-1]) {
        case family::Cameras: return v.cameras;
        case family::Trackers: return v.trackers;
        case family::Drones: return v.droneId;
        case family::Vehicles: return v.vehicles;
        case family::Toys: return v.toys;
        case family::Gear: return v.gear;
        default: return true;
        }
    }
    // What an entry of the list goes by, from its place in it.
    uint8_t matchedBy(uint16_t watch) const {
        const auto& w=*feeds_.watchlist;const std::size_t n=watch;
        if(w.isOwn(watch))return AlertsApp::ByOwnList;
        uint8_t matched=n<=w.count?AlertsApp::ByMaker:n-w.count<=w.bleCount?AlertsApp::ByBluetooth:
                        n-w.count-w.bleCount<=w.nameCount?(w.names[n-w.count-w.bleCount-1].flag?AlertsApp::ByBroadcast:AlertsApp::ByNetworkName):AlertsApp::ByUnknown;
        if(matched==AlertsApp::ByBluetooth) {
            const auto& rule=w.ble[n-w.count-1];
            if((rule.nameStarts[0] || rule.nameShape) && rule.company==recon::noCompany && !rule.service && rule.makerData==0xffff)
                matched=AlertsApp::ByBleName;
        }
        return matched;
    }
    // --- A manager's alerts (told_alerts.h).
    // Which entry of this board's list one of them is: its place in the sender's list means here what it
    // meant there only when the two lists have the same sum. 0: none this board can name.
    // The holder's own list has one number for all of it, whatever the sums, on a board that has such a list.
    uint16_t toldEntry(const skateboard::core::nodelink::Alert& in,uint16_t list) {
        if(feeds_.watchlist && told::ofHis(in) && feeds_.watchlist->ownNumber())return feeds_.watchlist->ownNumber();
        return listEntry(in,list);
    }
    uint16_t listEntry(const skateboard::core::nodelink::Alert& in,uint16_t list) {
        if(!feeds_.watchlist || (in.marks&skateboard::core::nodelink::AlertOffList) || in.entry==skateboard::core::OwnWatch::onLink)return 0;
        if(!list || list!=listSum())return 0;
        const auto& w=*feeds_.watchlist;
        return in.entry && in.entry<=w.count+w.bleCount+w.nameCount?in.entry:0;
    }
    // A list's row as the frame has it, handed to whoever says it on: `entry`, what Lookout's own list raised it by, or 0, and
    // whether it is on the holder's.
    template<class Row> void sayOn(const Row& r,uint32_t keySpace,uint16_t entry,bool his,uint8_t channel) {
        namespace link=skateboard::core::nodelink;
        link::Alert a;const bool warn=entry && feeds_.watchlist->tier(entry)==recon::watchWarn;
        a.level=!entry?told::HisLevel:warn && !his?link::AlertWarn:link::AlertHigh;
        a.radio=keySpace==0x80000000u?link::AlertBluetooth:keySpace?link::AlertWifiClient:link::AlertWifi;
        a.marks=(randomAddress(r)?link::AlertRandomAddress:0)|(classicRow(r)?link::AlertClassic:0);
        if(his && entry)a.marks|=told::OnHisList|(warn?told::MedOnLookouts:0);
        a.entry=entry?entry:skateboard::core::OwnWatch::onLink;
        std::copy(addressOf(r),addressOf(r)+6,a.address);a.signal=r.signal;a.channel=channel;
        std::snprintf(a.name,sizeof a.name,"%s",r.name);
        toldOn_(toldContext_,a);
    }
    // Whether this board alerts on that address already by its own hearing, at that level or above, and
    // heard it within the time an acknowledgement lasts: a list's row, held or live, or the air's.
    // What the air told counts for a minute after it was last heard, and only against a telling of that same thing, `word` being the air's
    // word for what the manager told and null for a list's match. The row kept of it does not count: the
    // list's detector waits two minutes before it warns again, but a flood's next time can begin sooner,
    // and with the kept row counted a handheld was not told of one only the manager heard.
    // Nor does a flood heard here say anything of a camera the manager matched at that network's address.
    // A row of the holder's own list counts at the level Lookout's own list has told it at (told_things.h): 0 for one that is his
    // alone. With `whole`, asked of one that is his, it counts as the HIGH it is.
    bool heardHere(const uint8_t address[6],uint8_t evidence,const char* word,bool whole=false) const {
        const auto level=[&](const AlertsApp::LiveAlert& h) {
            if(whole || h.matched!=AlertsApp::ByOwnList)return h.evidence;
            const auto* one=things_.find(h.ble?ToldThings::Bluetooth:std::strcmp(h.kind,"WIFI")?ToldThings::Client:ToldThings::Network,h.address);
            return one?one->place:uint8_t(0);
        };
        for(std::size_t i=0;i<heldCount_;++i) {
            const auto& h=held_[i].alert;
            if(!h.relayed && h.matched!=AlertsApp::ByAir && std::equal(address,address+6,h.address) && level(h)>=evidence && familyOn(held_[i].watch) &&
               int32_t(nowMs_-h.heardAtMs)<int32_t(AlertsApp::ackEndsMs))return true;
        }
        // A flood of this board's own is over ten seconds after its last frame, but a manager's nodes come by its channel
        // later and go on telling of it: for as long as they may (handedQuietMs) it is the one told here.
        if(word && !std::strcmp(word,airalert::floodWord) && airSwitch(word))
            for(const auto& f:floodsHere_)if(f.used && std::equal(address,address+6,f.address) && airalert::since(nowMs_,f.atMs)<airalert::Findings::handedQuietMs)return true;
        if(word && feeds_.air && airSwitch(word)) {
            airalert::Findings::Event ev[airalert::Findings::maxEvents];
            const std::size_t m=feeds_.air->events(ev,airalert::Findings::maxEvents,nowMs_);
            for(std::size_t i=0;i<m;++i)if(ev[i].evidence>=evidence && !std::strcmp(ev[i].label,word) && std::equal(address,address+6,ev[i].address))return true;
        }
        return false;
    }
    // The last few a manager told, so that this board's own hearing of one soon after is not told again: the level Lookout's own
    // list gave each, and whether it was told as one of the holder's.
    // Those that had a place in the line, and in a room of their own those that were only the holder's: a street of his does not
    // make this board forget a camera it was told of, and tell it again.
    struct Relayed {uint8_t address[6]{};uint8_t level=0;bool his=false;uint32_t atMs=0;bool used=false;};
    struct RelayedRoom {
        std::array<Relayed,8> last{};std::size_t at=0;
        void add(const uint8_t address[6],uint8_t level,bool his,uint32_t atMs) {
            Relayed& r=last[at];at=(at+1)%last.size();
            std::copy(address,address+6,r.address);r.level=level;r.his=his;r.atMs=atMs;r.used=true;
        }
    };
    std::array<RelayedRoom,2> relayed_{};
    bool managerToldLately(const uint8_t address[6],uint8_t level,uint32_t within=AlertsApp::ackEndsMs) const {
        for(const Relayed& r:relayed_[0].last)
            if(r.used && r.level>=level && std::equal(address,address+6,r.address) && int32_t(nowMs_-r.atMs)<int32_t(within))return true;
        return false;
    }
    bool managerToldHis(const uint8_t address[6]) const {
        for(const auto& room:relayed_)for(const Relayed& r:room.last)
            if(r.used && r.his && std::equal(address,address+6,r.address) && int32_t(nowMs_-r.atMs)<int32_t(AlertsApp::ackEndsMs))return true;
        return false;
    }
    ToldOn toldOn_=nullptr;void* toldContext_=nullptr;uint16_t listSum_=0;
    OwnClient ownClient_=nullptr;void* ownClientContext_=nullptr;
    airalert::AirEpisodes airSaidOn_{};                 // So what the air tells is said on once for each time, whatever TELL ME is.
    static bool randomAddress(const recon::NetworkRow&) {return false;}
    static bool randomAddress(const recon::DeviceRow& row) {return row.random;}
    static bool classicRow(const recon::NetworkRow&) {return false;}
    static bool classicRow(const recon::DeviceRow& row) {return skateboard::core::DeviceKind::classicOnly(row);}
    static const uint8_t* addressOf(const recon::NetworkRow& r) {return r.bssid;}
    static uint8_t channelOf(const recon::NetworkRow& r) {return r.channel;}
    static uint8_t channelOf(const recon::DeviceRow&) {return 0;}      // One of the holder's heard joined to a network has the channel it was last heard on (told_things.h).
    static const uint8_t* addressOf(const recon::DeviceRow& r) {return r.address;}
    // Each match as it was last heard, by radio, kind and address, so that one a live table drops
    // to make room (on a drive, a minute after it was last heard) is still listed. Since the board
    // started; when full, the least serious and longest unheard gives way.
    static constexpr std::size_t heldCap=128;
    // What a kept row weighs when room is short: the level Lookout's own list gives it, 0 for one it only marks and -1 for one that is
    // the holder's alone, and whether that list has it as a truck. What his list makes of a row, HIGH and MY LIST, counts for nothing here.
    struct Weight {int8_t level=-1;bool truck=false;};
    struct HeldAlert {AlertsApp::LiveAlert alert;uint16_t watch=0;Weight weight;};
    std::array<HeldAlert,heldCap> held_{};std::size_t heldCount_=0;
    // A new one does not take the place of a more serious one: it is on the list from its table while it is
    // heard, and a marked row coming by must not cost the page a kept alert. `evenHeard` is the air's: see holdAir.
    // What a manager told does, whatever its level: it is on the list from nowhere but here, and unkept it was
    // said aloud with a notice that opened nothing. The least serious, longest unheard kept row makes way for it.
    // What is the holder's alone makes way before all of that, heard now or not, and takes no place but another such row's: one
    // line with a star can meet a street of networks, and they put a camera nobody had acknowledged off the page.
    void hold(const AlertsApp::LiveAlert& a,uint16_t watch,Weight weight,std::bitset<heldCap>& heardNow,bool evenHeard=false) {
        std::size_t at=0;
        while(at<heldCount_ && !(held_[at].alert.ble==a.ble && held_[at].alert.relayed==a.relayed && !std::strcmp(held_[at].alert.kind,a.kind) &&
                                 std::equal(a.address,a.address+6,held_[at].alert.address)))++at;
        if(at==heldCount_) {
            if(heldCount_<heldCap)++heldCount_;
            else {
                std::size_t least=heldCap;
                for(std::size_t i=0;i<heldCap;++i) {
                    if(held_[i].weight.level>=0 || (weight.level<0 && heardNow[i]))continue;
                    if(least==heldCap || (heardNow[i]!=heardNow[least]?!heardNow[i]:int32_t(held_[i].alert.heardAtMs-held_[least].alert.heardAtMs)<0))least=i;
                }
                if(least==heldCap && weight.level<0)return;
                for(int heard=0;heard<(evenHeard?2:1) && least==heldCap;++heard)for(std::size_t i=0;i<heldCap;++i) {
                    const auto& h=held_[i];
                    if(heardNow[i]!=(heard==1) || (h.weight.level>weight.level && !a.relayed))continue;
                    // Of those alike in level the trucks go first, those of a pack before those that stayed, and then
                    // the longest unheard; and a truck takes the place of nothing else. A road full of them put police
                    // gear nobody had acknowledged off the page.
                    const auto truck=[](const HeldAlert& o){return o.weight.level<2 || !o.weight.truck?0:o.alert.persistence?1:2;};
                    if(!a.relayed && weight.level>=2 && weight.truck && h.weight.level==weight.level && !truck(h))continue;
                    const bool alike=least!=heldCap && h.weight.level==held_[least].weight.level;
                    if(least==heldCap || h.weight.level<held_[least].weight.level ||
                       (alike && (truck(h)!=truck(held_[least])?truck(h)>truck(held_[least]):int32_t(h.alert.heardAtMs-held_[least].alert.heardAtMs)<0)))least=i;
                }
                if(least==heldCap)return;                         // All heard this pass, or more serious: the live list has them.
                at=least;
            }
        }
        held_[at]={a,watch,weight};heardNow.set(at);
    }
    // What the air told is listed only with its switch on, kept or live, this board's or a manager's: SKIMMER SEARCH
    // for what looks like a skimmer, RADIOS + TOOLS for the rest.
    bool airSwitch(const char* word) const {return word && !std::strcmp(word,skimmer::word)?settings_.values().skimmers:settings_.values().gear;}
    bool airOn(const AlertsApp::LiveAlert& a) const {return a.matched!=AlertsApp::ByAir || airSwitch(a.kind);}
    // An air event's key is its place in air_alerts.h (the twin's, a flood slot's), and that place is given to
    // another network once the first is over. The one kept from before then takes a key of its own, so that a
    // tap, an acknowledgement and an open page still mean one row; a page open on it goes with it.
    // The other way too: one heard again is given whatever place is free, and its kept row, by word and address
    // the same row, takes that place's key; a page left open on it under its past key goes there with it. The
    // key's last holder is moved off first, or the page of the one would be handed to the other.
    // With the store full of rows heard this pass (128 watched rows live at once) it takes the place of the
    // least serious of them that is no more serious than it, the longest unheard first. That row is on the list
    // from its table for as long as it is heard and asks for a place again at every list; what the air told is
    // HIGH or MED, was said aloud, and the air lets go of it in ten seconds or a minute, so unkept it was gone
    // from the page for good. Against that many live rows all more serious than it, it is still not kept.
    uint32_t pastAir_=0;
    void holdAir(const AlertsApp::LiveAlert& a,std::bitset<heldCap>& heardNow) {
        for(std::size_t i=0;i<heldCount_;++i) {
            auto& h=held_[i].alert;
            if(h.key!=a.key || h.relayed || std::equal(a.address,a.address+6,h.address))continue;
            h.key=airalert::pastKeys|(++pastAir_&0x7FFFFFu);alerts_.keyMoved(a.key,h.key);
        }
        for(std::size_t i=0;i<heldCount_;++i) {
            const auto& h=held_[i].alert;
            if(h.relayed || h.ble!=a.ble || h.key==a.key || std::strcmp(h.kind,a.kind) || !std::equal(a.address,a.address+6,h.address))continue;
            alerts_.keyMoved(h.key,a.key);break;
        }
        hold(a,0,{int8_t(a.evidence),false},heardNow,true);
    }
    // True when the list was made again.
    bool listAlerts() {
        if(!feeds_.watchlist)return false;
        // A family switched on or off changes the list at once, not at the next table.
        if(settings_.revision()!=settingsListed_){settingsListed_=settings_.revision();alertsListed_=false;}
        // So does a list of the holder's own devices read late from storage: a page already open would go on
        // saying YOURS of one the kept list had no room for.
        if(alerts_.mine().loads()!=mineListed_){mineListed_=alerts_.mine().loads();alertsListed_=false;}
        // And a truck come into a pack, or into another: a list made by a tap just before has it on the wrong line.
        if(alerts_.trucks().changes()!=trucksListed_){trucksListed_=alerts_.trucks().changes();alertsListed_=false;}
        using A=AlertsApp::LiveAlert;
        auto& list=alertScratch_;std::size_t count=0;std::bitset<heldCap> heardNow;
        auto severityFirst=[](const A& a,const A& b){
            if(a.evidence!=b.evidence)return a.evidence>b.evidence;
            const bool av=skateboard::core::bleSignalAvailable(a.signal),bv=skateboard::core::bleSignalAvailable(b.signal);
            return av!=bv?av:av && a.signal>b.signal;
        };
        auto homeFirst=[&](const A& a,const A& b) {
            if(a.evidence>=2 && b.evidence>=2 && a.persistence!=b.persistence)return !a.persistence;
            return severityFirst(a,b);
        };
        auto worse=[&](const A& a,const A& b) {
            if(a.folded()!=b.folded())return b.folded();         // Behind every line of the list.
            if(a.seen!=b.seen)return b.seen;                     // Acknowledged ones go under the rest.
            const bool ar=uint32_t(nowMs_-a.heardAtMs)<AlertsApp::recentMs,br=uint32_t(nowMs_-b.heardAtMs)<AlertsApp::recentMs;
            return ar!=br?ar:severityFirst(a,b);
        };
        std::array<A,4> homeList{};std::size_t homeCount=0;uint32_t level[3]{},seenNear=0;
        uint32_t recentHighs=0,oldHighs=0,nextExpiry=0;bool expiryPending=false;
        uint32_t focused=child_==Alerts?alerts_.focusKey():0;
        auto retainedFirst=[&](const A& a,const A& b){
            return (a.key==focused)!=(b.key==focused)?a.key==focused:worse(a,b);
        };
        auto put=[&](const A& a) {
            if(count<list.size())list[count++]=a;
            else {std::size_t least=0;for(std::size_t i=1;i<count;++i)if(retainedFirst(list[least],list[i]))least=i;if(retainedFirst(a,list[least]))list[least]=a;}
        };
        auto add=[&](A a) {
            const uint32_t age=nowMs_-a.heardAtMs;
            a.seen=alerts_.stillSeen(a);
            a.mine=alerts_.mine().has(a.address);if(a.mine)a.seen=true;
            // The landing page is for what has not been acknowledged; it only says that the rest is still near.
            if(age>=AlertsApp::recentMs){if(a.evidence>=2 && !a.seen)++oldHighs;}
            else {
                if(a.seen)++seenNear;else {++level[std::min<int>(a.evidence,2)];if(a.evidence>=2)++recentHighs;}
                const uint32_t due=a.heardAtMs+AlertsApp::recentMs;
                if(!expiryPending || int32_t(due-nextExpiry)<0)nextExpiry=due;
                expiryPending=true;
                if(a.seen){}
                else if(homeCount<homeList.size())homeList[homeCount++]=a;
            else {std::size_t least=0;for(std::size_t i=1;i<homeCount;++i)if(homeFirst(homeList[least],homeList[i]))least=i;
                  if(homeFirst(a,homeList[least]))homeList[least]=a;}
            }
            if(historyOnly_ && alerts_.listing() && (age<AlertsApp::recentMs || a.evidence<2))return;
            put(a);
        };
        // The trucks of a pack are one line (truck_group.h), and count once wherever alerts are counted. It stands
        // for the strongest of those heard in the last minute, or else for the last one heard; the rest go behind
        // the list, where a tap, an open page and RADAR still find them. One that stayed, and the holder's own,
        // are lines of their own.
        auto& line=packLine_;unsigned lines[trucks::TruckGroup::lines]{},apart[trucks::TruckGroup::lines]{};
        auto stands=[&](const A& a,const A& b) {
            const bool ar=uint32_t(nowMs_-a.heardAtMs)<AlertsApp::recentMs,br=uint32_t(nowMs_-b.heardAtMs)<AlertsApp::recentMs;
            return ar!=br?ar:ar?severityFirst(a,b):int32_t(a.heardAtMs-b.heardAtMs)>0;
        };
        auto sort=[&](A a) {
            a.group=0;
            // One on the holder's list too is in the pack as any truck is (noticeWatched's rule), and its line is its own.
            if(a.matched==AlertsApp::ByOwnList){if(alerts_.mine().has(a.address))alerts_.trucks().leave(a.address);++apart[alerts_.trucks().lineOf(a.address)];add(a);return;}
            if(a.evidence<2 || !trucks::grouped(a.why)){add(a);return;}
            if(alerts_.mine().has(a.address)){alerts_.trucks().leave(a.address);add(a);return;}
            if(a.persistence){add(a);return;}
            a.group=alerts_.trucks().line(a.address,a.heardAtMs,trucks::maker(a.why));a.pack=alerts_.trucks().pack(a.group);a.seen=alerts_.stillSeen(a);
            const std::size_t g=a.group;
            if(!lines[g]++)line[g]=a;
            else if(stands(a,line[g])){put(line[g]);line[g]=a;}
            else put(a);
        };
        auto take=[&](const auto& store,uint32_t& seen,uint32_t& stamped,uint32_t space,const char* kind,const char* unnamed,bool ble) {
            const auto lease=store.acquire();
            if(!lease)return false;
            if(seen!=lease.generation())stamped=nowMs_;
            seen=lease.generation();
            for(std::size_t i=0;i<lease->count;++i) {
                const auto& r=lease->rows[i];
                uint16_t watch=r.watch,hit=r.hit;uint32_t key=r.id|space;uint8_t channel=channelOf(r);
                // A client's row has no mark: the holder's own are known by their address. One in PROBES too is one line, under
                // the key and number it was told by, from the table that heard it last, whatever mark PROBES has on it from before
                // his list was read; and FIND has the channel it was last heard joined on from either, or its radio left it.
                const bool client=space==ToldThings::keySpace;
                if(client || space==0x40000000u)if(const auto* one=things_.find(ToldThings::Client,addressOf(r));one && one->his) {
                    if(one->joined!=client)continue;
                    watch=feeds_.watchlist->ownNumber();hit=one->raised;key=one->key;channel=one->channel;
                }
                if(!watch || !familyOn(watch))continue;           // A family switched off is not listed either.
                A a{};
                a.key=key;a.kind=kind;a.raised=hit;
                if(feeds_.kinds && watch<=feeds_.familyCount)a.what=family::kindWord(feeds_.kinds[watch-1]);
                std::snprintf(a.name,sizeof a.name,"%s",r.name[0]?r.name:unnamed);
                std::snprintf(a.why,sizeof a.why,"%s",feeds_.watchlist->label(watch));
                // An alert, or a tracker that has stayed: 2. A warn entry: 1. A row only marked: 0.
                a.evidence=!hit?0:feeds_.watchlist->tier(watch)==recon::watchWarn?1:2;
                a.persistence=a.evidence>=2 && feeds_.watchlist->alertAfterMinutes(watch)!=0;
                a.stayMinutes=feeds_.watchlist->alertAfterMinutes(watch);
                a.matched=matchedBy(watch);
                a.heardAtMs=stamped-uint32_t(r.lastSeconds)*1000;
                a.signal=r.signal;a.firstMinutes=r.firstMinutes;a.lastSeconds=r.lastSeconds;
                std::copy(addressOf(r),addressOf(r)+6,a.address);a.ble=ble;a.classic=ble && classicRow(r);a.randomAddress=randomAddress(r);a.channel=channel;
                if(a.evidence>=2 && (trucks::grouped(a.why) || a.matched==AlertsApp::ByOwnList))truckStay(a,a.address);
                // By what Lookout's own list makes of it, as with no list of his: its row is kept or gives way as that one would.
                Weight weight{int8_t(a.evidence),trucks::grouped(a.why)};
                if(feeds_.watchlist->isOwn(watch)) {
                    const auto* one=things_.find(ToldThings::radio(space),addressOf(r));
                    weight=one && one->mark && familyOn(one->mark)?Weight{int8_t(ToldThings::level(*one,*feeds_.watchlist)),trucks::grouped(feeds_.watchlist->label(one->mark))}:Weight{};
                }
                sort(a);hold(a,watch,weight,heardNow);
            }
            return true;
        };
        const bool networksNew=feeds_.networks && feeds_.networks->lastGeneration()!=alertNetworks_;
        const bool devicesNew=feeds_.devices && feeds_.devices->lastGeneration()!=alertDevices_;
        const bool probesNew=feeds_.probes && feeds_.probes->lastGeneration()!=alertProbes_;
        const bool clientsOfHis=things_.anyClient();
        const bool clientsNew=feeds_.clients && clientsOfHis && feeds_.clients->lastGeneration()!=alertClients_;
        const bool airNew=feeds_.air && feeds_.air->generation()!=alertAir_;
        if(alerts_.rested())alertsListed_=false;
        if(alertsListed_ && !networksNew && !devicesNew && !probesNew && !clientsNew && !airNew &&
           (!alertExpiryPending_ || int32_t(nowMs_-alertExpiryAt_)<0))return false;
        uint32_t networks=alertNetworks_,devices=alertDevices_,probes=alertProbes_,clients=alertClients_;
        uint32_t networkAt=alertNetworkAt_,deviceAt=alertDeviceAt_,probeAt=alertProbeAt_,clientAt=alertClientAt_;
        // The four tables number their rows apart, so each gets its own part of the key.
        if(feeds_.networks && !take(*feeds_.networks,networks,networkAt,0,"WIFI","HIDDEN",false))return false;   // A table was being published: next tick.
        if(feeds_.devices && !take(*feeds_.devices,devices,deviceAt,0x80000000u,"BLE","UNNAMED",true))return false;
        if(feeds_.probes && !take(*feeds_.probes,probes,probeAt,0x40000000u,"WIFI CLIENT","ASKS FOR ANY",false))return false;
        if(feeds_.clients && clientsOfHis && !take(*feeds_.clients,clients,clientAt,ToldThings::keySpace,"WIFI CLIENT","JOINED",false))return false;
        if(feeds_.air) {                              // The handheld's own air events, each with its own level and word, not a table match.
            airalert::Findings::Event ev[airalert::Findings::maxEvents];
            const std::size_t m=feeds_.air->events(ev,airalert::Findings::maxEvents,nowMs_);
            for(std::size_t i=0;i<m;++i) {
                if(!airSwitch(ev[i].label))continue;
                floodedNetwork(ev[i]);
                A a{};a.key=ev[i].key;a.kind=ev[i].label;a.ble=a.classic=airalert::byClassic(ev[i].key);   // No Wi-Fi radio is sent after one.
                a.raised=static_cast<uint16_t>(ev[i].raised);a.evidence=ev[i].evidence;
                std::snprintf(a.name,sizeof a.name,"%s",ev[i].label);
                std::snprintf(a.why,sizeof a.why,"%s",ev[i].label);   // The row's title: the thing's own word, as a table match's label is.
                a.signal=ev[i].signal;a.channel=ev[i].channel;
                // A frame stamped on the radio's task since this tick's clock was read is heard now, not in the
                // future: every age on the pages is this clock less the stamp, unsigned.
                a.heardAtMs=int32_t(nowMs_-ev[i].heardAtMs)<0?nowMs_:ev[i].heardAtMs;
                std::copy(ev[i].address,ev[i].address+6,a.address);a.matched=AlertsApp::ByAir;
                // Kept as a table's match is. The air lets go of a flood ten seconds after its last frame and of
                // the other two after a minute; unkept, the row left ALERTS with it and nothing but the card's
                // line said it had been. Kept by word and address: a row for each flooded network.
                // Kept before it is listed or named: keeping can move keys, and the list holds on to the row of
                // the open page, and the name goes to the key, as they stand after that.
                holdAir(a,heardNow);focused=child_==Alerts?alerts_.focusKey():0;
                if(ev[i].name[0])alerts_.airNamed(ev[i].key,ev[i].name);
                add(a);
            }
        }
        // What a live table, or the air, has let go of since it matched stays listed, as last heard. This board's
        // own first, so that what a manager told is weighed against all of them.
        for(int turn=0;turn<2;++turn)for(std::size_t i=0;i<heldCount_;++i) {
            if(heardNow[i] || held_[i].alert.relayed!=(turn==1) || !familyOn(held_[i].watch) || !airOn(held_[i].alert))continue;
            const A& h=held_[i].alert;
            if(h.relayed) {
                // What a manager told is left out once this board's own radio has heard the same thing since.
                const auto same=[&](const A& o) {
                    return !o.relayed && !std::strcmp(o.kind,h.kind) && std::equal(h.address,h.address+6,o.address) && int32_t(o.heardAtMs-h.heardAtMs)>=0;
                };
                bool own=false;for(std::size_t g=0;g<line.size() && !own;++g)own=lines[g] && same(line[g]);
                for(std::size_t j=0;j<count && !own;++j)own=same(list[j]);
                if(own)continue;
            } else if(h.matched==AlertsApp::ByAir) {
                // And the other way: this board's kept row of what the air told is left out while a manager has
                // told the same thing since. The same word at the same address is one alert whoever heard it, so
                // one row, the later hearing's: two were counted twice, and ACK could not hold for both.
                bool since=false;
                for(std::size_t j=0;j<heldCount_ && !since;++j) {
                    const A& m=held_[j].alert;
                    since=m.relayed && !std::strcmp(m.kind,h.kind) && std::equal(h.address,h.address+6,m.address) && int32_t(m.heardAtMs-h.heardAtMs)>0;
                }
                if(since)continue;
            }
            // A truck that has stayed by another radio's hearing has its line from that one: this older row of it is not one more of the group.
            if(!h.persistence && truckRow(h) && alerts_.trucks().stayed(h.address))continue;
            A a=held_[i].alert;
            const uint32_t seconds=(nowMs_-a.heardAtMs)/1000;
            a.lastSeconds=static_cast<uint16_t>(seconds>0xFFFF?0xFFFF:seconds);
            sort(a);
        }
        for(std::size_t g=0;g<line.size();++g)if(lines[g]) {
            // As many as the group has counted, and never none: a truck listed before it was counted is one.
            uint32_t many=alerts_.trucks().count(static_cast<uint8_t>(g));many-=std::min<uint32_t>(many,apart[g]);
            line[g].together=static_cast<uint16_t>(std::min<uint32_t>(many?many:lines[g],9999));
            add(line[g]);
        }
        alertNetworkAt_=networkAt;alertDeviceAt_=deviceAt;alertProbeAt_=probeAt;alertClientAt_=clientAt;
        alertNetworks_=networks;alertDevices_=devices;alertProbes_=probes;alertClients_=clients;alertsListed_=true;
        if(feeds_.air)alertAir_=feeds_.air->generation();
        std::sort(list.begin(),list.begin()+count,worse);
        alertExpiryPending_=expiryPending;alertExpiryAt_=nextExpiry;oldHighs_=oldHighs;moreHighs_=recentHighs>2?recentHighs-2:0;
        std::size_t folded=0;while(folded<count && list[count-1-folded].folded())++folded;
        alerts_.live(list.data(),count-folded,folded);
        // The landing page keeps the worst few for itself.
        topCount_=homeCount;std::copy(level,level+3,nowLevel_);seenNear_=seenNear;
        std::sort(homeList.begin(),homeList.begin()+homeCount,homeFirst);
        std::copy(homeList.begin(),homeList.begin()+homeCount,top_.begin());
        return true;
    }

    skateboard::Size size_;skateboard::Input& input_;Feeds feeds_;DriveWay* driveWay_=nullptr;manager::MapTrail* trackDrawing_=nullptr;manager::Squares* trackSquares_=nullptr;manager::MappedCameras* trackCameras_=nullptr;bool trackOn_=false,trackSaid_=false;uint32_t trackAt_=0;uint32_t touchableDrawn_=0;
    static constexpr int largeScreen=640,mostHomeScale=4;int homeScale_=1;
    // The recon pages still ask for a radio to tell and a recorder, from when they were a
    // demonstration; Lookout's scans run without being told, so these stand in and do nothing.
    hal_wifi::Radio noWifi_;hal_ble::Radio noBle_;recon::NetworkStore noNetworks_;
    recon::DeviceStore emptyDevices_,noClients_;
    Notices notices_;MappedBar mappedBar_;OwnBar own_;bool overPlain_=false;skateboard::Notice bannerNotice_{};   // `overPlain_`: nothing heard was in the line as the mapped camera's bar came.
    RecorderJob recorder_;
    ReconApp recon_;SettingsApp settings_;AlertsApp alerts_;StatusApp status_;FilesApp files_;ConnectionsApp connections_;DriveApp drive_;UploadSettingsApp uploads_;NodeUpdateApp nodeUpdate_;CrewApp crew_;GlossaryApp glossary_;SpectrumApp spectrum_;SpectrumGuest* spectrumGuest_=nullptr;unsigned nameTaps_=0;uint32_t nameTapAt_=0;bool crewPress_=false;
    uint32_t connectionAccepts_=0;bool connectionAcceptPending_=false;
    Page current_=Home;Child child_=None;bool nodeUpdateHeld_=false,uploadsHeld_=false,boardUpdateHeld_=false;BoardUpdateApp* boardUpdate_=nullptr;PairingApp* pairing_=nullptr;
    std::array<char,12> oldHighText_{};uint32_t oldHighs_=0;bool historyOnly_=false;
    // NOW on the landing page: how many networks, Bluetooth devices, clients and askers were heard
    // in the last minute, counted from the live lists. A list that stops being renewed runs down
    // to none instead of standing still.
    struct Near {uint32_t generation=0,atMs=0,count=0;bool known=false;};
    std::array<Near,4> near_{};
    template<class Store> bool countNear(const Store* store,Near& n) {
        if(!store)return false;
        const auto lease=store->acquire();
        if(!lease)return false;
        if(!n.known || n.generation!=lease.generation()){n.known=true;n.generation=lease.generation();n.atMs=nowMs_;}
        const uint32_t since=uint32_t(nowMs_-n.atMs)/1000,was=n.count;n.count=0;
        for(std::size_t i=0;i<lease->count;++i)n.count+=lease->rows[i].lastSeconds+since<AlertsApp::recentMs/1000;
        return n.count!=was;
    }
    bool countNear() {
        const bool a=countNear(feeds_.networks,near_[0]),b=countNear(feeds_.devices,near_[1]),
                   c=countNear(feeds_.clients,near_[2]),d=countNear(feeds_.probes,near_[3]);
        return a || b || c || d;
    }
    std::array<char,20> phoneLine_{};
    char bannerAge_[24]{};bool bannerOld_=false;
    bool alertExpiryPending_=false;uint32_t alertExpiryAt_=0;
    uint32_t nowMs_=0,wifiAt_=0,bleAt_=0,wifiNoneAt_=0,homeShown_=0;
    std::array<char,10> nodeText_{};std::array<char,32> nowLine_{};char nowText_[7][6]{};
    uint32_t settingsListed_=0,mineListed_=0,trucksListed_=0;std::array<TruckBar,8> truckBars_{};bool vendorMoved_=false,autoStarted_=false,huntMoved_=false,filesMoved_=false,driveMoved_=false;
    ReconApp::Page nearbyList_=ReconApp::Networks;
    // Origins are unique: one per non-Status Child (including None), plus
    // one per Status tab. No screen models are copied here.
    std::array<ShortcutOrigin,size_t(Pairing)+size_t(StatusApp::Gps)+1> origins_{};
    size_t returnCount_=0;
    bool nearbyOpen_=false,fromDrive_=false,barShowing_=false;
    bool shortcutMatch_=false;
    uint32_t pressedNotice_=0,barFront_=0,barSince_=0,alertsTold_=0,warnsTold_=0,unposted_=0;   // unposted_: noticesTold(), less what the line has taken.
    uint32_t secondaryKey_=0;
    AlertsApp::LiveAlert tappedMatch_{};
    skateboard::Action uploadsLeave_=skateboard::exitAction;   // Where UPLOADS was told to go when it asked first.
    std::array<char,48> secondaryName_{},secondaryDetail_{};
    std::array<AlertsApp::LiveAlert,AlertsApp::liveCap> alertScratch_{};
    std::array<AlertsApp::LiveAlert,trucks::TruckGroup::lines> packLine_{};      // One that stands for each pack, while the list is made.
    uint32_t moreHighs_=0;
    std::array<AlertsApp::LiveAlert,4> top_{};std::size_t topCount_=0;bool headerMoved_=false,headerRedraw_=false;Child headerFor_=None;uint32_t nowLevel_[3]{},seenNear_=0,ackShown_=0;
    std::array<char,28> state_{};std::array<char,52> detail_{};
    skateboard::OverviewModel overviewModel_{};
    bool onBanner_=false,joinPress_=false,onBar_=false,valid_=false,lowBatteryTold_=false,alertsListed_=false;
    Power power_{};
    bool manager_=false,notPaired_=false,setUpOffered_=false;uint32_t setUps_=0;
    bool noNodesTimed_=false,noNodesTold_=false;uint32_t noNodesSince_=0;uint8_t wifiChannel_=0;char noNodesText_[20]{};
    Watched networkWatch_{},deviceWatch_{},probeWatch_{},clientWatch_{};ToldThings things_{};
    // So an air notice is posted once per episode, not once per frame (src/air_alerts.h).
    airalert::AirEpisodes airTold_{};
    uint32_t alertNetworkAt_=0,alertDeviceAt_=0,alertProbeAt_=0,alertClientAt_=0;
    uint32_t alertNetworks_=0,alertDevices_=0,alertProbes_=0,alertClients_=0,alertAir_=0,beat_=0;
    uint32_t figuresShown_[5]={};                // The figures as last asked to be drawn.
    std::array<std::array<char,14>,5> text_{};
    std::array<skateboard::MenuTile,10> sectionTiles_{};bool plotsOnly_=false,radarOnly_=false,radarHeader_=false;uint8_t radarWhy_=0;
    skateboard::MenuModel sectionMenuModel_{};skateboard::NavBarModel navModel_{};
    skateboard::FrameModel frameModel_{};skateboard::BannerModel bannerModel_{};
    skateboard::MenuScreen sectionMenu_;skateboard::OverviewScreen overview_;
    PageScreen page_;skateboard::FrameScreen frame_;Shown shown_;skateboard::NavBarScreen nav_;Banner banner_;
};
}
