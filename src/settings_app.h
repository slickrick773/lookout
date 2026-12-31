#pragma once
#include "battery_size.h"
#include "card_holds.h"
#include "handheld_sections.h"
#include "own_watch.h"
#include "time_zone.h"
#include "skateboard/frame.h"
#include "skateboard/runtime.h"
#include "skateboard/scroll.h"
#include "skateboard/settings.h"
#include "lookout_themes.h"
#include "wifi_dwell.h"
#include "skateboard/views.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
namespace lookout {
// SETTINGS: one list of what there is to set, each row with how it stands now, and a page
// behind each row. UPLOAD's page belongs to FILES, and the two under NODES + PHONE to the host.
// Theme, text size, brightness and orientation take effect as they are changed; the rest are
// stored values the product acts on. Nothing here is saved: storage belongs to the product.
class SettingsApp final : public skateboard::Application {
public:
    enum Page : uint32_t {Top=0,Display,Sound,Alerts,Scanning,Recording,Nodes,About,Battery,pages,Zones=pages};   // Zones: the list behind SCREEN's TIME ZONE.
    enum : skateboard::Action {Navigate=1,PageBase=10,DragTo=20,DragEnd=21,Accept=22,Cancel=23,ItemBase=100,ZoneBase=200,
                               // Navigate intents for pages a host owns. Only offered when hosted.
                               OpenUpdate=skateboard::navigateTo(handheld::Settings,handheld::target::settingsUpdate),
                               OpenChameleon=skateboard::navigateTo(handheld::Settings,handheld::target::settingsChameleon),
                               OpenTouch=skateboard::navigateTo(handheld::Settings,handheld::target::settingsTouch),
                               OpenConnections=0xFFFFF100u,OpenUploads=0xFFFFF101u,OpenNodeUpdate=0xFFFFF102u,OpenBoardUpdate=0xFFFFF103u,OpenPairing=0xFFFFF104u};
    enum class BridgeApp : uint8_t { WarDriveGo, Biscuit };
    // Every stored value, in one place.
    struct Values {
        uint8_t theme=defaultTheme,brightness=80,textSize=0,idle=2;      // textSize: 0 auto, 1 small, 2 large
        bool portrait=false;
        // TELL ME, and which families of alert are told at all.
        uint8_t alertMinimum=0;bool sound=true,cameras=true,trackers=true,droneId=true,vehicles=true;
        uint8_t volume=60;bool keyClick=true;                 // volume: 0 is muted
        bool listenOnly=true;                                 // PASSIVE SCAN: both scans only receive, which is
                                                              // the default. It says nothing about anything else that sends
                                                              // (a phone link, for one). Fewer Bluetooth names are heard this way.
        bool autoRec=false;                                   // Start a recording when the GPS has a fix.
        bool bridge=false;                                    // Show up to a phone as a wardriving node and stream networks to it.
        bool nodes=false;                                     // Radio nodes sweep the Wi-Fi channels; this board stays on one.
        BridgeApp bridgeApp=BridgeApp::WarDriveGo;
        bool captureWithRec=false;                            // A capture file for Wireshark beside every recording. Off until asked for: it holds the start of other people's frames (DISCLAIMER.md).
        bool toys=true,gear=true;                             // Two more families of alert: adult toys; radios and tools.
        uint8_t wifiDwell=wifidwell::Balance;                 // SCAN PLAN: how the scan shares its time (wifi_dwell.h). BALANCE unless chosen.
        uint8_t crew=0;                                       // Which of the crew's themes a code has opened, a bit each.
        uint8_t zone=0;                                       // TIME ZONE, by its id in time_zone.h. 0 is UTC.
        uint8_t crewMore=0;                                   // The crew's themes after the first eight, a bit each.
        uint8_t scanCustom=wifidwell::customDefault;          // SCAN PLAN's CUSTOM: how often each group of channels is called on (wifi_dwell.h). Every byte is a plan.
        bool scanLongStay=false;                              // CUSTOM: the longer stay on 1, 6 and 11.
        bool sharePosition=false;                             // Say where this board is, once a second, on the node link, for a board that shows the ride. Off until asked for: it is not encrypted, and anyone in range who knows the form reads it.
        bool takeAll=false;                                   // TAKE ALL: this board takes a node from a board that is only on (board_standing.h). Off until the owner sets it; nothing without NODES.
        bool skimmers=true;                                   // SKIMMER SEARCH: a node that has Bluetooth Classic calls out for devices, whatever PASSIVE SCAN is, and one like a skimmer's radio is told. On unless switched off.
        bool mappedReaders=true;                              // MAPPED ALPR: tell of a plate reader on the card's map as the board comes up to it (reader_ahead.h).
        bool mappedCityCams=true;                             // MAPPED CITY CAMS: and of a camera the police or a city runs.
        constexpr uint16_t opened() const {return static_cast<uint16_t>(crew|crewMore<<8);}
    };
    // A saved record is believed for its length and no further: a value outside what its row can show is put
    // back to the one a new board starts with, before anything uses it to pick from a list. Returns how many were.
    static unsigned repair(Values& v) {
        const Values fresh{};unsigned n=0;
        const auto within=[&](uint8_t& value,uint8_t low,uint8_t high,uint8_t otherwise){if(value<low || value>high){value=otherwise;++n;}};
        within(v.brightness,10,100,fresh.brightness);
        within(v.textSize,0,2,fresh.textSize);
        within(v.idle,0,3,fresh.idle);
        within(v.alertMinimum,0,2,fresh.alertMinimum);
        within(v.volume,0,100,fresh.volume);
        within(v.wifiDwell,0,wifidwell::Count-1,fresh.wifiDwell);
        if(v.theme>=themeChoices.size()){v.theme=defaultTheme;++n;}
        if(v.bridgeApp!=BridgeApp::Biscuit && v.bridgeApp!=BridgeApp::WarDriveGo){v.bridgeApp=BridgeApp::WarDriveGo;++n;}
        return n;
    }

    SettingsApp(skateboard::Input& input,skateboard::Size size)
        : size_(size),input_(input),scrollInput_(input),list_(listModel_),top_(topModel_),dialog_(dialogModel_),
          confirm_(list_,dialog_),inner_(*this),frame_(frameModel_,inner_) {
        values_.portrait=size_.height>size_.width;
        rebuild();
        valid_=skateboard::supported(frame_.contentSize(size_)) && skateboard::validateDialog(dialogModel_);
        for(uint32_t p=Top;p<pages;++p){page_=static_cast<Page>(p);rebuild();valid_=valid_ && skateboard::validateList(topModel_) && skateboard::validateSettingsList(listModel_);}
        page_=Top;rebuild();
    }
    SettingsApp(const SettingsApp&)=delete;
    SettingsApp& operator=(const SettingsApp&)=delete;

    bool valid() const {return valid_;}
    // Running as a section of a larger application: the chip becomes a back
    // arrow that asks the host to close this one.
    void hosted(bool on) {hosted_=on;rebuild();}
    Page page() const {return page_;}
    void open(Page page=Top) {asking_=false;page_=page;offsets_={};rebuild();}
    // How uploads stand, for their row on the list: the host says, or nothing while it is not known.
    // True when that changed the row.
    bool uploadState(const char* text,skateboard::Role role) {
        if(!std::strcmp(upload_.data(),text) && uploadRole_==role)return false;
        std::snprintf(upload_.data(),upload_.size(),"%s",text);uploadRole_=role;rebuild();return true;
    }
    bool asking() const {return asking_;}
    const Values& values() const {return values_;}
    // What the firmware acts on: the backlight level and which way up the screen is.
    uint8_t brightness() const {return values_.brightness;}
    bool portrait() const {return values_.portrait;}
    // DIM AFTER, in milliseconds; zero for NEVER.
    uint32_t dimAfterMs() const {static constexpr uint32_t ms[]={0,30000,60000,300000};return ms[values_.idle%4];}
    // For a product with a speaker: how loud, 0 to 100 with 0 silent, and whether a key press clicks.
    uint8_t volume() const {return values_.volume;}
    bool keyClick() const {return values_.keyClick;}
    bool sound() const {return values_.sound;}
    bool mappedReaders() const {return values_.mappedReaders && values_.alertMinimum<2;}   // TELL ME at NOTHING is nothing of these either.
    bool mappedCityCams() const {return values_.mappedCityCams && values_.alertMinimum<2;}
    bool listenOnly() const {return values_.listenOnly;}
    bool autoRec() const {return values_.autoRec;}
    bool captureWithRec() const {return values_.captureWithRec;}
    uint8_t zone() const {return values_.zone;}
    uint8_t wifiDwell() const {return values_.wifiDwell%wifidwell::Count;}
    uint8_t scanCustom() const {return values_.scanCustom;}
    bool scanLongStay() const {return values_.scanLongStay;}
    bool sharePosition() const {return values_.sharePosition;}
    // A drive on the move has the scan at BALANCE whatever is set (scan_pace_auto.h): the row says so.
    void drivingNow(bool yes) {if(drivingNow_!=yes){drivingNow_=yes;rebuild();}}
    BridgeApp bridgeApp() const {return values_.bridgeApp;}
    void selectBridgeApp(BridgeApp app) {
        if(bridge() && bridgeApp()==app)return;
        values_.bridge=true;
        values_.bridgeApp=app;
        ++revision_;
        rebuild();
    }
    bool bridge() const {return values_.bridge;}
    void setNodes(bool on){if(values_.nodes!=on){values_.nodes=on;if(!on)values_.takeAll=false;++revision_;rebuild();}}
    // TAKE ALL. Taking all is managing, so it switches NODES on; NODES switched off takes nothing afterwards.
    void setTakeAll(bool on){if(values_.takeAll!=on || (on && !values_.nodes)){values_.takeAll=on;if(on)values_.nodes=true;++revision_;rebuild();}}
    void setBridge(bool on){if(values_.bridge!=on){values_.bridge=on;++revision_;rebuild();}}
    // The NODES page's own switches for these two (connections_app.h).
    void setSharePosition(bool on){if(values_.sharePosition!=on){values_.sharePosition=on;++revision_;rebuild();}}
    void setListenOnly(bool on){if(values_.listenOnly!=on){values_.listenOnly=on;++revision_;rebuild();}}
    void nextWifiDwell(){values_.wifiDwell=static_cast<uint8_t>((values_.wifiDwell+1)%wifidwell::Count);++revision_;rebuild();}
    bool nodes() const {return values_.nodes;}
    bool takeAll() const {return values_.nodes && values_.takeAll;}
    // This board's standing among boards that manage, as the node link counts it: 0 off, 1 on, 2 take all.
    uint8_t standing() const {return !values_.nodes?0:values_.takeAll?2:1;}
    // A count that moves whenever a value changes, for a product that saves them; and the way back in.
    uint32_t revision() const {return revision_;}
    uint32_t restores() const {return restores_;}          // Moves when RESTORE DEFAULTS is confirmed: every setting it puts back was chosen then.
    // A record that has TAKE ALL without NODES is put right: NODES switched on later must not come up taking all.
    void load(const Values& saved) {values_=saved;repair(values_);if(!values_.nodes)values_.takeAll=false;if(!themeOpen(values_.theme,values_.opened()))values_.theme=defaultTheme;rebuild();}
    // What VERSION shows: the product says what it is. Kept by pointer.
    void version(const char* text) {version_=text?text:"";rebuild();}
    // A board that takes a new image of its own firmware without the cable has a row for that page beside
    // NODE UPDATE (board_update_app.h). A handheld never says so, and has none.
    // The 4.3" board, which is there to manage: its screen does not turn, it has no place of its own to share, so
    // neither has a row; and NODES is on in its defaults, as on a new one.
    void manages(bool on) {if(on==manages_)return;manages_=on;rebuild();}
    void boardUpdate(bool there) {if(there==boardUpdate_)return;boardUpdate_=there;rebuild();}
    // PAIRING (pairing_app.h), under that: `word` beside it, or null for a board without the page. `locked`: what SHARE POSITION sends is locked.
    void pairing(const char* word,bool locked) {if(word==pairing_ && locked==linkLocked_)return;pairing_=word;linkLocked_=locked;rebuild();}
    // BATTERY, for a board that sets its own charging rate (battery_size.h); one that never says has no such row. The size
    // is not one of the Values: the board keeps it by itself, as it must be known before anything else is. True when the row changed.
    bool battery(const battery::Shown& now) {
        if(batteryThere_ && now==battery_)return false;
        batteryThere_=true;battery_=now;rebuild();return true;
    }
    battery::Size batterySize() const {return battery_.size;}
    uint32_t batteryPicks() const {return batteryPicks_;}  // Moves with each choice made, and with RESTORE DEFAULTS.
    // Whose map a board with one draws, for ABOUT to say with where its licence is read.
    void mapCredit(const char* text) {std::snprintf(mapCredit_,sizeof mapCredit_,"%s",text?text:"");rebuild();}
    // More for ABOUT, from a board that has it to say (the manager's map packs): a caption, a value and a word
    // under it for each, shown after MAP as they are given. Kept by whoever gives them.
    struct AboutLine {const char* label,*value,*hint;};
    void aboutLines(const AboutLine* lines,std::size_t count) {aboutLines_=lines;aboutCount_=lines?static_cast<uint8_t>(std::min<std::size_t>(count,10)):0;rebuild();}
    // This board's own addresses, for ABOUT. Shown there and nowhere else: not logged, not recorded.
    // A board that sends nothing on Bluetooth gives no address for it, and ABOUT then says nothing of one.
    void deviceAddress(const uint8_t wifi[6],const uint8_t ble[6]) {
        const auto put=[](char (&to)[18],const uint8_t* a) {std::snprintf(to,sizeof to,"%02X:%02X:%02X:%02X:%02X:%02X",a[0],a[1],a[2],a[3],a[4],a[5]);};
        put(address_,wifi);
        if(!ble){bleAddress_[0]=airName_[0][0]=airName_[1][0]=0;rebuild();return;}
        put(bleAddress_,ble);
        std::snprintf(airName_[0],sizeof airName_[0],"Lookout-%02X%02X%02X",ble[3],ble[4],ble[5]);      // As the phone bridge names itself (ble_bridge.h).
        std::snprintf(airName_[1],sizeof airName_[1],"Biscuit-%02X%02X%02X",ble[3],ble[4],ble[5]);
        rebuild();
    }
    // What the card holds that no flasher wrote (card_holds.h), for ABOUT: the makers' names and each node image's build.
    // A product that never says shows none of it.
    void cardHolds(const cardholds::Holds& now) {
        if(now==holds_)return;
        holds_=now;
        cardholds::namesText(cardText_[0],sizeof cardText_[0],now);
        for(std::size_t b=0;b<cardholds::boards;++b)cardholds::imageText(cardText_[1+b],sizeof cardText_[1+b],now,b);
        rebuild();
    }
    // The holder's own watch names (own_watch.h): how many are in use, or why there is none, at the end of ALERTS. A
    // product that never says has no such row.
    void ownList(const ownwatch::Shown& now) {
        if(ownSaid_ && now==own_)return;
        own_=now;ownSaid_=true;now.value(ownText_,sizeof ownText_);now.hint(ownHint_,sizeof ownHint_);rebuild();
    }
    // The board has no memory for MAPPED ALPR and MAPPED CITY CAMS now, though the card has a list and one is on: their rows say so. A product that never
    // says shows none of it.
    void mappedNoRoom(bool none) {if(none!=mappedNoRoom_){mappedNoRoom_=none;rebuild();}}
    // A code was typed: the crew's theme `i` joins THEME and is put on. Below nought hides them all again.
    void crew(int i) {
        if(i<0){values_.crew=values_.crewMore=0;if(!themeOpen(values_.theme,0))values_.theme=defaultTheme;}
        else if(static_cast<std::size_t>(i)<crewThemes){values_.crew|=static_cast<uint8_t>(1u<<i);values_.crewMore|=static_cast<uint8_t>(1u<<i>>8);values_.theme=static_cast<uint8_t>(crewTheme(static_cast<std::size_t>(i)));}
        ++revision_;rebuild();
    }
    // TELL ME: 0 medium and high alerts raise the bar and a sound, 1 high only, 2 nothing does.
    uint8_t alertMinimum() const {return values_.alertMinimum%3;}                  // Whether an alert beeps.
    skateboard::Size size() const {return size_;}
    int scrollOffset() const {return offsets_[page_];}
    const skateboard::FrameScreen& frame() const {return frame_;}
    const skateboard::FrameModel& frameModel() const {return frameModel_;}
    const skateboard::SettingsListScreen& list() const {return list_;}
    const skateboard::SettingsListModel& listModel() const {return listModel_;}
    const skateboard::ListScreen& top() const {return top_;}
    const skateboard::ListModel& topModel() const {return topModel_;}
    const skateboard::DialogScreen& dialog() const {return dialog_;}
    skateboard::Size contentSize() const {return frame_.contentSize(size_);}
    skateboard::Point origin() const {const auto c=frame_.layout(size_).content;return {c.x,c.y};}
    skateboard::Rect scrollViewport() const {
        if(asking_)return {};
        auto r=rowsPage()?top_.layout(contentSize()).viewport:list_.layout(contentSize()).viewport;r.x+=origin().x;r.y+=origin().y;return r;
    }
    int scrollLimit() const {return asking_?0:rowsPage()?skateboard::listScrollLimit(contentSize(),topModel_.count,false,topModel_.rowLines):list_.scrollLimit(contentSize());}
    // The action a setting sends, by its position on the current page. A Step
    // setting sends this for minus and this plus one for plus.
    static skateboard::Action actionFor(std::size_t index) {return static_cast<skateboard::Action>(ItemBase+2*index);}

    // --- skateboard::Application
    void paint(skateboard::Painter& p,skateboard::Size s,const skateboard::Theme& t) const override {frame_.paint(p,s,t);}
    skateboard::HitList hits(skateboard::Size s) const override {return frame_.hits(s);}
    const skateboard::Theme& theme() const override {return theme_;}
    uint32_t generation() const override {return input_.generation();}
    uint32_t route() const override {return asking_?100u:1u+page_;}
    skateboard::Action dispatch(skateboard::PointerEvent event,bool ready) override {
        if(!valid_)return 0;
        if(asking_)return input_.dispatch(event,hits(size_),ready);
        const auto result=scrollInput_.dispatch(event,hits(size_),scrollViewport(),offsets_[page_],scrollLimit(),ready);
        if(result.scrolling) {
            pending_=result.offset;pendingGeneration_=event.generation;
            return result.finished?DragEnd:DragTo;
        }
        return result.action;
    }
    bool liveScroll(skateboard::Action action) const override {return action==DragTo || action==DragEnd;}
    skateboard::Repaint perform(skateboard::Action action) override {
        if(liveScroll(action)) {
            if(pendingGeneration_==input_.generation() && !asking_) {
                offsets_[page_]=std::max(0,std::min(pending_,scrollLimit()));
                rebuild();
                if(action==DragEnd)input_.reset();
            }
            const auto l=frame_.layout(size_);
            const int top=l.tabs.h?l.tabs.y+l.tabs.h:l.header.h;
            return {{0,top,size_.width,l.content.y+l.content.h-top},false,false};
        }
        if(asking_) {
            if(action==Accept && page_==Battery)pickBattery(battery::Size::Large);
            else if(action==Accept) {
                // Defaults, but leave the screen the way up it is, the crew's themes open and the clock where the holder lives.
                const bool wasPortrait=values_.portrait;const uint8_t crew=values_.crew,more=values_.crewMore,zone=values_.zone;
                values_=Values{};values_.portrait=wasPortrait;values_.crew=crew;values_.crewMore=more;values_.zone=zone;values_.nodes=manages_;++revision_;++restores_;
                pickBattery(battery::Size::Small);          // The slower rate: safe whatever the battery.
            }
            if(action==Accept || action==Cancel || action==Navigate)asking_=false;
        } else if(action==Navigate) {
            page_=page_==Zones?Display:Top;
        } else if(action>PageBase && action<=PageBase+Zones) {
            page_=static_cast<Page>(action-PageBase);offsets_[page_]=0;
            if(page_==Zones)showZone();
        } else if(action>=ZoneBase && action<ZoneBase+clocks::count) {
            if(page_==Zones) {
                values_.zone=clocks::zones[action-ZoneBase].id;++revision_;page_=Display;
            }
        } else if(action>=ItemBase && !skateboard::isNavigate(action)) {
            const std::size_t index=(action-ItemBase)/2;const bool plus=(action-ItemBase)%2==1;
            change(index,plus);++revision_;
            if(!asking_) {
                // Same rows, same targets: repaint and keep input live, so a
                // stepper can be tapped repeatedly without waiting.
                rebuild();
                return {skateboard::Rect{},true,false};
            }
        }
        rebuild();input_.reset();
        return {};
    }
    void shellStatus(const skateboard::StatusItem& item,skateboard::Action action) override {shell_=item;shellAction_=action;rebuild();}
    void resized(skateboard::Size size) override {
        size_=size;offsets_={};
        rebuild();input_.reset();
    }
    // The whole screen, when this page is given only part of it (a host's bar takes the rest).
    // The automatic text size goes by the screen, not by the part: a page that loses a strip to
    // a bar must not drop a text size for it. Call it after resized().
    void screen(skateboard::Size whole) {screen_=whole;rebuild();}

private:
    struct PageScreen final : skateboard::Screen {
        explicit PageScreen(const SettingsApp& app):app_(app){}
        void paint(skateboard::Painter& p,skateboard::Size s,const skateboard::Theme& t) const override {current().paint(p,s,t);}
        skateboard::HitList hits(skateboard::Size s) const override {return current().hits(s);}
        const skateboard::Screen& current() const {
            return app_.asking_?static_cast<const skateboard::Screen&>(app_.confirm_):
                   app_.rowsPage()?static_cast<const skateboard::Screen&>(app_.top_):app_.list_;
        }
        const SettingsApp& app_;
    };
    // Pages drawn as rows to choose from, not as settings.
    bool rowsPage() const {return page_==Top || page_==Zones;}
    // The one in use is in the middle of the list when it opens.
    void showZone() {
        std::size_t at=0;
        for(std::size_t i=0;i<clocks::count;++i)if(clocks::zones[i].id==values_.zone)at=i;
        const int pitch=skateboard::listRowPitch(contentSize(),skateboard::denseListRows);
        offsets_[Zones]=std::max(0,std::min(static_cast<int>(at)*pitch-contentSize().height/2+pitch/2,
                                            skateboard::listScrollLimit(contentSize(),clocks::count,false,skateboard::denseListRows)));
    }
    template <class T> static T stepped(T value,int by,int low,int high) {
        return static_cast<T>(std::max(low,std::min(high,static_cast<int>(value)+by)));
    }
    // Apply a tap on setting `index` of the current page.
    void change(std::size_t index,bool plus) {
        Values& v=values_;
        switch(page_) {
        case Display:
            if(manages_ && index>=2)++index;                    // No ROTATION there: the rest are one up.
            if(index==0)do v.theme=static_cast<uint8_t>((v.theme+1)%themeChoices.size());while(!themeOpen(v.theme,v.opened()));
            else if(index==1)v.brightness=stepped(v.brightness,plus?10:-10,10,100);
            else if(index==2)v.portrait=!v.portrait;
            else if(index==3)v.textSize=static_cast<uint8_t>((v.textSize+1)%3);
            else if(index==4)v.idle=static_cast<uint8_t>((v.idle+1)%4);
            break;
        case Sound:
            if(index==0)v.volume=stepped(v.volume,plus?10:-10,0,100);
            else if(index==1)v.keyClick=!v.keyClick;
            else if(index==2)v.sound=!v.sound;
            break;
        case Alerts:
            if(index==0)v.alertMinimum=static_cast<uint8_t>((v.alertMinimum+1)%3);
            else if(index==1)v.cameras=!v.cameras;
            else if(index==2)v.trackers=!v.trackers;
            else if(index==3)v.droneId=!v.droneId;
            else if(index==4)v.vehicles=!v.vehicles;
            else if(index==5)v.toys=!v.toys;
            else if(index==6)v.gear=!v.gear;
            else if(index==7)v.skimmers=!v.skimmers;
            else if(index==8)v.mappedReaders=!v.mappedReaders;
            else if(index==9)v.mappedCityCams=!v.mappedCityCams;
            break;
        case Scanning:
            if(index==0)v.listenOnly=!v.listenOnly;
            else if(index==1)v.wifiDwell=static_cast<uint8_t>((v.wifiDwell+1)%wifidwell::Count);
            else if(v.wifiDwell%wifidwell::Count==wifidwell::Custom && index<2+wifidwell::Groups)v.scanCustom=wifidwell::customNext(v.scanCustom,static_cast<uint8_t>(index-2));
            else if(v.wifiDwell%wifidwell::Count==wifidwell::Custom && index==2+wifidwell::Groups)v.scanLongStay=!v.scanLongStay;
            break;
        case Recording:
            if(index==0)v.autoRec=!v.autoRec;
            else if(index==1)v.captureWithRec=!v.captureWithRec;
            break;
        case Nodes:
            index-=std::min<std::size_t>(index>2?index-2:0,(boardUpdate_?1:0)+(pairing_?1:0));   // BOARD UPDATE and PAIRING, on a board that has them, come third; the rest are so many down.
            if(manages_ && index>=2)++index;                    // No SHARE POSITION there.
            if(index==2)v.sharePosition=!v.sharePosition;
            else if(index==3)v.listenOnly=!v.listenOnly;        // These two are SCANNING's as well: the same settings, in both places.
            else if(index==4)v.wifiDwell=static_cast<uint8_t>((v.wifiDwell+1)%wifidwell::Count);
            else if(index==5){const bool on=!(v.nodes && v.takeAll);v.takeAll=on;if(on)v.nodes=true;}   // The NODES page's switch, here as well.
            break;
        case About:
            if(index==restoreRow_)asking_=true;                 // RESTORE asks first.
            break;
        case Battery:
            // The larger one asks first, each time. Back to the smaller one needs no question.
            if(index==0){if(battery_.size==battery::Size::Large)pickBattery(battery::Size::Small);else asking_=true;}
            break;
        default: break;
        }
    }
    void pickBattery(battery::Size size) {battery_.size=size;++batteryPicks_;}
    void rebuild() {
        using K=skateboard::SettingKind;
        const Values& v=values_;
        theme_=skateboard::sized(*themeChoices[v.theme].theme,screen_.width?screen_:size_);
        if(v.textSize)theme_.textScale=v.textSize;
        std::snprintf(text_[0].data(),text_[0].size(),"%u%%",v.brightness);
        if(v.volume)std::snprintf(text_[3].data(),text_[3].size(),"%u%%",v.volume);
        else std::snprintf(text_[3].data(),text_[3].size(),"MUTE");
        static const char* idle[]={"NEVER","30 SEC","1 MIN","5 MIN"};
        static const char* sizes[]={"AUTO","SMALL","LARGE"};
        static const char* minimum[]={"MED AND HIGH","HIGH ONLY","NOTHING"};
        std::size_t n=0;
        // The last word of each row says what the setting does. Every row here does something.
        auto add=[&](const char* label,K kind,const char* value,const char* hint,bool on=false,skateboard::Role role=skateboard::Role::Count) {
            items_[n]={static_cast<skateboard::ItemId>(n+1),label,kind,value,kind==K::Info?skateboard::Action(0):actionFor(n),on,
                       skateboard::Availability::Available,role,hint};
            ++n;
        };
        std::size_t rows=0;
        auto row=[&](const char* label,const char* hint,const char* value,skateboard::Action action,skateboard::Role role=skateboard::Role::Text) {
            auto& r=rows_[rows];r={static_cast<skateboard::ItemId>(rows+1),label,value,action};
            r.subtitle=hint;r.smallerSecondary=true;r.valueRole=role;++rows;
        };
        using R=skateboard::Role;
        static const char* titles[]={"SETTINGS","SCREEN","SOUND","ALERTS","SCANNING","RECORDING","NODES","ABOUT","BATTERY","TIME ZONE"};
        row("SCREEN","THEME, BRIGHTNESS, TEXT, TIME ZONE",text_[0].data(),PageBase+Display);
        row("SOUND","VOLUME, KEY CLICK, ALERT BEEP",text_[3].data(),PageBase+Sound,v.volume?R::Text:R::Warning);
        row("ALERTS","WHICH LEVELS, WHICH KINDS",v.alertMinimum%3==0?"MED + HIGH":v.alertMinimum%3==1?"HIGH ONLY":"NOTHING",PageBase+Alerts,v.alertMinimum%3==2?R::Warning:R::Text);
        row("SCANNING","PASSIVE SCAN, SCAN PLAN",v.listenOnly?"PASSIVE":"ACTIVE",PageBase+Scanning);
        row("RECORDING","AUTO REC, REC CAPTURE",v.autoRec?"AUTO":"BY HAND",PageBase+Recording);
        row("UPLOAD","SEND DRIVES, WI-FI, KEYS",upload_.data(),OpenUploads,uploadRole_);
        row("NODES + PHONE","NODES, PHONE BRIDGE, NODE UPDATE",v.nodes && v.bridge?"BOTH":v.nodes?"NODES":v.bridge?"PHONE":"OFF",PageBase+Nodes,v.nodes || v.bridge?R::Text:R::Muted);
        const bool largeCell=battery_.size==battery::Size::Large;
        std::snprintf(chargeRate_,sizeof chargeRate_,battery_.failed()?"NOT SET":battery_.set()?"%u MA":"...",unsigned(battery_.rate.read));
        if(batteryThere_)row("BATTERY","ITS SIZE, HOW FAST IT CHARGES",chargeRate_,PageBase+Battery,battery_.tooFast() || battery_.notSaved?R::Warning:R::Text);
        row("ABOUT","VERSION, THIS DEVICE, RESTORE","",PageBase+About);
        const skateboard::ControlModel hidden{"",0,skateboard::Availability::Hidden};
        topModel_={"",rows_.data(),rows,0,0,{{hidden,hidden}},offsets_[Top]};
        topModel_.rowLines=skateboard::denseListRows;
        topModel_.first=static_cast<std::size_t>(topModel_.scrollOffset/skateboard::listRowPitch(contentSize(),topModel_.rowLines));
        if(page_==Zones) {
            const auto window=skateboard::listWindow(contentSize(),clocks::count,offsets_[Zones],false,skateboard::denseListRows);
            rows=0;
            for(std::size_t i=window.first;i<window.first+window.count && rows<rows_.size();++i) {
                const auto& z=clocks::zones[i];const bool on=z.id==clocks::zone(v.zone).id;
                row(z.label,z.where,on?"IN USE":"",ZoneBase+static_cast<skateboard::Action>(i),on?R::Success:R::Text);
                rows_[rows-1].id=static_cast<skateboard::ItemId>(i+1);
            }
            topModel_.count=clocks::count;topModel_.windowFirst=window.first;topModel_.windowCount=rows;topModel_.first=window.first;
            topModel_.scrollOffset=offsets_[Zones];
        }
        switch(page_) {
        case Display:
            add("THEME",K::Choice,themeLabel(v.theme),"COLORS OF EVERY PAGE");
            add("BRIGHTNESS",K::Step,text_[0].data(),"SCREEN BACKLIGHT");
            if(!manages_)add("ROTATION",K::Choice,v.portrait?"PORTRAIT":"LANDSCAPE","WHICH WAY UP");
            add("TEXT SIZE",K::Choice,sizes[v.textSize],"SIZE OF BODY TEXT");
            add("DIM AFTER",K::Choice,idle[v.idle],"DIM WHEN NOT TOUCHED");
            add("TIME ZONE",K::Command,clocks::zone(v.zone).label,"FOR TIMES ON SCREEN");
            items_[n-1].action=PageBase+Zones;
            break;
        case Sound:
            add("VOLUME",K::Step,text_[3].data(),"SPEAKER LOUDNESS",false,v.volume?R::Count:R::Warning);
            add("KEY CLICK",K::Toggle,"","TICK ON EACH TAP",v.keyClick);
            add("ALERT BEEP",K::Toggle,"","BEEP ON AN ALERT",v.sound);
            break;
        case Alerts:
            add("TELL ME",K::Choice,minimum[v.alertMinimum%3],"LEVELS THAT NOTIFY YOU",false,v.alertMinimum==2?R::Warning:R::Count);
            add("CAMERAS",K::Toggle,"","BODY CAMS, PLATE READERS",v.cameras);
            add("TRACKERS",K::Toggle,"","TAGS THAT STAY WITH YOU",v.trackers);
            add("DRONE ID",K::Toggle,"","DRONES OVERHEAD",v.droneId);
            add("VEHICLES",K::Toggle,"","ROUTERS IN VEHICLES",v.vehicles);
            add("ADULT TOYS",K::Toggle,"","TOYS HEARD NEARBY",v.toys);
            add("RADIOS + TOOLS",K::Toggle,"","POLICE RADIOS, FLIPPER",v.gear);
            add("SKIMMER SEARCH",K::Toggle,"","BT CLASSIC NODES CALL OUT",v.skimmers);
            add("MAPPED ALPR",K::Toggle,"",mappedNoRoom_?"NO MEMORY FOR IT NOW":"FROM THE MAP, NOT HEARD",v.mappedReaders);
            add("MAPPED CITY CAMS",K::Toggle,"",mappedNoRoom_?"NO MEMORY FOR IT NOW":"FROM THE MAP, NOT HEARD",v.mappedCityCams);
            if(ownSaid_)add("MY LIST",K::Info,ownText_,ownHint_,false,own_.wrong()?R::Warning:R::Count);
            break;
        case Scanning:
            add("PASSIVE SCAN",K::Toggle,"","LISTEN ONLY, ASK NOTHING",v.listenOnly);
            {   // CUSTOM says what it costs, and has a row for each group of channels and one for the stay.
                const bool custom=v.wifiDwell%wifidwell::Count==wifidwell::Custom;
                const auto scan=wifidwell::scanFor(v.wifiDwell,v.scanCustom,v.scanLongStay);
                if(custom)wifidwell::cost(scanCost_,sizeof scanCost_,scan);
                add(wifidwell::heading,K::Choice,wifidwell::label(v.wifiDwell),v.nodes?wifidwell::hint(v.wifiDwell,true):drivingNow_?"BALANCE WHILE MOVING":custom?scanCost_:wifidwell::hint(v.wifiDwell,false));
                if(custom) {
                    for(uint8_t g=0;g<wifidwell::Groups;++g)add(wifidwell::groupLabels[g],K::Choice,wifidwell::everyLabel(scan.every[g]),wifidwell::groupHints[g]);
                    add(wifidwell::stayLabel,K::Choice,v.scanLongStay?"LONGER":"NORMAL",v.scanLongStay?"HALF A SECOND A VISIT":"AS EVERY OTHER CHANNEL");
                }
            }
            break;
        case Recording:
            add("AUTO REC",K::Toggle,"","RECORD ON A GPS FIX",v.autoRec);
            add("REC CAPTURE",K::Toggle,"","PCAP WHILE RECORDING",v.captureWithRec);
            break;
        case Nodes:
            add("FLEET",K::Command,"OPEN","NODES AND PHONE BRIDGE");
            items_[n-1].action=OpenConnections;
            add("NODE UPDATE",K::Command,"OPEN","NEW FIRMWARE BY RADIO");
            items_[n-1].action=OpenNodeUpdate;
            if(boardUpdate_){add("BOARD UPDATE",K::Command,"OPEN","THIS BOARD'S OWN FIRMWARE");items_[n-1].action=OpenBoardUpdate;}
            if(pairing_){add("PAIRING",K::Command,pairing_,"THE KEY YOUR BOARDS SHARE");items_[n-1].action=OpenPairing;}
            if(!manages_)add("SHARE POSITION",K::Toggle,"",linkLocked_?"+ SCANS, TO PAIRED BOARDS":"+ SCANS, UNENCRYPTED",v.sharePosition);
            add("PASSIVE SCAN",K::Toggle,"","NODES TOO: LISTEN ONLY",v.listenOnly);
            add(wifidwell::heading,K::Choice,wifidwell::label(v.wifiDwell),v.nodes?wifidwell::nodesHint:wifidwell::hint(v.wifiDwell,false));
            add("TAKE ALL",K::Toggle,"","FROM OTHER BOARDS TOO",v.nodes && v.takeAll);
            break;
        case About:
            add("VERSION",K::Info,version_,"");
            if(holds_.looked) {
                // What the card holds, by each file's own word. An image is checked whole when an update is started.
                static constexpr const char* images[cardholds::boards]={"XIAO IMAGE","DONGLE IMAGE","S31 IMAGE"};
                add("NAMES FILE",K::Info,cardText_[0],holds_.names.state==cardholds::File::There?"VENDORS.BIN ON THE CARD":"VENDORS.BIN, FOR NAMES");
                for(std::size_t b=0;b<cardholds::boards;++b)if(cardholds::shown(holds_,b))add(images[b],K::Info,cardText_[1+b],holds_.image[b].state==cardholds::File::There?"ON THE CARD, FOR NODES":"FOR NODE UPDATE");
            }
            if(address_[0]) {
                // What this board looks like in somebody's list, so its owner knows it in their own.
                add("WIFI",K::Info,address_,"");
                if(bleAddress_[0])add("BLE",K::Info,bleAddress_,"");
                add("MAKER",K::Info,"ESPRESSIF","");
                if(bleAddress_[0])add("BLE NAME",K::Info,!v.bridge?"NOT SENT":airName_[v.bridgeApp==BridgeApp::Biscuit],"");
            }
            if(mapCredit_[0])add("MAP",K::Info,mapCredit_,std::strstr(mapCredit_,"OPENSTREETMAP")?"OPENSTREETMAP.ORG/COPYRIGHT":"");
            for(std::size_t i=0;i<aboutCount_ && n+1<items_.size();++i)add(aboutLines_[i].label,K::Info,aboutLines_[i].value,aboutLines_[i].hint);
            restoreRow_=static_cast<uint8_t>(n);
            add("DEFAULTS",K::Command,"RESTORE","WI-FI AND KEYS ARE KEPT");
            break;
        case Battery:
            add("SIZE",K::Choice,largeCell?"LARGE":"SMALL",battery_.comesBack()?"RESTART MAY BRING 400 MA":battery_.notSaved?"NOT SAVED: TRYING AGAIN":
                largeCell?"ONLY FOR 3000 MAH OR MORE":"MAKER MUST ALLOW 200 MA",false,battery_.notSaved?R::Warning:R::Count);
            // The cable is to come out only where the battery may be given too much.
            if(battery_.failed() && battery_.rate.read)std::snprintf(chargeHint_,sizeof chargeHint_,battery_.tooFast()?"STILL %u MA: UNPLUG USB":"ONLY %u MA: TRYING AGAIN",unsigned(battery_.rate.read));
            else std::snprintf(chargeHint_,sizeof chargeHint_,"%s",battery_.failed()?"NO ANSWER: UNPLUG USB":"READ BACK FROM THE CHIP");
            add("CHARGES AT",K::Info,chargeRate_,chargeHint_,false,battery_.tooFast()?R::Warning:R::Count);
            break;
        default: break;
        }
        listModel_={"",items_.data(),n,offsets_[page_],theme_.textScale};
        dialogModel_={"RESTORE DEFAULTS?",manages_?"PHONE BRIDGE GOES OFF":"NODES + PHONE GO OFF",{{{"RESTORE",Accept},{"CANCEL",Cancel}}}};

        if(page_==Battery)dialogModel_={"3000 MAH OR MORE?","SMALLER CAN OVERHEAT",{{{"YES",Accept},{"CANCEL",Cancel}}}};
        frameModel_.title=titles[page_];
        frameModel_.back=asking_ || page_!=Top || hosted_;
        frameModel_.navigate=asking_ || page_!=Top?skateboard::Action(Navigate):hosted_?skateboard::exitAction:skateboard::Action(0);
        {const auto& symbols=handheld::headerSymbols();frameModel_.indicators={{symbols[0],symbols[1],symbols[2],symbols[3],symbols[4]}};}
        skateboard::withShellStatus(frameModel_,shell_,shellAction_);
        frameModel_.tabCount=0;
    }

    skateboard::Size size_;skateboard::Input& input_;skateboard::ScrollInput scrollInput_;
    Page page_=Top;Values values_{};
    battery::Shown battery_{};bool batteryThere_=false;uint32_t batteryPicks_=0;char chargeRate_[12]{},chargeHint_[28]{};
    std::array<int,pages+1> offsets_{};int pending_=0;uint32_t pendingGeneration_=0;
    bool asking_=false,valid_=false,hosted_=false,drivingNow_=false;char scanCost_[28]{};
    uint32_t revision_=0,restores_=0;const char* version_="DEV";char address_[18]{},bleAddress_[18]{},airName_[2][16]{},mapCredit_[40]{};
    const AboutLine* aboutLines_=nullptr;uint8_t aboutCount_=0,restoreRow_=1;
    skateboard::StatusItem shell_{};skateboard::Action shellAction_=0;
    std::array<std::array<char,12>,4> text_{};
    bool boardUpdate_=false,linkLocked_=false,manages_=false;const char* pairing_=nullptr;
    ownwatch::Shown own_{};bool ownSaid_=false,mappedNoRoom_=false;char ownText_[20]{},ownHint_[28]{};
    cardholds::Holds holds_{};char cardText_[1+cardholds::boards][20]{};
    std::array<skateboard::SettingItem,20> items_{};     // ABOUT with all it can say: nine of its own on a board with Bluetooth, ten lines, DEFAULTS.
    std::array<char,12> upload_{};skateboard::Role uploadRole_=skateboard::Role::Text;
    // SETTINGS has nine rows at most; TIME ZONE shows at most twelve at once.
    std::array<skateboard::ListRow,12> rows_{};skateboard::ListModel topModel_{};
    skateboard::SettingsListModel listModel_{};skateboard::DialogModel dialogModel_{};skateboard::FrameModel frameModel_{};
    skateboard::SettingsListScreen list_;skateboard::ListScreen top_;skateboard::DialogScreen dialog_;skateboard::ModalScreen confirm_;
    PageScreen inner_;skateboard::FrameScreen frame_;
    skateboard::Size screen_{};                  // Zero until a host says the screen is larger than this page.
    skateboard::Theme theme_=skateboard::sized(*themeChoices[defaultTheme].theme,size_);
};
}
