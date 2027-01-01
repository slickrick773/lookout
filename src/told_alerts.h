#pragma once
// What a board that manages nodes has told its holder, said on to the handhelds riding beside it and taken
// there (Skateboard's Alerts frame, core/node_link.h). Those handhelds' nodes hand what they hear to the
// manager, so without this a handheld's banner, tone and ALERTS page are silent about all of it.
//
// Nobody answers the frame. A handheld that is not the manager is away from the meeting channel for about
// half of every pass of its own (measured: 6.2 to 6.6 seconds of every 12.5), so what
// it misses comes in runs of seconds and not one frame in two. So the sender makes a frame a second while
// anything is unfinished, says each alert `sayings` times, the least said first, and is silent when there is
// nothing unfinished. Twenty-four sayings a second apart span nearly two of those passes. The listener tells
// an alert by its sender and its number: the same one again is counted and let go.
//
// The same the other way: a handheld that is a node of the manager hands it what it hears, and what is told from the
// air itself on another channel than the meeting one would stop at the handheld. So it says those two (handedOn) to
// the manager and no other, which acknowledges, and the manager lists and tells them as its own.
//
// And a radio node to its own board, of a run of frames that throw clients off, or a Pwnagotchi's beacon (fromRun).
//
// A match with the holder's own list (own_watch.h) has no number the other board would know: it goes as OwnWatch::onLink,
// which is on no list, at a level of its own (HisLevel), which a board from before that leaves alone: told there as a manager's alert it
// took the bar from that board's own. One that Lookout's own list raises as well goes
// by its entry there, with a mark that it is his too (OnHisList), so that it has the place on the other board that it has without.
//
// Pure: frames in and out. No radio, no clock, no allocation. One caller at a time for each class: the board
// keeps its tasks apart.
#include "air_alerts.h"
#include "skateboard/core/node_link.h"
#include "skateboard/core/own_watch.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace lookout::told {
namespace link=skateboard::core::nodelink;

// What is told from the air itself (src/air_alerts.h) has no place in the list. These are its numbers in the
// frame, in an alert marked AlertOffList. A number with no word here is one a later build tells.
enum AirRule : uint16_t {Pwnagotchi=1,EvilTwin=2,DeauthFlood=3,Skimmer=4,SerialModule=5};
inline uint16_t airRule(const char* word) {
    if(!word)return 0;
    return !std::strcmp(word,airalert::pwnagotchiWord)?Pwnagotchi:!std::strcmp(word,airalert::twinWord)?EvilTwin:!std::strcmp(word,airalert::floodWord)?DeauthFlood:!std::strcmp(word,skimmer::word)?Skimmer:!std::strcmp(word,serialmodule::word)?SerialModule:0;
}
inline const char* airWord(uint16_t rule) {
    return rule==Pwnagotchi?airalert::pwnagotchiWord:rule==EvilTwin?airalert::twinWord:rule==DeauthFlood?airalert::floodWord:rule==Skimmer?skimmer::word:rule==SerialModule?serialmodule::word:nullptr;
}
// Marks of the product's own, beside the kit's (link::AlertMark), on an alert that is on the holder's own list too: that it is, and
// that Lookout's own list tells it as a MED. Its level in the frame is his, HIGH.
enum HisMark : uint8_t {OnHisList=0x80,MedOnLookouts=0x40};
// The level of one that is on his list alone, HIGH where it is known.
inline constexpr uint8_t HisLevel=4;
inline bool hisAlone(const link::Alert& a) {return !(a.marks&link::AlertOffList) && a.entry==skateboard::core::OwnWatch::onLink;}
inline bool ofHis(const link::Alert& a) {return hisAlone(a) || (!(a.marks&link::AlertOffList) && (a.marks&OnHisList));}
inline uint8_t levelOfHis(const link::Alert& a) {return a.entry==skateboard::core::OwnWatch::onLink?0:a.marks&MedOnLookouts?1:2;}   // 0: on his list alone.
// Which radio heard it, in the words a row and the card's log already use. Null: one with no meaning yet.
inline const char* radioWord(uint8_t radio) {
    return radio==link::AlertWifi?"WIFI":radio==link::AlertBluetooth?"BLE":radio==link::AlertWifiClient?"WIFI CLIENT":nullptr;
}
// The same where it must say that the radio was the manager's or its nodes' and not this board's: the
// card's log, and the small line of an ALERTS row.
inline const char* managerRadioWord(uint8_t radio) {
    return radio==link::AlertBluetooth?"MGR BLE":radio==link::AlertWifiClient?"MGR WIFI CLIENT":"MGR WIFI";
}
// And on the manager, of one a handheld told it.
inline const char* handRadioWord(uint8_t radio) {
    return radio==link::AlertBluetooth?"HAND BLE":radio==link::AlertWifiClient?"HAND WIFI CLIENT":"HAND WIFI";
}
// What a handheld says on to the manager it is a node of: the two found only in frames the radio itself hears. A twin
// the manager finds itself in the networks it is handed, and a list's match in the devices.
inline bool handedOn(const link::Alert& a) {return (a.marks&link::AlertOffList) && (a.entry==Pwnagotchi || a.entry==DeauthFlood);}
// What a listener calls an alert it cannot name, in the card's log (its screen names the board by its size, lookout_app.h): its place in the sender's list means nothing here.
inline constexpr const char* unnamedWord="MANAGER ALERT";
// An ALERTS row's key for one of these: this, and the alert's number. No table's row and no air event has it.
inline constexpr uint32_t keySpace=0xB2000000u;
inline constexpr bool keyed(uint32_t key) {return (key&0xFFFF0000u)==keySpace;}

// A sum of a list, for two boards to know whether an entry's number means the same to both: how many
// entries of each kind, and every entry's label, level and stay. Never 0, which in the frame is "not said".
template<class List> uint16_t listSum(const List& list) {
    uint32_t h=2166136261u;
    auto byte=[&h](uint8_t b){h=(h^b)*16777619u;};
    auto two=[&byte](std::size_t v){byte(static_cast<uint8_t>(v));byte(static_cast<uint8_t>(v>>8));};
    two(list.count);two(list.bleCount);two(list.nameCount);
    const std::size_t total=list.count+list.bleCount+list.nameCount;
    for(std::size_t w=1;w<=total && w<=0xFFFF;++w) {
        const uint16_t which=static_cast<uint16_t>(w);
        for(const char* c=list.label(which);c && *c;++c)byte(static_cast<uint8_t>(*c));
        byte(0);byte(list.tier(which));byte(list.alertAfterMinutes(which));
    }
    const uint16_t sum=static_cast<uint16_t>(h^(h>>16));
    return sum?sum:1;
}

// An alert for the frame from what was told from the air. The name is a twin's network, whole.
inline link::Alert fromAir(const airalert::Findings::Event& e) {
    link::Alert a;
    a.level=e.evidence>=2?link::AlertHigh:link::AlertWarn;a.radio=airalert::byClassic(e.key)?link::AlertBluetooth:link::AlertWifi;a.marks=link::AlertOffList|(airalert::byClassic(e.key)?link::AlertClassic:0);a.entry=airRule(e.label);
    std::memcpy(a.address,e.address,6);a.signal=e.signal;a.channel=e.channel;
    std::snprintf(a.name,sizeof a.name,"%s",e.name);
    return a;
}

// A run a node on its round heard (airalert::Passing), for its board; and the board's side: each one in a frame of its own
// node's to `to(alert)`, or into the board's findings (nodeRunsTo). False: not such a frame, or one that lies about itself. A node tells of nothing else, and
// what else is in its frame is left.
// Its level is one of its own: a handheld from before this, which takes every such frame for a manager's, lets an alert
// alone whose level it does not know, and would else tell of the one flood once for each node.
inline constexpr uint8_t RunLevel=3;
inline link::Alert fromRun(const airalert::Passing::Run& r,uint32_t nowMs,AirRule rule=DeauthFlood) {
    link::Alert a;
    a.number=r.number;a.level=RunLevel;a.radio=link::AlertWifi;a.marks=link::AlertOffList;a.entry=rule;
    std::memcpy(a.address,r.address,6);a.signal=r.signal;a.channel=r.channel;
    const uint32_t seconds=(nowMs-r.heardAtMs)/1000;a.ageSeconds=static_cast<uint8_t>(seconds>255?255:seconds);
    return a;
}
template<class To> bool nodeRuns(const uint8_t* frame,std::size_t length,To to) {
    link::AlertsReader reader;
    if(!reader.begin(frame,length))return false;
    link::Alert a;while(reader.next(a))if(a.level==RunLevel && handedOn(a))to(a);
    return true;
}
// On the task Findings::frame() is called on.
inline bool nodeRunsTo(airalert::Findings& air,const uint8_t* frame,std::size_t length,uint32_t nowMs) {
    return nodeRuns(frame,length,[&air,nowMs](const link::Alert& a) {
        const uint32_t heardAt=nowMs-a.ageSeconds*1000u;
        if(a.entry==Pwnagotchi)air.handedBeacon(a.signal,a.channel,heardAt,nowMs);else air.handed(a.address,a.signal,a.channel,heardAt,nowMs);
    });
}

// The manager's side: what is being said, and the next frame when one is due.
class Teller {
public:
    static constexpr std::size_t most=16;          // Alerts being said at once.
    static constexpr uint8_t sayings=24;           // How many times each is said.
    static constexpr uint32_t everyMs=1000;        // A frame this often, while anything is unfinished.
    // `first`: the first alert's number. A board gives a random one, so that a board started again is not
    // taken for saying what it said before.
    explicit Teller(uint16_t first=0):number_(first) {}
    // A new alert, said from the next frame on. Its number is given here, whatever it came with. With every
    // place taken, the one said most gives way: it has had the most chances to be heard. Of two said as
    // often, the one told first. But one that is on the holder's list alone gives way before any of Lookout's own, and takes the
    // place of none: with every place Lookout's it is not said on. One line of his can meet a street of networks.
    uint16_t tell(link::Alert alert,uint32_t nowMs) {
        std::size_t at=most;
        for(std::size_t i=0;i<most;++i)if(!slots_[i].left){at=i;break;}
        if(at==most) {
            at=0;
            const auto older=[this](const Slot& a,const Slot& b){return static_cast<uint16_t>(number_-a.alert.number)>static_cast<uint16_t>(number_-b.alert.number);};
            for(std::size_t i=1;i<most;++i) {
                const Slot &a=slots_[i],&b=slots_[at];const bool his=hisAlone(a.alert);
                if(his!=hisAlone(b.alert)?his:a.left!=b.left?a.left<b.left:older(a,b))at=i;
            }
            ++gaveWay_;
        }
        alert.number=number_++;
        if(slots_[at].left && hisAlone(alert) && !hisAlone(slots_[at].alert)){++told_;return alert.number;}
        slots_[at].alert=alert;slots_[at].toldMs=nowMs;slots_[at].left=sayings;
        ++told_;
        return alert.number;
    }
    // The frame to send now, written into `out`: its length, or 0 when none is due or nothing is unfinished.
    // `own` is the end of this board's address and `list` the sum of its list. The least said go first, then
    // the higher level, then the newer; one that does not fit beside those has the next frame.
    // What is on the holder's list alone has the room that is left, and a frame of nothing else holds off none with one of Lookout's own.
    std::size_t step(uint8_t* out,std::size_t room,uint8_t network,const uint8_t own[3],uint16_t list,uint32_t nowMs) {
        lastCount_=0;
        bool lookouts=false;for(const Slot& s:slots_)lookouts|=s.left && !hisAlone(s.alert);
        if(lookouts?begun_ && nowMs-lastMs_<everyMs:!unfinished() || (begun_ && nowMs-lastMs_<everyMs) || (begunHis_ && nowMs-lastHisMs_<everyMs))return 0;
        link::AlertsWriter writer(out,room);
        if(!writer.begin(network,own,list,sequence_))return 0;
        bool tried[most]{};
        for(;;) {
            std::size_t best=most;
            for(std::size_t i=0;i<most;++i)if(slots_[i].left && !tried[i] && (best==most || before(slots_[i],slots_[best],nowMs)))best=i;
            if(best==most)break;
            tried[best]=true;
            link::Alert a=slots_[best].alert;
            const uint32_t seconds=(nowMs-slots_[best].toldMs)/1000;
            a.ageSeconds=static_cast<uint8_t>(seconds>255?255:seconds);
            if(!writer.add(a))continue;
            last_[lastCount_++]=static_cast<uint8_t>(best);--slots_[best].left;++said_;
        }
        if(!writer.count())return 0;
        if(lookouts){begun_=true;lastMs_=nowMs;}else {begunHis_=true;lastHisMs_=nowMs;}
        ++sequence_;++frames_;
        return writer.size();
    }
    // The radio did not take the frame step() just made: its sayings do not count, and are said again.
    void notSent() {
        for(std::size_t i=0;i<lastCount_;++i){++slots_[last_[i]].left;--said_;}
        if(lastCount_){--sequence_;--frames_;++refused_;}
        lastCount_=0;
    }
    // The board it was for acknowledged that frame: what was in it has arrived, and is said twice more at the most, for
    // a board that took it in the moment it was starting.
    void arrived() {
        for(std::size_t i=0;i<lastCount_;++i)if(slots_[last_[i]].left>2)slots_[last_[i]].left=2;
        lastCount_=0;
    }
    std::size_t unfinished() const {std::size_t n=0;for(const Slot& s:slots_)n+=s.left!=0;return n;}
    uint32_t told() const {return told_;}          // Alerts given to it.
    uint32_t frames() const {return frames_;}      // Frames made and taken by the radio.
    uint32_t said() const {return said_;}          // Sayings of an alert in those, every repeat counted.
    uint32_t refused() const {return refused_;}    // Frames the radio did not take.
    uint32_t gaveWay() const {return gaveWay_;}    // Alerts that lost their place before they were said out.
private:
    struct Slot {link::Alert alert;uint32_t toldMs=0;uint8_t left=0;};
    static bool before(const Slot& a,const Slot& b,uint32_t nowMs) {
        if(hisAlone(a.alert)!=hisAlone(b.alert))return hisAlone(b.alert);
        if(a.left!=b.left)return a.left>b.left;
        const auto level=[](const link::Alert& of){return ofHis(of)?levelOfHis(of):of.level;};      // By Lookout's own list, on his as well or not.
        if(level(a.alert)!=level(b.alert))return level(a.alert)>level(b.alert);
        if(a.toldMs!=b.toldMs)return nowMs-a.toldMs<nowMs-b.toldMs;
        return static_cast<int16_t>(a.alert.number-b.alert.number)<0;                               // Told together: in that order, whatever place each has.
    }
    Slot slots_[most];
    uint8_t last_[most]{};std::size_t lastCount_=0;
    uint16_t number_,sequence_=0;uint32_t lastMs_=0,lastHisMs_=0;bool begun_=false,begunHis_=false;
    uint32_t told_=0,frames_=0,said_=0,refused_=0,gaveWay_=0;
};

// The handheld's side: each alert of each sender taken once, however often it is said, and kept until the
// board's loop asks for it. take() is quick and waits for nothing, for a radio's own task; the board keeps
// take() and next() apart.
class Heard {
public:
    // Alerts lately taken, known again by sender and number; and as many of those on the holder's list alone, apart: a street of
    // them made a camera's number forgotten while it was still being said, and it was told again.
    static constexpr std::size_t remembered=32;
    static constexpr std::size_t waitingMost=8;    // Taken and not yet asked for.
    // A sender says an alert out in well under a minute. After this long its number is forgotten, so a
    // sender started again, or one whose numbers have gone round, is not taken for repeating itself.
    static constexpr uint32_t forgetMs=300000;
    struct One {
        link::Alert alert;
        uint16_t list=0;                           // The sender's sum of its list.
        uint8_t from[3]{};                         // The end of the sender's address.
        uint32_t toldMs=0;                         // When the sender told it, by this board's clock.
    };
    // One frame of the link. False: not an Alerts frame, or one that lies about itself.
    bool take(const uint8_t* frame,std::size_t length,const uint8_t from[3],uint32_t nowMs) {
        link::AlertsReader reader;
        if(!reader.begin(frame,length)){++bad_;return false;}
        ++frames_;
        if(sequenced_ && !std::memcmp(from,lastFrom_,3)) {
            const uint16_t ahead=static_cast<uint16_t>(reader.sequence()-lastSequence_);
            if(ahead && ahead<0x8000)missed_+=static_cast<uint32_t>(ahead-1);
        }
        sequenced_=true;std::memcpy(lastFrom_,from,3);lastSequence_=reader.sequence();
        link::Alert a;
        while(reader.next(a)) {
            if(known(from,a.number,nowMs)){++repeats_;continue;}
            const bool his=hisAlone(a);
            if(waiting_==waitingMost && (his || !letGoOfHis())){++noRoom_;continue;}      // Not remembered, so its next saying is taken.
            Known& k=known_[his][knownAt_[his]];knownAt_[his]=(knownAt_[his]+1)%remembered;
            std::memcpy(k.from,from,3);k.number=a.number;k.atMs=nowMs;k.used=true;
            One& one=queue_[(first_+waiting_++)%waitingMost];
            one.alert=a;one.list=reader.list();std::memcpy(one.from,from,3);
            one.toldMs=nowMs-static_cast<uint32_t>(a.ageSeconds)*1000;
            ++taken_;
        }
        return true;
    }
    // The next one taken and not yet handed on. False: none.
    bool next(One& out) {
        if(!waiting_)return false;
        out=queue_[first_];first_=(first_+1)%waitingMost;--waiting_;
        return true;
    }
    uint32_t frames() const {return frames_;}      // Frames taken whole.
    uint32_t taken() const {return taken_;}        // Alerts taken, each once.
    uint32_t repeats() const {return repeats_;}    // Sayings of one already taken, let go.
    uint32_t missed() const {return missed_;}      // Frames not heard, by the sender's numbers.
    uint32_t noRoom() const {return noRoom_;}      // Sayings let go because the loop had not caught up.
    uint32_t bad() const {return bad_;}            // Frames refused.
private:
    struct Known {uint8_t from[3]{};uint16_t number=0;uint32_t atMs=0;bool used=false;};
    bool known(const uint8_t from[3],uint16_t number,uint32_t nowMs) const {
        for(const auto& room:known_)for(const Known& k:room)if(k.used && k.number==number && !std::memcmp(k.from,from,3) && nowMs-k.atMs<forgetMs)return true;
        return false;
    }
    // One of Lookout's own has come and all the places of what waits are taken: the newest that is only his gives its own up, and is
    // taken at its next saying.
    bool letGoOfHis() {
        for(std::size_t n=waiting_;n--;) {
            const One& one=queue_[(first_+n)%waitingMost];
            if(!hisAlone(one.alert))continue;
            for(Known& k:known_[1])if(k.used && k.number==one.alert.number && !std::memcmp(k.from,one.from,3))k.used=false;
            for(;n+1<waiting_;++n)queue_[(first_+n)%waitingMost]=queue_[(first_+n+1)%waitingMost];
            --waiting_;--taken_;++noRoom_;return true;
        }
        return false;
    }
    Known known_[2][remembered];std::size_t knownAt_[2]{};
    One queue_[waitingMost];std::size_t first_=0,waiting_=0;
    uint8_t lastFrom_[3]{};uint16_t lastSequence_=0;bool sequenced_=false;
    uint32_t frames_=0,taken_=0,repeats_=0,missed_=0,noRoom_=0,bad_=0;
};

// One of these as a line of the card's match log, in the file's own column order:
// ms,radio,list,tier,address,name,channel,dbm,where. The radio column says it was the manager's hearing.
// `label` is this board's word for it and `where` this board's own place as "lat,lon", or "," with no fix:
// the manager says no place. A name is whole, with anything that would break a column made an underscore.
// A Bluetooth device's maker number is not in the frame, so its column is empty. The line's length, or 0
// if it would not fit.
inline std::size_t matchRow(char* out,std::size_t cap,uint32_t ms,const link::Alert& a,const char* label,const char* where,bool hand=false) {
    char clean[link::alertNameMost+1];std::size_t n=0;
    for(;a.name[n] && n<sizeof clean-1;++n){const char c=a.name[n];clean[n]=c<32 || c>126 || c==',' || c=='"'?'_':c;}
    clean[n]=0;
    char detail[8]="";
    if(a.channel && a.radio!=link::AlertBluetooth)std::snprintf(detail,sizeof detail,"%u",static_cast<unsigned>(a.channel));
    const int length=std::snprintf(out,cap,"%lu,%s,%s,%s,%02X:%02X:%02X:%02X:%02X:%02X,%s,%s,%d,%s\n",static_cast<unsigned long>(ms),hand?handRadioWord(a.radio):a.marks&link::AlertClassic?"MGR BT CLASSIC":managerRadioWord(a.radio),
                                   label && *label?label:unnamedWord,a.level>=link::AlertHigh?"ALERT":"WARN",
                                   a.address[0],a.address[1],a.address[2],a.address[3],a.address[4],a.address[5],clean,detail,static_cast<int>(a.signal),
                                   where && *where?where:",");
    return length>0 && length<static_cast<int>(cap)?static_cast<std::size_t>(length):0;
}
} // namespace lookout::told
