#pragma once
#include "board_names.h"
#include "vendor_index.h"
#include "alert_card.h"
#include "alert_trail.h"
#include "skateboard/core/client_link.h"
#include "skateboard/core/sightings.h"
#include "handheld_data.h"
#include "section_app.h"
#include "list_rest.h"
#include "direction.h"
#include "drone_facts.h"
#include "met_before.h"
#include "mine_list.h"
#include "tag_places.h"
#include "truck_group.h"
#include "finder.h"
#include "turn.h"
#include "radar.h"
#include "radar_screen.h"
#include "skateboard/instruments.h"
#include <cctype>
#include <cstring>
#include "skateboard/last_observation.h"
namespace lookout {
// The ALERTS section: what the detector has flagged, the watch list it checks
// against, and the hunt meter.
//
//   ALERTS   scrolling list, worst first: name, evidence, signal, with a bar
//            and the evidence word coloured by how strong it is. A row opens the
//            alert: its emblem, what such a thing is, why it was listed and its
//            signal over five minutes (alert_card.h), with DETAILS, FIND and
//            ACK. DETAILS is every fact there is, as a list.
//   WATCH    names to be told about. ADD opens the keyboard; a row asks before
//            removing.
//   FIND     the same alerts to pick one from, then one big signal reading for it (HUNT).
//
// Left alone, every alert is mock data and nothing here detects anything. A
// product with a detector of its own hands its alerts in with live(): the
// list, the alert page and the hunt meter then show those and no mock alert.
// The WATCH tab is a list of names kept here; nothing checks against it.
class AlertsApp final : public SectionApp {
    bool history_=false;
    static constexpr skateboard::Action OpenPressedMatch=9,OpenMore=15;
    MineList mine_{};trucks::TruckGroup trucks_{};const DroneFacts* drones_=nullptr;const TagPlaces* tagPlaces_=nullptr;bool here_=false;double hereNorth_=0,hereEast_=0;
public:
    enum Page : uint32_t {Alerts=1,Alert,Watch,WatchAdd,WatchRemove,Hunt,Pick,More,Around};
    static constexpr std::size_t watchCap=8,liveCap=skateboard::core::networkCapacity+2*skateboard::core::deviceCapacity,ackCap=256;
    enum Matched : uint8_t {ByUnknown=0,ByMaker,ByBluetooth,ByNetworkName,ByBroadcast,ByBleName,ByAir,ByOwnList};
    // Short enough to be drawn at the page's full text size in either orientation.
    static const char* matchedWord(uint8_t matched) {
        return matched==ByMaker?"MAKER ADDRESS":matched==ByBluetooth?"BLE SIGNATURE":matched==ByBleName?"BLE NAME":matched==ByNetworkName?"NETWORK NAME":matched==ByAir?"FROM THE AIR":matched==ByOwnList?"MY LIST":"ITS BROADCAST";
    }
    // What an air alert (src/air_alerts.h) was, in plain words for DETAILS: the thing seen, not a claim about it.
    static const char* airReads(const char* kind) {
        if(kind && !std::strcmp(kind,"PWNAGOTCHI"))return "A PWNAGOTCHI BEACON";
        if(kind && !std::strcmp(kind,"DEAUTH FLOOD"))return "A RUN OF KICKS AT ONE NETWORK";
        if(kind && !std::strcmp(kind,"EVIL TWIN"))return "SAME NAME SEEN LOCKED";       // Not the card's own words again.
        if(kind && !std::strcmp(kind,"SKIMMER?"))return "A SERIAL MODULE'S ADDRESS";
        if(kind && !std::strcmp(kind,"BT SERIAL"))return "A SERIAL MODULE'S NAME";
        return "SEEN IN THE AIR";
    }
    // The radio word of a row's small line. An air alert's kind is its own word, which the title already says.
    static const char* rowRadio(const char* kind) {
        if(!std::strcmp(kind,"WIFI CLIENT"))return "CLIENT";
        for(const char* air:{"PWNAGOTCHI","DEAUTH FLOOD","EVIL TWIN"})if(!std::strcmp(kind,air))return "WIFI";
        if(!std::strcmp(kind,"SKIMMER?") || !std::strcmp(kind,"BT SERIAL"))return "BT";
        return kind;
    }
    // The same for a row the manager told of: whose radio it was comes first.
    static const char* relayedRadio(const char* kind) {
        return !std::strcmp(kind,"BLE")?LOOKOUT_LARGE " BLE":!std::strcmp(kind,"SKIMMER?") || !std::strcmp(kind,"BT SERIAL")?LOOKOUT_LARGE " BT":!std::strcmp(kind,"WIFI CLIENT")?LOOKOUT_LARGE " CLIENT":LOOKOUT_LARGE " WIFI";
    }
    // What a row's name is, on its page. A device joined to a network has none: its row has that network's address there.
    static const char* nameLabel(const char* kind,const char* name) {
        uint8_t network[6];
        return !std::strcmp(kind,"WIFI CLIENT") && skateboard::core::clientNetworkOf(name,network)?"NETWORK":"NAME";
    }
    // A thing that matters only if it stays is raised when it is heard again so many minutes after it was
    // first heard, or sooner once it has been heard in enough places. Neither says it was heard all the while.
    static void reasonWord(char* out,std::size_t room,uint8_t evidence,bool persistence,uint8_t stayMinutes,bool cameAlong=false) {
        if(persistence && cameAlong)std::snprintf(out,room,"CAME ALONG");
        else if(persistence)std::snprintf(out,room,"%u MIN LATER",unsigned(stayMinutes));
        else if(evidence>=2)std::snprintf(out,room,"HIGH RULE");
        else if(evidence==1)std::snprintf(out,room,"POSSIBLE MATCH");
        else if(stayMinutes)std::snprintf(out,room,"HIGH AT %u MIN",unsigned(stayMinutes));
        else std::snprintf(out,room,"WEAK ALONE");
    }
    static constexpr uint32_t recentMs=60000; // Owner-approved provisional display policy, not detection or Hunt expiry.
    // One alert from a product's detector. `key` is its own for as long as it is listed and
    // never zero: what is open, hunted or acknowledged is remembered by it.
    struct LiveAlert {
        uint32_t key;char name[13];char why[15];const char* kind;
        uint8_t evidence;       // An alert's level: 0 low, 1 medium, 2 high.
        int8_t signal;uint16_t firstMinutes,lastSeconds;
        uint8_t address[6];bool ble;     // Whose signal it is, for a product that can follow one device closely.
        uint32_t heardAtMs=0;
        bool persistence=false; // Product promotion reason, independent of historical severity.
        // What the watchlist entry went by, and for an entry that alerts only on staying, how
        // many minutes that is: for saying in plain words why the row is listed at its level.
        uint8_t matched=0,stayMinutes=0;
        bool randomAddress=false;
        uint16_t raised=0;      // Which of the detector's warnings this was; a newer one has another number.
        bool seen=false;        // Acknowledged, and not new again since; or the holder's own.
        bool mine=false;        // On the holder's own list (mine_list.h).
        uint8_t channel=0;      // A network's channel, for a product that can sit on it while finding; 0 unknown.
        uint16_t together=0;    // The line that stands for its group (truck_group.h): how many addresses it is for. 0: any other.
        const char* what="";    // What the thing is when the entry's label is a maker's name: BODY CAM, PLATE READER. Empty: the label says.
        bool relayed=false;     // Told by the board that manages the nodes (told_alerts.h), not heard by this board's own radio.
        bool classic=false;     // A Bluetooth device heard by Classic alone: its row says BT where another's says BLE.
        uint8_t group=0;        // Its pack's line (TruckGroup::line) when it is one of a pack, else 0.
        uint32_t pack=0;        // And which pack that is, since a line is given to another in time.
        bool folded() const {return group && !together;}         // In a group, and another stands for it: kept, and on no list.
    };
    // What a row is called: its label, and with it how many it stands for. `why` stays the plain label.
    static constexpr std::size_t titleRoom=24;
    static const char* titled(char (&out)[titleRoom],const LiveAlert& a) {
        if(a.together>1)std::snprintf(out,sizeof out,"%s x%u",a.why,unsigned(a.together));
        else std::snprintf(out,sizeof out,"%s",a.why);
        return out;
    }
    // An acknowledged alert that goes unheard for this long and is then heard is new again: as
    // long as the detector waits before it warns of the same thing again.
    static constexpr uint32_t ackEndsMs=2*60000;
    // Whether this alert has been acknowledged, asked by the product for each one as it makes its
    // list, and answered in `seen`. Remembered by whose signal it is, so it holds when a table
    // drops the row and numbers it afresh. It ends when the alert is raised again (`raised`
    // differs), when its level rises, or when it was away for ackEndsMs.
    // And by whose hearing it was, this board's or a manager's: each numbers its own warnings, so with the two
    // remembered as one a manager's new telling was listed already acknowledged when its number happened to be
    // this board's, and two rows of one address each undid the other's acknowledgement at every list.
    // A group's is the group's own: it holds as more join and whichever stands for it, until another group. And a
    // truck's that stayed is that stay's, which going out of earshot for a while does not end (truck_group.h):
    // nobody is told of it again when it comes back, so it must not turn red either.
    bool stillSeen(const LiveAlert& a) {
        if(a.group)return trucks_.seen(a.group);
        const std::size_t i=ackIndex(a);
        if(i==ackCount_)return false;
        Ack& k=acks_[i];
        const bool stay=a.persistence && (trucks::grouped(a.why) || trucks_.stayed(a.address));
        if(a.evidence>k.evidence || a.raised!=k.raised || (!stay && int32_t(a.heardAtMs-k.heardAtMs)>=int32_t(ackEndsMs))) {
            acks_[i]=acks_[--ackCount_];return false;
        }
        if(int32_t(a.heardAtMs-k.heardAtMs)>0)k.heardAtMs=a.heardAtMs;
        return true;
    }
    MineList& mine() {return mine_;}
    const MineList& mine() const {return mine_;}
    trucks::TruckGroup& trucks() {return trucks_;}
    const trucks::TruckGroup& trucks() const {return trucks_;}
    // What the board knows besides the tables: what drones say of themselves, and where tags have been heard.
    void facts(const DroneFacts* drones,const TagPlaces* places) {drones_=drones;tagPlaces_=places;}
    // Whom to ask on how many earlier drives a thing was told (met_before.h), for DETAILS; and the zone its date is said in.
    void metBefore(met::Ask ask) {metAsk_=ask;}
    void timeZone(uint8_t id) {zone_=id;}
    // Where the holder is, for saying how far off a drone and its pilot are.
    // The 4.3" board, which hears from handhelds what they tell from the air: a row told it says the 3.5" handheld, not the 4.3".
    void manages(bool on) {manages_=on;}
    void here(bool fix,double latitude,double longitude) {here_=fix;hereNorth_=latitude;hereEast_=longitude;}
    uint32_t ackRevision() const {return ackRevision_;}       // Moves when one is acknowledged or that is taken back.
    // The detector's alerts as they now stand, worst first; at most liveCap are kept. Call it
    // whenever they change, with none when there are none. After the first call the mock
    // alerts are never shown again.
    // A value longer than DETAILS has room for at its full size, over as many rows as it needs, broken between
    // words: fourteen letters to a row, the label on the first. One row too long is drawn smaller, which is hard to read.
    static constexpr std::size_t valueRoom=14;
    void fieldInRows(const char* label,const char* value) {
        for(const char* at=value;*at;) {
            std::size_t take=0,space=0;
            while(at[take] && take<valueRoom){if(at[take]==' ')space=take;++take;}
            if(at[take] && at[take]!=' ' && space)take=space;
            field(at==value?label:"",text("%.*s",static_cast<int>(take),at));
            at+=take;while(*at==' ')++at;
        }
    }
    // The network name an air alert carries (an evil twin's, a flooded network's), whole: a row's own name has room for
    // twelve letters. Eight are kept, each by its row's key: a flood for each of its four places, this board's twin,
    // and those kept under a past key or told by a manager. With one, the kept twin lost its name to the next. The one
    // named first goes.
    void airNamed(uint32_t key,const char* name) {
        AirName* at=nullptr;
        for(AirName& n:airNames_)if(n.key==key)at=&n;
        if(!at){at=&airNames_[airNameNext_];airNameNext_=(airNameNext_+1)%airNames_.size();}
        at->key=key;std::snprintf(at->name,sizeof at->name,"%s",name?name:"");
    }
    const char* airNameOf(const LiveAlert& l) const {
        if(l.matched==ByAir)for(const AirName& n:airNames_)if(n.key==l.key)return n.name;
        return "";
    }
    // `folded`: how many more follow those, each in a group whose line is among them. They are on no list, but a
    // page open on one, a tap or a notice that means one, and RADAR's marks go on finding it.
    void live(const LiveAlert* list,std::size_t count,std::size_t folded=0) {
        struct Line {uint32_t key;uint8_t group;};std::array<Line,maxRows> shown{};std::size_t shownCount=0;      // The rows on screen, for a list that rests.
        const std::size_t shownFirst=listModel().windowFirst;
        if(live_ && listing() && rest_.resting(huntNow_))for(;shownCount<std::min(listModel().windowCount,shown.size()) && shownFirst+shownCount<liveCount_;++shownCount)
            shown[shownCount]={liveAlerts_[shownFirst+shownCount].key,liveAlerts_[shownFirst+shownCount].group};
        live_=true;liveCount_=std::min(count,liveCap);liveTotal_=std::min(count+folded,liveCap);
        // The holder's own device is seen whatever was acknowledged: without that its row lost MINE and its grey at
        // the next list, and ACK ALL stayed lit for it.
        for(std::size_t i=0;i<liveTotal_;++i){liveAlerts_[i]=list[i];const bool still=stillSeen(list[i]);liveAlerts_[i].seen=still || list[i].mine;}
        // Resting, each row on screen stays where it is. What is new is told as ever, and has its place once the list is made again.
        for(std::size_t k=0;k<shownCount && shownFirst+k<liveCount_;++k)for(std::size_t i=0;i<liveCount_;++i)
            if(shown[k].group?liveAlerts_[i].group==shown[k].group:liveAlerts_[i].key==shown[k].key) {
                if(i!=shownFirst+k){std::swap(liveAlerts_[i],liveAlerts_[shownFirst+k]);}
                break;
            }
        kept_=kept_ || shownCount;
        if(pressedKey_ && !findMatch(pressedKey_))pressedKey_=0;
        for(std::size_t i=0;i<liveTotal_;++i)if(skateboard::core::bleSignalAvailable(liveAlerts_[i].signal))trail_.add(liveAlerts_[i].key,liveAlerts_[i].signal,liveAlerts_[i].heardAtMs);
        if((current_==Alert || current_==More) && selectedIndex()!=none)lastSelected_=liveAlerts_[selectedIndex()];
        if(current_==Hunt && !free_ && !findsBle()) {  // A table's reading of what is being found, when it is a new one. Never of a Bluetooth device.
            const std::size_t index=huntedIndex();
            if(index!=none && (findsClassic()?classicNew(liveAlerts_[index].heardAtMs):liveAlerts_[index].heardAtMs!=tableReadAt_) && skateboard::core::bleSignalAvailable(liveAlerts_[index].signal))
                {tableReadAt_=liveAlerts_[index].heardAtMs;classicCameAt_=huntNow_;finder_.add(liveAlerts_[index].signal,tableReadAt_);}
        }
        // A signal a product is following is fresher than the table's: it is kept while HUNT shows it.
        if(current_!=Hunt)following_=false;
        else if(following_ && !free_){const std::size_t index=huntedIndex();if(index!=none)liveAlerts_[index].signal=followedDbm_;}
        rebuild();
    }
    // A kept alert was given another key (an air alert's, when its place went to another): what is open on it,
    // being found or under a finger goes with it, and not to the one that now has the old key.
    void keyMoved(uint32_t from,uint32_t to) {
        if(selectedKey_==from){selectedKey_=to;if(lastSelected_.key==from)lastSelected_.key=to;}
        if(huntedKey_==from)huntedKey_=to;
        if(pressedKey_==from)pressedKey_=to;
        for(AirName& n:airNames_)if(n.key==from)n.key=to;         // Its network's name is its own too.
    }
    const LiveAlert* findMatch(uint32_t key) const {
        const auto index=liveIndex(key);
        return index==none?nullptr:&liveAlerts_[index];
    }
    // This board's own row of what a manager told, by the same kind of radio at the same address.
    const LiveAlert* findOwn(const LiveAlert& told) const {
        for(std::size_t i=0;i<liveTotal_;++i) {
            const auto& a=liveAlerts_[i];
            if(!a.relayed && a.ble==told.ble && !std::strcmp(a.kind,told.kind) && std::equal(a.address,a.address+6,told.address))return &a;
        }
        return nullptr;
    }
    const LiveAlert* listed(std::size_t i) const {return live_ && i<liveCount_?&liveAlerts_[i]:nullptr;}      // The list's rows, in its order.
    // Whether two keys are one line of the list: the same row, or two of one group.
    bool sameLine(uint32_t a,uint32_t b) const {
        if(a==b)return a!=0;
        const auto *one=findMatch(a),*other=findMatch(b);
        return one && other && one->group && one->group==other->group;
    }
    skateboard::Action dispatch(skateboard::PointerEvent event,bool ready) override {
        if(!live_ || !listing())return SectionApp::dispatch(event,ready);
        if(event.phase==skateboard::PointerPhase::Down) {
            pressedKey_=0;press();
            if(ready && event.generation==generation()) {
                const auto action=hits(size()).at(event.point);
                if(action>=RowBase && action<RowBase+liveCount_)pressedKey_=liveAlerts_[action-RowBase].key;
            }
        }
        const auto action=SectionApp::dispatch(event,ready);
        rest_.touch(event.phase,liveScroll(action),huntNow_);
        // The toolkit validates the same row geometry, generation and drag intent.
        // Resolve the contact by its Down key even when the ranking changed under it.
        if(event.phase==skateboard::PointerPhase::Up && action>=RowBase && action<RowBase+liveCap)
            return pressedKey_?OpenPressedMatch:0;
        return action;
    }
    // True once, when a list that rested while it was given anew rests no longer: it is to be given again, in its own order.
    bool rested() {if(!kept_ || rest_.resting(huntNow_))return false;kept_=false;return true;}
    uint32_t focusKey() const {return current_==Alert || current_==More?selectedKey_:current_==Hunt && !free_?huntedKey_:0;}
    bool listing() const {return current_==Alerts || current_==Pick;}      // A page that lists the alerts.
    void history(bool on){history_=on;rebuild();}
    bool isLive() const {return live_;}
    std::size_t count() const {return live_?liveCount_:mock::alerts.size();}

    AlertsApp(skateboard::Input& input,skateboard::Size size):SectionApp(input,size) {
        for(const char* name:mock::watched)add(name);
        start();
    }
    void open(Page page) {following_=false;free_=false;huntFrom_=Alerts;current_=page==Watch || page==Hunt?page:Alerts;scroll()=0;rebuild();}
    void openMatch(const LiveAlert& match) {
        following_=false;free_=false;huntFrom_=Alerts;lastSelected_=match;selectedKey_=match.key;selected_=liveIndex(match.key);
        current_=Alert;scroll()=0;rebuild();
    }
    // Go straight to the hunt for one alert, for example from the alert bar.
    void hunt(std::size_t alert) {
        following_=false;free_=false;huntFrom_=Alerts;
        if(live_){if(alert<liveCount_){huntedKey_=liveAlerts_[alert].key;startFinding(liveAlerts_[alert]);}}
        else hunted_=std::min(alert,mock::alerts.size()-1);
        current_=Hunt;rebuild();
    }
    // Hunt a Bluetooth device that is on no alert: one picked from a list of what is near. The
    // product follows it and gives its signal with huntSignal(); until then the meter shows nothing
    // (findsBle()). Leaving the HUNT page ends it.
    // `classic`: one known by Bluetooth Classic alone. No radio of a handheld hears it: an ESP32-S31-Zero node asks, and
    // what it says comes by the list, with classicHeard(). So its readings are far apart, and say how near it is to that node.
    void huntDevice(const char* name,const uint8_t address[6],int8_t dbm,uint32_t heardAtMs,bool classic=false) {findFree(name,address,dbm,heardAtMs,false,0,classic);}
    bool findsClassic() const {
        if(huntingDevice())return freeClassic_;
        if(current_!=Hunt || !live_)return false;
        const std::size_t index=huntedIndex();return index!=none && liveAlerts_[index].ble && liveAlerts_[index].classic;
    }
    // One picked from a list, for whoever holds the list: an alert's own reading comes with live().
    bool findClassicTarget(uint8_t out[6]) const {
        if(!huntingDevice() || !freeClassic_)return false;
        std::copy(freeAddress_,freeAddress_+6,out);return true;
    }
    // The Classic device FIND shows, listed or alerted on: for a node that can ask after it again and again (classic_seek.h).
    bool seeksClassic(uint8_t out[6]) const {
        if(findClassicTarget(out))return true;
        if(!findsClassic())return false;
        const auto& a=liveAlerts_[huntedIndex()];
        if(!std::any_of(a.address,a.address+6,[](uint8_t b){return b!=0;}))return false;
        std::copy(a.address,a.address+6,out);return true;
    }
    void classicHeard(int8_t dbm,uint32_t heardAtMs) {
        if(!huntingDevice() || !freeClassic_ || !classicNew(heardAtMs) || !skateboard::core::bleSignalAvailable(dbm))return;
        tableReadAt_=followedAt_=freeTableAt_=heardAtMs;classicCameAt_=huntNow_;freeDbm_=dbm;finder_.add(dbm,heardAtMs);rebuild();
    }
    // Find a Wi-Fi network or client that is on no alert: as huntDevice(), with the channel it
    // was heard on (0 if not known), for a product that can sit its radio there. The meter begins at the level given here.
    void findWifi(const char* name,const uint8_t address[6],uint8_t channel,int8_t dbm,uint32_t heardAtMs) {findFree(name,address,dbm,heardAtMs,true,channel);}
    // While FIND shows a Wi-Fi target: its address and channel (0: not known), so the product
    // can sit its own radio there and hand over every frame heard from it. Never one that
    // radio cannot follow (findNo5Ghz).
    bool findWifiTarget(uint8_t out[6],uint8_t& channel) const {return wifiTarget(out,channel) && !(no5Ghz_ && channel>14);}
    // A product whose own radio has 2.4 GHz alone says so. A Wi-Fi target heard on 5 GHz is then
    // not handed to it to follow, and FIND says why it has no reading of its own.
    void findNo5Ghz(bool none) {if(none!=no5Ghz_){no5Ghz_=none;rebuild();}}
    // FIND now shows a Wi-Fi target that this product's radio cannot follow.
    bool findBeyond() const {uint8_t at[6];uint8_t channel=0;return no5Ghz_ && wifiTarget(at,channel) && channel>14;}
    // That target, for a product that can ask another radio to follow it (a node lent to sit on its channel).
    bool findBeyondTarget(uint8_t out[6],uint8_t& channel) const {return findBeyond() && wifiTarget(out,channel);}
    // What such a product says of the radio it asked, while findBeyond(): being asked, there (the page is then
    // as with a radio of the product's own on the channel, fed by huntSignal()), none to be had, or given back
    // because this FIND has had it for as long as one is kept. A product that asks nobody never calls it.
    enum class FindLend : uint8_t {None,Asking,Sitting,NoNode,GivenBack};
    void findLend(FindLend now) {if(now!=findLend_){findLend_=now;if(current_==Hunt)rebuild();}}
    // The way to what is being found. A product with a gyro says so, and while wantsTurn() hands in
    // how far the board has been turned, as it is measured; the page says which way to turn.
    void turnThere(bool on) {if(on!=turnThere_){turnThere_=on;rebuild();}}
    // For the bench line: of the devices on the scope, how many a turn placed and why the rest were not (too few
    // parts of the circle heard, too little rise and fall, too loose a fit), and the same for the one picked.
    struct RadarFit {
        unsigned known=0,few=0,flat=0,loose=0,bleKnown=0,round=0,bleRound=0;unsigned sectors[4]{};     // Heard in 0-3, 4-7, 8-13, 14+ parts of 24.
        bool picked=false,pickedBle=false,pickedKnown=false;int pickedCovered=0,pickedSwing=0,pickedWithin=0,pickedLevel=0;uint32_t pickedReadings=0;
    };
    const RadarFit& radarFit() const {return radarFit_;}
    bool wantsTurn() const {return radarOpen() || (current_==Hunt && live_ && (free_ || huntedIndex()!=none));}
    // RADAR (radar.h, radar_screen.h): everything in earshot on a scope. The product gives the room for it (it is
    // too large to sit inside this section on a board), opens it from its menu and, while radarOpen(), hands over
    // every reading of every device.
    void radarRoom(Radar* room) {radar_=room;rebuild();}
    bool radarThere() const {return radar_ && live_;}
    void openRadar() {
        if(!radarThere())return;
        following_=false;free_=false;huntFrom_=Alerts;current_=Around;
        radar_->clear();radarMakerKey_=0;radarMakerNoticed_=false;radarShown_.fill(0);radarSelected_=0;radarSolvedAt_=0;radarOpenedAt_=huntNow_;radarRelabel_=true;rebuild();
    }
    bool radarOpen() const {return current_==Around && radar_ && live_;}
    // A product whose readings come from many radios in many places (a board that manages nodes) says so: a mark
    // then lies by the radio that hears the thing loudest (manager_radar.h), and the page says that where a
    // handheld's says RANGE ONLY: so many BY LOUDEST RADIO, short enough for a wide page's own size of letter.
    void radarManyRadios(bool many) {radarMany_=many;}
    // RADAR's filters, after the marks' own actions (400 and up, one for each place in the radar's table): the
    // Wi-Fi count, the Bluetooth count, and the word for what is shown.
    static constexpr skateboard::Action RadarWifi=400+Radar::most,RadarBle=RadarWifi+1,RadarOnly=RadarWifi+2,RadarRange=RadarWifi+3;
    const RadarView& radarView() const {return radarView_;}
    uint32_t radarFrames() const {return radarFrames_;}          // How many frames of the beam's have been begun, for a product to time.
    // The frame now due is the beam's alone: nothing else on the page has changed since the last one.
    bool radarClockFrame() const {return radarClock_ && current_==Around;}
    // What that frame draws: a part whose words have changed, if there is one, else the wedge the beam has
    // crossed since the last. The run loop asks once, as the frame begins.
    skateboard::Repaint radarRepaint() {
        const int scale=theme().textScale;++radarFrames_;
        for(int which=0;which<RadarPage::parts;++which)if(radarDirty_&(1u<<which)) {
            radarDirty_&=static_cast<uint8_t>(~(1u<<which));
            const skateboard::Rect r=RadarPage::part(size(),scale,which);
            if(r.w>0 && r.h>0){radarView_.clip=r;return {r,true,false};}
        }
        skateboard::Rect r=RadarPage::swept(size(),scale,radarSweptFrom_,radarView_.beam);
        const skateboard::Rect names=RadarPage::labelSwept(radarView_,size(),scale,radarSweptFrom_,radarView_.beam);
        if(names.w>0 && names.h>0) {                          // A name that changed is drawn whole, with the wedge.
            const int x=std::min(r.x,names.x),y=std::min(r.y,names.y);
            r={x,y,std::max(r.x+r.w,names.x+names.w)-x,std::max(r.y+r.h,names.y+names.h)-y};
        }
        radarSweptFrom_=radarView_.beam;radarView_.clip=r;
        return {r,true,false};
    }
    // The whole page is about to be drawn, by anyone: nothing of the scope is left out.
    // `now`: the page is as it will be drawn (a frame from the clock's side), so the names are settled here;
    // otherwise an action is about to change it, and they are settled when it has.
    void radarWhole(bool now=false) {
        radarView_.clip={};radarDirty_=0;radarSweptFrom_=radarView_.beam;
        if(current_!=Around || !radar_)return;
        ++radarWholeFrames_;
        if(now)RadarPage::labelAll(radarView_,size(),theme().textScale);else radarRelabel_=true;
    }
    uint32_t radarWholeFrames() const {return radarWholeFrames_;}   // Whole pages drawn with RADAR open, for a product to count.
    void radarHeard(const uint8_t address[6],bool ble,int8_t dbm,uint32_t heardAtMs,const char* name=nullptr,uint8_t channel=0) {
        if(!radarOpen())return;
        float faced=facing_;turns_.facing(heardAtMs,faced);          // With no gyro the way faced never moves, and nothing is placed.
        radar_->heard(address,ble,dbm,heardAtMs,faced,name,channel);
    }
    void turned(float degrees,uint32_t ms,bool listening=true) {
        if(radarOpen()){facing_=degrees;turns_.add(degrees,ms);radar_->turned(degrees,ms);return;}
        if(current_!=Hunt)return;
        if(!upSet_){upAt_=degrees;upSet_=true;}
        facing_=degrees;turns_.add(degrees,ms);direction_.silence(degrees,ms,listening);
    }
    const Direction& direction() const {return direction_;}
    float facing() const {return facing_;}
    // ACK ALL, here and on the landing page. press() is its finger going down.
    void press() {pressedUnseen_=unseenSum();pressed_=true;}
    void ackAll() {
        // One that arrived while the finger was down has not been read: nothing is acknowledged, tap again.
        const bool same=!pressed_ || pressedUnseen_==unseenSum();pressed_=false;
        if(same)for(std::size_t i=0;i<liveCount_;++i)if(!liveAlerts_[i].seen)acknowledge(liveAlerts_[i]);
    }
    const AlertCard& card() const {return cardScreen_;}
    const AlertCardModel& cardModel() const {return card_;}
    const Finder& finder() const {return finder_;}
    const skateboard::FinderModel& finderModel() const {return finderModel_;}
    uint64_t vendorKey() const {return vendor_.wanted?vendor_.wanted:radarOpen()?radarMakerKey_:0;}
    void vendorResult(const vendor::Result& result) {
        if(vendor_.wanted){vendor_.cached=result;rebuild();return;}
        // RADAR: a Wi-Fi thing that gives no name is called by its maker. Whoever fetches sends an empty result
        // when it starts on a key, then the answer (vendor_names.h): the first empty one is that notice.
        if(!radarOpen() || !radarMakerKey_ || result.key!=radarMakerKey_)return;
        if(!result.name[0] && !radarMakerNoticed_){radarMakerNoticed_=true;return;}
        radarMaker(result.name);
    }
    bool huntingDevice() const {return free_ && current_==Hunt;}
    Page page() const {return current_;}
    std::size_t selected() const {return selected_;}
    std::size_t hunted() const {return hunted_;}
    bool acknowledged(std::size_t alert) const {
        if(!live_)return acked_ & (1u<<alert);
        return alert<liveTotal_ && liveAlerts_[alert].seen;
    }
    std::size_t unseen() const {std::size_t n=0;for(std::size_t i=0;i<count();++i)n+=!acknowledged(i);return n;}
    std::size_t watchCount() const {return watchCount_;}
    const char* watchName(std::size_t i) const {return watch_[i].data();}
    int level() const {return level_;}
    // While the HUNT page shows a live alert that is still heard: its level, 0 to 100, as on the
    // meter. Otherwise -1. For a product that beeps faster as the level rises.
    // The live alert on the HUNT page, if it is a Bluetooth device still heard: its address.
    bool huntTarget(uint8_t out[6]) const {
        if(huntingDevice()){if(freeWifi_ || freeClassic_)return false;std::copy(freeAddress_,freeAddress_+6,out);return true;}
        if(current_!=Hunt || !live_)return false;
        const std::size_t index=huntedIndex();
        if(index==none || !liveAlerts_[index].ble || liveAlerts_[index].classic)return false;      // A Classic one says nothing unasked: nothing to follow.
        std::copy(liveAlerts_[index].address,liveAlerts_[index].address+6,out);
        return true;
    }
    // FIND shows a Bluetooth device. The product follows it by its own radio, and only what that hears of it moves the
    // meter and the beep. A list's reading may be a node's, or another board's: how strong a thing is there says nothing
    // of how near it is to whoever holds this board, and beside a node it read as near for as long as the node heard it.
    bool findsBle() const {uint8_t at[6];return huntTarget(at);}
    // Age of the selected table observation, separate from followed advertisements.
    uint32_t huntTableAgeMs() const {
        if(huntingDevice())return huntNow_-freeTableAt_;
        const auto index=huntedIndex();
        return current_==Hunt && live_ && index!=none?huntNow_-liveAlerts_[index].heardAtMs:0;
    }
    // Lookout Hunt policy: three seconds for BLE advertisements, by this board's own radio alone, sixty for Wi-Fi passes.
    // The firmware advances this clock even while the display is busy.
    bool huntClock(uint32_t nowMs) {
        const bool wasLost=huntLost();huntNow_=nowMs;
        const bool due=(current_==Hunt && nowMs-paintedAt_>=repaintMs) || (current_==Around && nowMs-paintedAt_>=radarRepaintMs);   // The trace moves on, and the reading with it.
        if(wasLost==huntLost() && !due)return false;
        radarByClock_=true;rebuild();radarByClock_=false;radarClock_=current_==Around;return true;
    }
    bool huntLost() const {
        if(current_!=Hunt)return false;
        if(findsBle())return !following_ || uint32_t(huntNow_-followedAt_)>=bleLostMs;
        if(free_)return !skateboard::core::bleSignalAvailable(freeDbm_) || uint32_t(huntNow_-followedAt_)>=(freeClassic_?Finder::slow.lostMs:3000);
        if(!live_)return false;
        const auto index=huntedIndex();if(index==none)return false;
        const auto& a=liveAlerts_[index];
        return !skateboard::core::bleSignalAvailable(a.signal) || uint32_t(huntNow_-(following_?followedAt_:a.heardAtMs))>=(findsClassic()?Finder::slow.lostMs:60000u);
    }
    // Timestamp the advertisement itself; polling the same reading cannot renew it.
    // `steady` is a frame sent at one strength to everyone, such as a beacon. Others may be aimed or
    // weaker, so the direction uses them only for something that sends nothing steady.
    // `own` is that advertisement's strength by itself when `dbm` is a smoothed figure, or 0: the
    // direction needs the reading of the moment, since a smoothed one is late and the holder is turning.
    bool huntSignal(int8_t dbm,uint32_t heardAtMs,bool steady=true,int8_t own=0) {
        if(current_!=Hunt || !live_ || !skateboard::core::bleSignalAvailable(dbm))return false;
        const auto index=huntedIndex();
        if(!free_ && index==none)return false;
        const bool changed=huntLost() || (free_?freeDbm_:liveAlerts_[index].signal)!=dbm;
        finder_.add(dbm,heardAtMs);
        if(steady){steadyAt_=heardAtMs;steadyHeard_=true;}
        float faced=0;                                  // The same advertisement may be handed in again: once is enough.
        if((steady || !steadyHeard_ || heardAtMs-steadyAt_>5000) && (!turnedHeard_ || heardAtMs-turnedAt_>=8) && turns_.facing(heardAtMs,faced))
            {direction_.add(faced,own<0?own:dbm,heardAtMs);turnedAt_=heardAtMs;turnedHeard_=true;}
        followedAt_=heardAtMs;following_=true;
        if(free_)freeDbm_=dbm;
        else {liveAlerts_[index].signal=dbm;followedDbm_=dbm;}
        if(changed)rebuild();
        return changed;
    }
    int huntLevel() const {
        if(huntLost())return -1;
        if(findsClassic() && uint32_t(huntNow_-classicCameAt_)>=classicBeepMs)return -1;    // A few beeps for a reading, and quiet until the next: an old one is not beeped as news.
        if(huntingDevice())return std::max(0,std::min(100,(freeDbm_+95)*2));
        if(current_!=Hunt || !live_)return -1;
        const std::size_t index=huntedIndex();
        if(index==none)return -1;
        return std::max(0,std::min(100,(liveAlerts_[index].signal+95)*2));
    }

protected:
    uint32_t pageId() const override {return current_;}
    bool hasTabs() const {return listing() || current_==Watch || current_==Hunt;}
    bool first() const override {return current_==Around || (hasTabs() && !(current_==Hunt && huntFrom_!=Alerts));}
    Kind kind() const override {
        return current_==Alert && (!live_ || selectedIndex()!=none)?Kind::Custom:current_==Alert || current_==More?Kind::Detail:current_==WatchAdd?Kind::Keyboard:current_==WatchRemove?Kind::Dialog:
               current_==Hunt || current_==Around?Kind::Custom:Kind::List;
    }
    const skateboard::Screen& custom() const override {
        return current_==Alert?static_cast<const skateboard::Screen&>(cardScreen_):current_==Around?static_cast<const skateboard::Screen&>(radarPage_):finderScreen_;
    }
    static R evidenceRole(uint8_t e) {return e>=2?R::Danger:e==1?R::Warning:R::Muted;}
    static const char* evidenceWord(uint8_t e) {return e>=2?"HIGH":e==1?"MED":"LOW";}
    int signalNow(std::size_t alert) const {
        if(live_)return alert<liveTotal_?liveAlerts_[alert].signal:-100;
        const int phase=static_cast<int>((beat()+alert*3)%8);
        return mock::alerts[alert].signal+(phase<4?phase:8-phase)*2-4;
    }
    // One alert, from whichever source is in use. `gone`: a live alert that is no longer listed.
    // For a live alert `name` is why it was flagged, which is what a list of alerts should
    // say, and `device` is the thing's own name; for a mock one `device` is null.
    struct View {const char* kind;const char* name;const char* why;uint8_t evidence;unsigned firstMinutes,lastSeconds;bool drone,gone;const char* device;const char* what="";};
    static constexpr std::size_t none=~std::size_t{0};
    std::size_t liveIndex(uint32_t key) const {
        for(std::size_t i=0;i<liveTotal_;++i)if(key && liveAlerts_[i].key==key)return i;
        return none;
    }
    std::size_t selectedIndex() const {return live_?liveIndex(selectedKey_):selected_;}
    std::size_t huntedIndex() const {return live_?liveIndex(huntedKey_):hunted_;}
    View at(std::size_t i) const {
        if(!live_) {
            const auto& a=mock::alerts[i];
            return {a.kind,a.name,a.why,a.evidence,a.firstMinutes,static_cast<unsigned>((beat()+i)%5),a.drone,false,nullptr};
        }
        if(i>=liveTotal_)return {"","GONE","",0,0,0,false,true,nullptr};
        const auto& a=liveAlerts_[i];
        return {a.kind,a.why,a.why,a.evidence,a.firstMinutes,uint32_t(huntNow_-a.heardAtMs)/1000,false,false,a.name,a.what?a.what:""};
    }
    vendor::Detail vendor_{};
    // On which earlier drives it was told, when it was on any; nothing is said of one that was not, for a device that
    // changes its address never is. When it cannot be said just now, what this same row was last told stands.
    met::Ask metAsk_=nullptr;met::Found met_{};uint32_t metFor_=0;uint8_t zone_=0;
    void metFields(const LiveAlert& l) {
        if(!metAsk_ || met::leftOut(l.kind) || l.matched==ByOwnList)return;   // Met before it was on the holder's list, too: not said.
        met::Found found;
        if(metAsk_(l.address,l.ble,found)){met_=found;metFor_=l.key;}
        if(metFor_!=l.key || !met_.drives)return;
        char word[met::wordRoom];
        field("EARLIER",text("%s",met::drivesWord(word,met_)));
        field("LAST MET",text("%s",met::lastWord(word,met_,zone_)));
    }
    struct AirName {uint32_t key=0;char name[33]{};};
    std::array<AirName,8> airNames_{};uint8_t airNameNext_=0;
    std::array<std::array<char,40>,maxRows> rowLine_{};
    struct RowTitle {char text[titleRoom]{};};
    std::array<RowTitle,trucks::TruckGroup::lines> rowTitle_{};   // A pack's line needs one of its own.
    void build() override {
        vendor_.wanted=0;
        // With a detector's own alerts there is no WATCH tab: nothing checks against that list.
        if(hasTabs() && live_)tabs({history_?"OLD HIGH":"ALERTS","FIND"},current_==Alerts?0:1);
        else if(hasTabs())tabs({"ALERTS","WATCH","FIND"},current_==Alerts?0:current_==Watch?1:2);
        switch(current_) {
        case Alerts: case Pick: {
            title(current_==Pick?"PICK ONE":history_?"OLD HIGH":"ALERTS");
            if(current_==Pick && !count()) {
                auto& r=row("NO ALERTS TO FIND","");r.subtitle="MENU > FIND LISTS ALL NEARBY";r.action=0;r.smallerSecondary=true;
                break;
            }
            // Before the list is measured: the last row must scroll clear of the bar.
            if(current_==Alerts && live_ && unseen())primary("ACK ALL",R::AccentHigh,skateboard::Glyph::None);
            const auto window=windowedList(count(),skateboard::denseListRows);
            for(std::size_t i=window.first;i<window.first+window.count;++i) {
                const View a=at(i);const bool seen=acknowledged(i);
                char age[12];skateboard::lastHeardAge(age,sizeof age,a.lastSeconds);
                auto& r=row(live_ && i<liveCount_ && liveAlerts_[i].group?titled(rowTitle_[liveAlerts_[i].group].text,liveAlerts_[i]):a.name,"");r.action=RowBase+i;r.id=i+1;
                // Level, which radio heard it, what it is when the title is a maker's name, and how long ago.
                // Longer than the page's shared texts hold, so each row on screen has one of its own.
                auto& line=rowLine_[(i-window.first)%rowLine_.size()];
                // Portrait has room for 29 small characters beside the signal: AGO is said when it fits. One not
                // heard lately says that first, then what it is, with the level when both fit, or the radio.
                constexpr int room=29;
                const bool old=live_ && a.lastSeconds>=recentMs/1000;
                const char* level=evidenceWord(a.evidence);const bool classic=live_ && i<liveCount_ && liveAlerts_[i].classic;
                const char* radio=live_ && i<liveCount_ && liveAlerts_[i].relayed?(manages_?(liveAlerts_[i].ble?LOOKOUT_SMALL " BLE":LOOKOUT_SMALL " WIFI"):classic?LOOKOUT_LARGE " BT":relayedRadio(a.kind)):classic?"BT":rowRadio(a.kind);
                if(old) {
                    const int used=std::snprintf(line.data(),line.size(),"NOT RECENT %s %s %s",age,level,*a.what?a.what:radio);
                    // One the other handheld told keeps its level and whose it is, and lets go of which radio: DETAILS has that.
                    if(used>room && !*a.what && live_ && i<liveCount_ && liveAlerts_[i].relayed)std::snprintf(line.data(),line.size(),"NOT RECENT %s %s %s",age,level,manages_?LOOKOUT_SMALL:LOOKOUT_LARGE);
                    else if(used>room)std::snprintf(line.data(),line.size(),"NOT RECENT %s %s",age,*a.what?a.what:radio);
                } else {
                    const int used=std::snprintf(line.data(),line.size(),"%s %s%s%s %s",level,radio,*a.what?" ":"",a.what,age);
                    if(used>0 && used+4<=room)std::snprintf(line.data()+used,line.size()-used," AGO");
                }
                if(seen && live_) {
                    // Acknowledged: said first, and the least needed words give way to it.
                    const char* thing=*a.what?a.what:radio;
                    const int used=std::snprintf(line.data(),line.size(),"SEEN %s%s %s %s",old?"NOT RECENT ":"",level,thing,age);
                    if(used>room)std::snprintf(line.data(),line.size(),"SEEN %s%s %s",old?"NOT RECENT ":"",level,age);
                    if(liveAlerts_[i].mine)std::snprintf(line.data(),line.size(),"MINE %s%s %s",old?"NOT RECENT ":"",radio,age);
                }
                r.subtitle=line.data();
                const int signal=signalNow(i);
                r.signalBars=skateboard::lastSignalBars(signal);
                if(r.signalBars>=0)r.value=text("%d dBm",signal);   // The figure beside the bars, in their colour.
                r.signalRole=skateboard::lastSignalBarRole(signal,!old && !(seen && live_));
                r.smallerSecondary=true;
                r.mark=seen?R::Muted:evidenceRole(a.evidence);r.detail=evidenceWord(a.evidence);
                r.detailRole=seen?R::Muted:evidenceRole(a.evidence);r.valueRole=seen?R::Muted:R::Text;
            }
            break;
        }
        case Alert: case More: {
            const std::size_t index=selectedIndex();const View a=at(index);
            title(titleFits(a.name)?a.name:"ALERT");          // A long name is on the page itself, whole.
            if(a.gone) {
                field("STATE","NO LONGER HEARD");
                // The card's words were pointers into the list's row, and that row is now another alert's: left
                // as they were, the card named the other one. It says what was open, from the copy kept of it.
                card_=AlertCardModel{};
                if(lastSelected_.key && lastSelected_.key==selectedKey_) {
                    title(titleFits(lastSelected_.why)?lastSelected_.why:"ALERT");
                    field(nameLabel(lastSelected_.kind,lastSelected_.name),lastSelected_.name);
                    char age[12];skateboard::lastHeardAge(age,sizeof age,uint32_t(huntNow_-lastSelected_.heardAtMs)/1000);
                    const char* ago=text("%s AGO",age);
                    field("LAST HEARD",ago);
                    card_.name=lastSelected_.why;card_.level=evidenceWord(lastSelected_.evidence);card_.heard=ago;
                    card_.signal="NO SIGNAL";card_.extra="NO LONGER HEARD";card_.extraRole=R::Warning;
                }
                break;
            }
            // The same facts for the card and for the page behind DETAILS.
            const bool old=live_ && a.lastSeconds>=recentMs/1000,seen=acknowledged(index);
            char age[12];skateboard::lastHeardAge(age,sizeof age,a.lastSeconds);
            const int signal=signalNow(index);const bool heard=skateboard::core::bleSignalAvailable(signal);
            const char* ago=text("%s AGO",age);const char* dbm=heard?text("%d dBm",signal):"NO SIGNAL";
            card_={a.name,a.what,evidenceWord(a.evidence),seen?R::Muted:evidenceRole(a.evidence),ago,dbm,a.why,"",R::Muted,
                   heard?std::max(0,skateboard::lastSignalBars(signal)):0,nullptr,0,"SIGNAL, LAST 5 MIN",{}};
            const bool mine=live_ && liveAlerts_[index].mine;
            if(mine)card_.level="YOURS";
            else if(seen)card_.level=text("%s SEEN",evidenceWord(a.evidence));
            if(old){card_.extra="NOT RECENT";card_.extraRole=R::Warning;}
            else if(*a.what)card_.extra=a.name;
            if(!*a.what)for(const auto& t:thingWords)if(!std::strcmp(t.word,a.kind) && std::strcmp(a.name,a.kind))card_.what=a.kind;       // A mock alert's kind is what it is; not said twice when the title is it.
            const char* wears=live_?airNameOf(liveAlerts_[index]):"";
            card_.named=wears;
            // The network a twin wears, twelve letters to a row as the address is in two. Else the row's name, unless it is only its kind again.
            for(std::size_t from=0,length=std::strlen(wears);from<length;from+=12)field(from?"":"NETWORK",text("%.12s",wears+from));
            if(a.device && !*wears && std::strcmp(a.device,a.kind))field(nameLabel(a.kind,a.device),a.device);
            field("KIND",live_ && liveAlerts_[index].classic && !std::strcmp(a.kind,"BLE")?"BT":a.kind);if(*a.what)field("WHAT",a.what);
            if(live_ && liveAlerts_[index].relayed)field("HEARD BY",manages_?LOOKOUT_SMALL " HANDHELD":LOOKOUT_LARGE " HANDHELD");      // Its nodes' hearing, or its own: not this board's.
            if(live_) {
                const auto& l=liveAlerts_[index];
                field("ADDRESS",text("%02X:%02X:%02X:",l.address[0],l.address[1],l.address[2]));      // In two rows, at full size.
                field("",text("%02X:%02X:%02X",l.address[3],l.address[4],l.address[5]));
                field("VENDOR",vendor_.label(l.address,l.randomAddress));
                if(l.channel)field("CHANNEL",text("%u",unsigned(l.channel)));
            }
            field("STATE",mine?"YOURS":old?"NOT RECENT":seen?"SEEN":"NEW",!seen);
            field("LAST HEARD",ago);field("LAST SIGNAL",dbm);
            if(live_)if(const int best=trail_.best(selectedKey_))field("STRONGEST",text("%d dBm",best));
            field("FIRST",text("%u MIN AGO",a.firstMinutes));
            if(current_==More && live_ && !mine)metFields(liveAlerts_[index]);
            field("EVIDENCE",evidenceWord(a.evidence),a.evidence>=2);
            if(live_) {
                // In plain words: what about it was on the list, and why that makes this level.
                const auto& l=liveAlerts_[index];
                if(l.matched==ByAir)fieldInRows("FROM AIR",airReads(l.kind));     // Air evidence, not a watch-list match.
                else if(l.matched)field("MATCHED",l.classic && l.matched==ByBleName?"BT NAME":matchedWord(l.matched));
                const unsigned heardIn=l.stayMinutes && tagPlaces_?tagPlaces_->count(l.address):0;
                char reason[24];reasonWord(reason,sizeof reason,l.evidence,l.persistence,l.stayMinutes,heardIn>=TagPlaces::enough);
                field("REASON",text("%s",reason));
                card_.why=l.persistence?text("HERE AGAIN AFTER %u MIN",unsigned(l.stayMinutes)):!l.evidence && l.stayMinutes?text("HIGH IF HERE AT %u MIN",unsigned(l.stayMinutes)):
                          l.matched==ByAir?airReads(l.kind):
                          l.matched==ByMaker?"BY ITS MAKER'S ADDRESS":l.matched==ByNetworkName?"BY ITS NETWORK NAME":l.matched==ByBleName?"BY ITS BLUETOOTH NAME":l.matched==ByOwnList?"ON YOUR OWN LIST":
                          l.matched?"BY WHAT IT BROADCASTS":"ON THE WATCH LIST";
                if(l.stayMinutes && tagPlaces_)if(const unsigned places=tagPlaces_->count(l.address)) {
                    field("HEARD IN",text(places==1?"%u PLACE":"%u PLACES",places),places>=TagPlaces::enough);
                    if(l.persistence && places>=TagPlaces::enough)card_.why=text("CAME ALONG TO %u PLACES",places);
                }
                droneFields(l);
                line_=trail_.line(selectedKey_,huntNow_);card_.trace=line_.data();card_.traceCount=line_.size();
            } else field("WHY",a.why);
            if(a.drone) {
                // What a drone says about itself. Positions are never shown as coordinates here.
                field("ID","MOCK-0007");field("OPERATOR","POSITION SENT");field("HEIGHT","400 ft");field("SPEED","18 mph");
            }
            if(current_==More) {
                // FIND and ACK are on the card it came from. Here: whether the thing is the holder's own.
                if(live_)detailButtons(mine?"NOT MINE":mine_.full()?"LIST FULL":"MINE");
                break;
            }
            card_.footer={{{"DETAILS",OpenMore},{"FIND",ButtonA},{mine?"NOT MINE":seen?"UNACK":"ACK",ButtonB}}};
            detailButtons("FIND",acknowledged(index)?"UNACK":"ACK");
            break;
        }
        case Around: {
            title("RADAR");paintedAt_=huntNow_;radarClock_=false;
            if(!radarSolvedAt_ || huntNow_-radarSolvedAt_>=radarSolveMs)radarSolve();
            radarView_.beam=static_cast<uint16_t>((huntNow_-radarOpenedAt_)%radarTurnMs*1024/radarTurnMs);
            // Every name afresh, when the whole page is about to be drawn for something done on it (radarWhole).
            if(radarRelabel_ && !radarByClock_)RadarPage::labelAll(radarView_,size(),theme().textScale);
            radarRelabel_=false;
            break;
        }
        case Watch:
            title("WATCH LIST");
            for(std::size_t i=0;i<watchCount_;++i)row(watch_[i].data(),"REMOVE").valueRole=R::Muted;
            primary("ADD",R::AccentHigh,skateboard::Glyph::Ring,watchCount_<watchCap);
            status(text("%u/%u",static_cast<unsigned>(watchCount_),static_cast<unsigned>(watchCap)),R::Muted,skateboard::Glyph::None);
            break;
        case WatchAdd: title("ADD NAME");keys("NAME TO WATCH FOR");break;
        case WatchRemove: title("WATCH LIST");ask("REMOVE?",watch_[pending_].data(),"REMOVE");break;
        case Hunt: {
            title("FIND");paintedAt_=huntNow_;
            using T=Finder::Trend;
            const char* subject="";int dbm=0;bool nothing=false;
            if(free_){subject=freeName_;dbm=freeDbm_;}
            else if(live_) {
                const std::size_t index=huntedIndex();
                if(index==none)nothing=true;
                else {subject=liveAlerts_[index].why;dbm=liveAlerts_[index].signal;}
                if(nothing)subject=liveCount_?(huntedKey_?"GONE":"NOTHING TO FIND"):"NO ALERTS TO FIND";
            } else {subject=mock::alerts[hunted_].name;dbm=-90+level_/2;}
            // A target the product's own radio cannot follow (findNo5Ghz). One picked from a list has no reading
            // here at all; an alert still has what the table is given, a pass at a time.
            const bool away=!nothing && findBeyond();
            const bool beyond=away && findLend_!=FindLend::Asking && findLend_!=FindLend::Sitting;   // Followed after all, by another radio.
            const bool asking=away && findLend_==FindLend::Asking;
            const bool lost=!nothing && (huntLost() || (beyond && free_)),classic=!nothing && findsClassic();
            const bool begun=lost && findsBle() && !following_ && uint32_t(huntNow_-findingAt_)<bleLostMs;   // Not heard yet, and as yet no reason to say it cannot be.
            if(const int smooth=finder_.now(huntNow_))dbm=smooth;
            const int level=nothing || lost?0:Finder::level(dbm);
            const T trend=finder_.trend(huntNow_);
            const char* word=nothing?(huntedKey_?"NO LONGER HEARD":"PICK SOMETHING"):classic && !lost && trend==T::None?"CARRY THE S31-ZERO":beyond && (lost || trend==T::None)?(findLend_==FindLend::NoNode?"NO NODE TO LEND":findLend_==FindLend::GivenBack?"NODE GIVEN BACK":"THIS RADIO HAS NO 5 GHZ"):
                             asking && (lost || trend==T::None)?"ASKING A NODE":begun?"LISTENING":lost?"NOT HEARD":
                             trend==T::Warmer?"WARMER":trend==T::Colder?"COLDER":trend==T::Steady?"STEADY":"LISTENING";
            const R wordRole=nothing || lost?R::Muted:trend==T::Warmer?R::Success:trend==T::Colder?R::Warning:R::Text;
            traceBuf_=finder_.trace(huntNow_);
            const char* best=finder_.bestDbm()?text("BEST %d dBm  %lu S AGO",finder_.bestDbm(),static_cast<unsigned long>(finder_.bestAgeMs(huntNow_)/1000)):"";
            if(classic && finder_.bestDbm())best=text("S31-ZERO BEST %d dBm",finder_.bestDbm());
            if(beyond && free_){traceBuf_.fill(0);best=text("HEARD ON CH %u",static_cast<unsigned>(freeChannel_));}     // The list's one reading is not this page's.
            finderModel_={"",subject,nothing?"":beyond && free_?"NOT FOLLOWED":begun?"NOTHING YET":lost?"SIGNAL LOST":text("%d dBm",dbm),word,wordRole,level,
                          traceBuf_.data(),traceBuf_.size(),best,nothing || lost?R::Muted:level>=55?R::Danger:R::Warning,{}};
            if(turnThere_ && !nothing && !classic) {
                const auto& way=direction_.solve(huntNow_);
                // Weakest to strongest of what was heard, by the way faced at the time.
                float low=0,high=-200;
                for(std::size_t i=0;i<Direction::sectors;++i)if(const float v=direction_.level(i,huntNow_)){low=std::min(low,v);high=std::max(high,v);}
                for(std::size_t i=0;i<Direction::sectors;++i) {
                    const float v=direction_.level(i,huntNow_);
                    around_[i]=!v?255:high-low<3?50:static_cast<uint8_t>(std::lround((v-low)*100/(high-low)));
                }
                // The way faced when this began is up, and stays up: the needle moves as the holder does.
                finderModel_.dial={around_.data(),around_.size(),Direction::from(0,static_cast<int>(std::lround(upAt_))),
                                   Direction::from(upAt_,static_cast<int>(std::lround(facing_))),-1};
                if(way.known && !lost) {
                    const int off=Direction::from(facing_,way.toward);
                    finderModel_.dial.mark=Direction::from(upAt_,way.toward);
                    finderModel_.trend=off<=20 || off>=340?"AHEAD":off>=160 && off<=200?"TURN AROUND":off<180?"TURN RIGHT":"TURN LEFT";
                    finderModel_.trendRole=R::Success;
                } else if(!lost)
                    finderModel_.best=!way.round?text("TURN SLOWLY %d%%",std::min(99,way.covered*100/Direction::needSectors)):"NO CLEAR DIRECTION";
            }
            meter(subject,level,finderModel_.reading,word,finderModel_.role);       // The same figures, for a reader of the meter.
            break;
        }
        }
    }
    bool on(skateboard::Action action) override {
        if(hasTabs() && action>=TabBase && action<TabBase+(live_?2:3)) {
            const Page destination=action==TabBase?Alerts:!live_ && action==TabBase+1?Watch:Pick;
            if(destination!=current_) {
                following_=false;free_=false;huntFrom_=Alerts;current_=destination;     // FIND asks which: it never picks one itself.
            }
            return false;
        }
        switch(current_) {
        case Pick:
            if(action==OpenPressedMatch) {
                const std::size_t index=liveIndex(pressedKey_);pressedKey_=0;
                if(index!=none)findPicked(index);
            }
            else if(action>=RowBase && action<RowBase+count())findPicked(action-RowBase);
            break;
        case Alerts:
            if(action==OpenPressedMatch) {
                const auto* match=findMatch(pressedKey_);
                pressedKey_=0;
                if(match)openMatch(*match);
            }
            else if(action==Primary && live_)ackAll();
            else if(action>=RowBase && action<RowBase+count()) {
                selected_=action-RowBase;if(live_){lastSelected_=liveAlerts_[selected_];selectedKey_=lastSelected_.key;}
                current_=Alert;scroll()=0;
            }
            break;
        case More:
            if(action==Navigate)current_=Alert;
            else if(action==ButtonA && live_ && selectedIndex()!=none)own(liveAlerts_[selectedIndex()]);
            break;
        case Alert:
            if(action==Navigate)current_=Alerts;
            else if(action==OpenMore && (!live_ || selectedIndex()!=none)){current_=More;scroll()=0;}
            else if(live_ && selectedIndex()==none)break;                 // Gone: there is nothing to hunt or acknowledge.
            else if(action==ButtonA){following_=false;free_=false;huntFrom_=Alert;hunted_=selected_;huntedKey_=selectedKey_;current_=Hunt;
                                     const std::size_t index=huntedIndex();if(live_ && index!=none)startFinding(liveAlerts_[index]);}
            else if(action==ButtonB && live_) {
                auto& a=liveAlerts_[selectedIndex()];
                if(a.mine)own(a);
                else if(!a.seen)acknowledge(a);
                else if(a.group && trucks_.pack(a.group)!=a.pack)break;       // The line is another pack's since: read it again.
                else if(a.group){trucks_.see(a.group,false);a.seen=false;++ackRevision_;}
                else {const std::size_t i=ackIndex(a);if(i<ackCount_)acks_[i]=acks_[--ackCount_];a.seen=false;++ackRevision_;}
            }
            else if(action==ButtonB)acked_^=1u<<selected_;
            break;
        case Watch:
            if(action==Primary && watchCount_<watchCap){setEntry("");current_=WatchAdd;}
            else if(action>=RowBase && action<RowBase+watchCount_){pending_=action-RowBase;current_=WatchRemove;}
            break;
        case WatchAdd: if(action==Navigate)current_=Watch;break;
        case WatchRemove:
            if(action==Yes) {
                for(std::size_t i=pending_;i+1<watchCount_;++i)watch_[i]=watch_[i+1];
                --watchCount_;scroll()=0;
            }
            if(action==Yes || action==No || action==Navigate)current_=Watch;
            break;
        case Hunt:
            if(action==Navigate && huntFrom_!=Alerts){current_=huntFrom_;huntFrom_=Alerts;following_=false;}
            break;
        case Around:
            if(action>=RadarBase && action<RadarBase+static_cast<skateboard::Action>(Radar::most)){radarSelected_=action-RadarBase+1;radarSolvedAt_=0;}
            // The filters. One kind may be left off, never both: the other comes back on.
            else if(action==RadarWifi){radarNoWifi_=!radarNoWifi_;if(radarNoWifi_)radarNoBle_=false;radarSolvedAt_=0;}
            else if(action==RadarBle){radarNoBle_=!radarNoBle_;if(radarNoBle_)radarNoWifi_=false;radarSolvedAt_=0;}
            else if(action==RadarOnly){radarWhich_=static_cast<uint8_t>((radarWhich_+1)%3);radarSolvedAt_=0;}
            else if(action==RadarRange){radarRange_=static_cast<uint8_t>((radarRange_+1)%3);radarSolvedAt_=0;}
            break;
        }
        return false;
    }
    // OK on the keyboard: an empty name adds nothing.
    void typed(const char* name) override {if(name[0])add(name);current_=Watch;}
    bool ticked(uint32_t beat) override {
        const int wave=static_cast<int>(beat%10);
        level_=30+7*(wave<5?wave:10-wave);
        return listing() || current_==Alert || current_==More || current_==Hunt;   // RADAR draws by its own clock.
    }

private:
    AlertCardModel card_{};AlertCard cardScreen_{card_};AlertTrail trail_{};AlertTrail::Line line_{};
    void findPicked(std::size_t i) {
        following_=false;free_=false;huntFrom_=Pick;hunted_=i;current_=Hunt;
        if(live_){huntedKey_=liveAlerts_[i].key;startFinding(liveAlerts_[i]);}
    }
    void add(const char* name) {if(watchCount_<watchCap)std::snprintf(watch_[watchCount_++].data(),entryCap,"%s",name);}
    struct Ack {uint8_t address[6];const char* kind;uint8_t evidence;bool relayed;uint16_t raised;uint32_t heardAtMs;};
    std::array<Ack,ackCap> acks_{};std::size_t ackCount_=0;uint32_t ackRevision_=0,pressedUnseen_=0;bool pressed_=false;
    std::size_t ackIndex(const LiveAlert& a) const {
        std::size_t i=0;
        while(i<ackCount_ && (acks_[i].relayed!=a.relayed || !std::equal(a.address,a.address+6,acks_[i].address) || std::strcmp(acks_[i].kind,a.kind)))++i;
        return i;
    }
    // Yours, or no longer: the list is made again at once, as for an acknowledgement.
    void own(LiveAlert& a) {
        if(a.mine)mine_.remove(a.address);
        else if(!mine_.add(a.address))return;
        a.mine=!a.mine;a.seen=a.mine;++ackRevision_;
    }
    // What a drone says of itself. Places are given from where the holder stands, never as coordinates.
    void droneFields(const LiveAlert& l) {
        skateboard::core::RemoteId d;
        if(!drones_ || !drones_->of(l.address,d))return;
        using RemoteId=skateboard::core::RemoteId;char away[16];
        if(d.id[0]){field(d.idKind==1?"SERIAL":"ID","");field("",text("%s",d.id));}
        field("FLIGHT",droneState(d.status),d.status==3);
        if(d.height!=RemoteId::noMetres)field("HEIGHT",text("%d FT",static_cast<int>(std::lround(d.height*3.28084))));
        if(d.speed>=0)field("SPEED",text("%d MPH",static_cast<int>(std::lround(d.speed*0.223694))));
        if(d.placed())field("DRONE IS",here_?text("%s",awayWords(away,sizeof away,hereNorth_,hereEast_,d.latitude,d.longitude)):"NO GPS FIX HERE");
        if(d.pilotPlaced()) {
            // What the drone says this place is (skateboard remote_id.h): where its pilot is now, where it took
            // off, or a place fixed beforehand. The last two were both called TOOK OFF.
            const char* who=d.pilotPlace==1?"PILOT IS":d.pilotPlace==2?"FIXED AT":"TOOK OFF";
            const char* where=here_?text("%s",awayWords(away,sizeof away,hereNorth_,hereEast_,d.pilotLatitude,d.pilotLongitude)):"NO GPS FIX HERE";
            field(who,where,true);
            if(here_)card_.why=text("%s %s",who,where);
        }
        if(d.pilotId[0]){field("PILOT ID","");field("",text("%s",d.pilotId));}
    }
    void acknowledge(LiveAlert& a) {
        if(a.group) {                                  // Every row of it, or a notice about one behind the line stayed up.
            const uint8_t group=a.group;
            if(trucks_.pack(group)!=a.pack)return;     // Its line is another pack's since this was drawn, and nobody has read that.
            trucks_.see(group,true);++ackRevision_;
            for(std::size_t i=0;i<liveTotal_;++i)if(liveAlerts_[i].group==group)liveAlerts_[i].seen=true;
            return;
        }
        std::size_t i=ackIndex(a);
        if(i==ackCount_) {
            if(ackCount_<ackCap)++ackCount_;
            else {i=0;for(std::size_t n=1;n<ackCap;++n)if(int32_t(acks_[n].heardAtMs-acks_[i].heardAtMs)<0)i=n;}   // The longest unheard makes way.
        }
        acks_[i]={{},a.kind,a.evidence,a.relayed,a.raised,a.heardAtMs};std::copy(a.address,a.address+6,acks_[i].address);
        a.seen=true;++ackRevision_;
    }
    // The alerts not acknowledged, as one number: another when one is added, or raised again.
    uint32_t unseenSum() const {
        uint32_t sum=0;
        // A group's line is one thing whoever stands for it and however many have joined: another only when the group is.
        for(std::size_t i=0;i<liveCount_;++i)if(!liveAlerts_[i].seen)sum+=liveAlerts_[i].group?(liveAlerts_[i].pack+1)*2246822519u+1:(liveAlerts_[i].key^uint32_t(liveAlerts_[i].raised)<<12^uint32_t(liveAlerts_[i].evidence)<<28)*2654435761u+1;
        return sum;
    }
    Page current_=Alerts;
    std::size_t selected_=0,hunted_=0,pending_=0,watchCount_=0;
    uint32_t acked_=0;int level_=30;
    uint32_t huntNow_=0,followedAt_=0,freeTableAt_=0;
    ListRest rest_;bool kept_=false;
    int8_t followedDbm_=0;bool following_=false;
    Page huntFrom_=Alerts;         // Where the arrow on the hunt leads: the alert, or the list it was picked from. Alerts: out.
    bool free_=false;char freeName_[16]{};uint8_t freeAddress_[6]{};int8_t freeDbm_=0;
    LiveAlert lastSelected_{};
    // FIND: the readings of what is being found, and the page drawn from them.
    // The maker's name for every Wi-Fi contact of the key asked for, in capitals and cut to fit; with none,
    // they are marked as asked and left without. Then the next one is asked for.
    void radarMaker(const char* name) {
        char maker[21]{};
        for(std::size_t i=0;name && name[i] && i<sizeof maker-1;++i)maker[i]=static_cast<char>(std::toupper(static_cast<unsigned char>(name[i])));
        const uint64_t key=radarMakerKey_;
        radar_->each([&](Radar::Contact& c){
            if(c.ble || vendor::key(c.address)!=key)return true;
            c.makerTried=true;
            if(maker[0] && !c.name[0]){std::memcpy(c.name,maker,sizeof maker);c.byMaker=true;}
            return true;});
        radarMakerKey_=0;radarMakerNoticed_=false;radarMakerNext();
    }
    void radarMakerNext() {
        if(radarMakerKey_ && huntNow_-radarMakerAt_<5000)return;      // One at a time; an answer that never comes is given up.
        if(radarMakerKey_){radarMaker(nullptr);return;}
        radar_->each([&](Radar::Contact& c){
            if(c.ble || c.name[0] || c.makerTried)return true;
            const uint64_t key=vendor::key(c.address);
            if(!key){c.makerTried=true;return true;}
            radarMakerKey_=key;radarMakerNoticed_=false;radarMakerAt_=huntNow_;
            return false;});
    }
    // RADAR's marks: worked out once a second (the beam goes round between), the loudest first, alerts before all.
    void radarSolve() {
        radarSolvedAt_=huntNow_?huntNow_:1;
        radarMakerNext();
        Radar::Seen* const seen=radar_->scratch();
        radar_->unpinAll();
        for(std::size_t i=0;i<liveTotal_;++i)radar_->pin(liveAlerts_[i].address);
        const std::size_t heard=radar_->solve(huntNow_,seen,Radar::most);
        // The filters, before the loudest are chosen for the glass: with a kind off, or only the named wanted, the
        // glass is filled from what is left. An alert is on the glass whatever is asked for.
        const auto alerting=[&](const Radar::Contact& c) {
            for(std::size_t k=0;k<liveTotal_;++k)if(liveAlerts_[k].ble==c.ble && !std::memcmp(liveAlerts_[k].address,c.address,6))return true;
            return false;
        };
        std::size_t kept=0,matching=0;
        for(std::size_t i=0;i<heard;++i) {
            const auto& c=*seen[i].contact;const bool alert=alerting(c);
            // Near: -70 dBm and louder, a room or two away. Close: -55 and louder, the same room.
            const bool near=radarRange_==0 || alert || c.level()>=(radarRange_==1?-70:-55);
            const bool which=near && (radarWhich_==0 || alert || (radarWhich_==1 && c.name[0]));
            matching+=which;
            if(!which || (!alert && (c.ble?radarNoBle_:radarNoWifi_)))continue;
            if(kept<radarDots_.size())seen[kept++]=seen[i];      // Kept in their order, moved up over the ones left out.
        }
        const std::size_t drawn=kept;
        // The scope is filled from its middle to its rim whatever the place: the loudest of those drawn is nearest,
        // the quietest at the rim, and between them each lies half by its level and half by its rank, so a room
        // full of things of nearly one loudness does not heap them on one ring.
        int loud=-120,quiet=0;
        for(std::size_t i=0;i<drawn;++i){loud=std::max(loud,seen[i].contact->level());quiet=std::min(quiet,seen[i].contact->level());}
        std::size_t n=0,placed=0;const Radar::Seen* picked=nullptr;const RadarDot* dot=nullptr;
        RadarFit fit{};
        unsigned wifi=0,ble=0;
        for(std::size_t i=0;i<drawn;++i) {
            const auto& c=*seen[i].contact;
            const LiveAlert* alert=nullptr;
            for(std::size_t k=0;k<liveTotal_ && !alert;++k)if(liveAlerts_[k].ble==c.ble && !std::memcmp(liveAlerts_[k].address,c.address,6))alert=&liveAlerts_[k];
            const skateboard::ItemId id=static_cast<skateboard::ItemId>(radar_->index(&c)+1);
            auto& d=radarDots_[n];
            std::size_t louder=0;
            for(std::size_t k=0;k<drawn;++k)louder+=seen[k].contact->level16>c.level16;
            const int byRank=drawn>1?static_cast<int>(100-louder*100/(drawn-1)):100,byLevel=loud>quiet?(c.level()-quiet)*100/(loud-quiet):100;
            const int wanted=std::max(1,(byRank+byLevel)/2);
            uint8_t& shown=radarShown_[id-1];                  // It glides to its ring; it does not jump there.
            shown=static_cast<uint8_t>(!shown || std::abs(wanted-shown)<4?wanted:shown+(wanted-shown)/3);
            d={id,alert?alert->why:c.name[0]?c.name:c.ble?"BLUETOOTH":"HIDDEN WI-FI",c.level(),shown,
               seen[i].known,alert!=nullptr,c.ble,c.name[0]!=0,0,0,0,alert?evidenceRole(alert->evidence):R::Muted,static_cast<skateboard::Action>(RadarBase+id-1)};
            d.toward(seen[i].known?seen[i].ahead:c.spot());
            placed+=seen[i].known;(c.ble?ble:wifi)+=1;
            {   // For the bench line: why each is or is not placed.
                const auto& s=seen[i];
                if(s.known)++fit.known;else if(!s.round)++fit.few;else if(s.swingDb<Direction::needSwingDb)++fit.flat;else ++fit.loose;
                ++fit.sectors[s.covered<4?0:s.covered<8?1:s.covered<14?2:3];
                if(c.ble){fit.bleKnown+=s.known;fit.bleRound+=s.round;}
                fit.round+=s.round;
            }
            if(id==radarSelected_){picked=&seen[i];dot=&d;}
            ++n;
        }
        if(!picked && n){radarSelected_=radarDots_[0].id;picked=&seen[0];dot=&radarDots_[0];}   // An alert if there is one, else the loudest.
        if(!n)radarSelected_=0;
        radarReading_[0]=radarState_[0]=0;
        if(picked){fit.picked=true;fit.pickedBle=picked->contact->ble;fit.pickedKnown=picked->known;fit.pickedCovered=picked->covered;fit.pickedSwing=picked->swingDb;fit.pickedWithin=picked->within;fit.pickedReadings=picked->contact->readings;fit.pickedLevel=picked->contact->level();}
        radarFit_=fit;
        if(picked && picked->known) {
            const int hour=((picked->ahead+15)/30+11)%12+1;
            std::snprintf(radarReading_,sizeof radarReading_,picked->ahead<=15 || picked->ahead>=345?"%d dBm AHEAD":"%d dBm %d O'CLOCK",dot->dbm,hour);
        } else if(picked && !dot->ble && picked->contact->channel)std::snprintf(radarReading_,sizeof radarReading_,"%d dBm WI-FI CH %u",dot->dbm,unsigned(picked->contact->channel));
        else if(picked)std::snprintf(radarReading_,sizeof radarReading_,"%d dBm %s",dot->dbm,dot->ble?"BLUETOOTH":"WI-FI");
        // The scope shows how near, by loudness. It shows which way only for what a turn has placed, and says which.
        if(placed)std::snprintf(radarState_,sizeof radarState_,"%u PLACED OF %u",unsigned(placed),unsigned(heard));
        else if(heard)std::snprintf(radarState_,sizeof radarState_,radarMany_?"%u BY LOUDEST RADIO":"RANGE ONLY: %u",unsigned(std::min<std::size_t>(heard,999)));
        radarView_.dots=radarDots_.data();radarView_.count=n;radarView_.selected=radarSelected_;
        radarView_.wifi=wifi;radarView_.ble=ble;radarView_.heard=static_cast<unsigned>(matching);radarView_.placed=static_cast<unsigned>(placed);
        radarView_.wifiOff=radarNoWifi_;radarView_.bleOff=radarNoBle_;radarView_.some=radarWhich_!=0;
        radarView_.heardWord=radarWhich_==1?"NAMED":radarWhich_==2?"ALERTS":"HEARD";
        radarView_.wifiAction=RadarWifi;radarView_.bleAction=RadarBle;radarView_.onlyAction=RadarOnly;
        radarView_.range=radarRange_;radarView_.rangeAction=RadarRange;
        radarView_.level=dot?std::max(0,std::min(100,(dot->dbm+95)*100/60)):-1;
        radarView_.levelRole=dot && dot->alert?dot->role:dot && dot->ble?R::Success:R::Accent;
        radarView_.name=dot?dot->label:heard?"NONE SHOWN":"LISTENING";radarView_.reading=radarReading_;radarView_.state=radarState_;radarView_.stateGood=placed>0;
        // Which words have changed since they were last drawn: each gets a small frame of its own (radarRepaint).
        unsigned alertMarks=0;for(std::size_t i=0;i<n;++i)alertMarks+=radarDots_[i].alert;       // A big screen counts them beside the scope.
        const uint32_t now[5]={static_cast<uint32_t>(placed)*4u+radarRange_,static_cast<uint32_t>(matching)+alertMarks*65536u,wifi,ble,0};
        for(int i=0;i<4;++i)if(now[i]!=radarWords_[i]){radarWords_[i]=now[i];radarDirty_|=static_cast<uint8_t>(1u<<i);}
        uint32_t said=2166136261u;
        for(const char* text:{radarView_.name,radarView_.reading,radarView_.state})for(;*text;++text)said=(said^static_cast<uint8_t>(*text))*16777619u;
        said^=static_cast<uint32_t>(radarView_.level)*31u+radarSelected_;
        if(size().width>size().height)for(std::size_t i=0;i<n && i<12;++i)said=(said^radarDots_[i].id)*16777619u+static_cast<uint32_t>(radarDots_[i].dbm);
        if(said!=radarWords_[4]){radarWords_[4]=said;radarDirty_|=16;}
    }
    static constexpr uint32_t repaintMs=250,radarRepaintMs=30,radarSolveMs=1000,radarTurnMs=5000;
    bool radarNoWifi_=false,radarNoBle_=false,radarMany_=false;uint8_t radarRange_=0,radarWhich_=0;       // 0 everything, 1 the named, 2 the alerts.
    static constexpr skateboard::Action RadarBase=400;                // RadarBase and up, one for each place in the radar's table: a mark on the scope.
    Radar* radar_=nullptr;skateboard::ItemId radarSelected_=0;char radarReading_[28]{},radarState_[28]{};
    uint64_t radarMakerKey_=0;uint32_t radarMakerAt_=0;bool radarMakerNoticed_=false;
    std::array<uint32_t,5> radarWords_{};uint16_t radarSweptFrom_=0;uint8_t radarDirty_=0;bool radarClock_=false,radarByClock_=false,radarRelabel_=false;uint32_t radarWholeFrames_=0;
    uint32_t radarSolvedAt_=0,radarOpenedAt_=0,radarFrames_=0;std::array<uint8_t,Radar::most> radarShown_{};
    std::array<RadarDot,RadarPage::most> radarDots_{};
    RadarView radarView_{};RadarPage radarPage_{radarView_};RadarFit radarFit_{};
    static constexpr uint32_t bleLostMs=3000;           // A Bluetooth device this long unheard is lost.
    uint32_t findingAt_=0;                              // When the page was opened on what it shows.
    void startFinding(const LiveAlert& a) {startFinding(a.signal,a.heardAtMs,a.ble,a.ble && a.classic);}
    // A list says its age in whole seconds, so one reading read twice may seem a second apart; two are seldom under two.
    bool classicNew(uint32_t heardAtMs) const {return int32_t(heardAtMs-tableReadAt_)>1500;}
    static constexpr uint32_t classicBeepMs=3000;uint32_t classicCameAt_=0;bool freeClassic_=false;
    void startFinding(int8_t dbm,uint32_t heardAtMs,bool ble,bool classic) {
        classicCameAt_=heardAtMs;finder_.clear(classic?Finder::slow:Finder::quick);tableReadAt_=heardAtMs;findingAt_=huntNow_;direction_.clear();steadyHeard_=turnedHeard_=upSet_=false;upAt_=facing_;
        if((!ble || classic) && skateboard::core::bleSignalAvailable(dbm))finder_.add(dbm,heardAtMs);      // The list's own reading of a Bluetooth device is not this page's (findsBle()).
    }
    void findFree(const char* name,const uint8_t address[6],int8_t dbm,uint32_t heardAtMs,bool wifi,uint8_t channel,bool classic=false) {
        freeWifi_=wifi;freeClassic_=classic;freeChannel_=channel;startFinding(dbm,heardAtMs,!wifi,classic);
        freeTableAt_=heardAtMs;followedAt_=heardAtMs;following_=false;huntFrom_=Alerts;
        std::snprintf(freeName_,sizeof freeName_,"%s",name && name[0]?name:"UNNAMED");
        std::copy(address,address+6,freeAddress_);freeDbm_=dbm;free_=true;
        current_=Hunt;rebuild();
    }
    Direction direction_{};TurnLog turns_{};std::array<uint8_t,Direction::sectors> around_{};
    float facing_=0,upAt_=0;bool upSet_=false;uint32_t steadyAt_=0,turnedAt_=0;bool turnThere_=false,steadyHeard_=false,turnedHeard_=false;
    Finder finder_{};std::array<int8_t,Finder::traceLength> traceBuf_{};
    skateboard::FinderModel finderModel_{};skateboard::FinderScreen finderScreen_{finderModel_};
    uint32_t paintedAt_=0,tableReadAt_=0;bool freeWifi_=false,no5Ghz_=false;uint8_t freeChannel_=0;FindLend findLend_=FindLend::None;
    bool wifiTarget(uint8_t out[6],uint8_t& channel) const {
        if(huntingDevice()){if(!freeWifi_)return false;std::copy(freeAddress_,freeAddress_+6,out);channel=freeChannel_;return true;}
        if(current_!=Hunt || !live_)return false;
        const std::size_t index=huntedIndex();
        if(index==none || liveAlerts_[index].ble)return false;
        std::copy(liveAlerts_[index].address,liveAlerts_[index].address+6,out);channel=liveAlerts_[index].channel;
        return true;
    }
    bool live_=false,manages_=false;std::size_t liveCount_=0,liveTotal_=0;uint32_t selectedKey_=0,huntedKey_=0,pressedKey_=0;
    std::array<LiveAlert,liveCap> liveAlerts_{};
    std::array<std::array<char,entryCap>,watchCap> watch_{};
};
}
