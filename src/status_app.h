#pragma once
#include "handheld_data.h"
#include "node_health.h"
#include "section_app.h"
namespace lookout {
// The STATUS section.
//
//   STATUS       six cards: battery, storage, memory, uptime, nodes, version. A product with
//                scanners of its own shows eight: how the Wi-Fi scan is running (sweeping every
//                channel, or fixed on one), the radio nodes, and how long ago a pass finished.
//   DIAGNOSTICS  the self-check results, coloured by how they came out.
//   LOGS         scrolling event log, newest first, with a bar coloured by level.
//
// Mock readings and a mock log.
class StatusApp final : public SectionApp {
public:
    enum Page : uint32_t {Status=1,Diagnostics,Logs,Gps};
    StatusApp(skateboard::Input& input,skateboard::Size size):SectionApp(input,size) {start();}
    void open(Page page=Status) {current_=page;rebuild();}
    // The host knows how many nodes are alive; this page only shows it.
    void nodesAlive(std::size_t count) {nodes_=count;}
    // What the board reports, for the BATTERY and STORAGE cards; until it is given they show
    // the mock's. `battery` is a percentage or -1 for no reading; `card` is 1 mounted, 0 not,
    // -1 not tried yet.
    // None: a board whose Wi-Fi is its nodes' alone, holding no node and hearing no word of a scan. No fault, and no scan.
    enum class ScanState { Starting, Healthy, Failed, Stalled, None };
    static constexpr uint32_t stallMs=45000;
    static ScanState scanState(uint32_t passes,bool failed,uint32_t lastPassMs,uint32_t nowMs) {
        if(failed)return ScanState::Failed;
        if(!passes)return ScanState::Starting;
        return nowMs-lastPassMs>stallMs?ScanState::Stalled:ScanState::Healthy;
    }
    static ScanState scanState(uint32_t passes,bool failed,uint32_t lastPassMs,uint32_t nowMs,bool none) {
        const ScanState told=scanState(passes,failed,lastPassMs,nowMs);
        return none && told!=ScanState::Healthy?ScanState::None:told;      // Word still arriving is a scan, whoever sends it.
    }
    struct Board {
        int battery=-1;bool charging=false;int card=-1;
        unsigned memoryFreeKb=0;uint32_t wifiPasses=0,blePasses=0;
        std::size_t networks=0,devices=0,probes=0;
        bool scanning=false;     // The product has scanners of its own: show their figures, and nothing that is mock.
        uint32_t saved=0,dropped=0,unbalanced=0;const char* worstSource="";   // As LookoutApp::Power.
        int gps=-1;unsigned satellites=0,inView=0;   // -1 no GPS heard, 0 heard and no fix, 1 a fix; satellites used and in view.
        bool acceptNodes=false;
        // The NODES switch as set, how many nodes are reporting, whether one heard earlier has
        // gone, and whether the live ones are finishing sweeps.
        bool nodesOn=false;unsigned nodes=0;bool nodesMissing=false;NodeScanState nodeScan=NodeScanState::Unknown;
        bool gpsDated=false;double latitude=0,longitude=0;
        bool wifiFailed=false,bleFailed=false;uint32_t wifiAt=0,bleAt=0;
        bool wifiNone=false;     // As LookoutApp::Power: no Wi-Fi scan of its own and no node held.
        bool nodesElsewhere=false; // Another board runs the nodes, and this one works for it.
    };
    // The Wi-Fi scan, told as each pass ends: when that was on the clock tick() is given, and the
    // one channel the scan is set to stay on, or zero while it sweeps them all.
    void wifiPass(uint32_t atMs,uint8_t fixedChannel) {
        const bool changed=!passed_ || fixedChannel!=wifiChannel_;
        passed_=true;passAtMs_=atMs;wifiChannel_=fixedChannel;
        if(changed)rebuild();
    }
    bool tick(uint32_t nowMs) override {nowMs_=nowMs;return SectionApp::tick(nowMs);}
    void board(const Board& now) {board_=now;reported_=true;rebuild();}
    void board(const Board& now,uint32_t observedAtMs) {nowMs_=observedAtMs;board(now);}
    uint32_t acceptNodesRequests() const {return acceptNodesRequests_;}
    Page page() const {return current_;}

protected:
    uint32_t pageId() const override {return current_;}
    bool first() const override {return true;}
    Kind kind() const override {return current_==Gps && reported_ && board_.scanning?Kind::Custom:(current_==Status || current_==Gps)?Kind::Cards:current_==Diagnostics?Kind::Facts:Kind::List;}
    void build() override {
        const bool real=reported_ && board_.scanning;
        if(real)tabs({"STATUS","CHECKS","GPS"},current_==Gps?2:current_-1);else tabs({"STATUS","CHECKS","LOGS"},current_-1);
        title(current_==Status?"STATUS":current_==Diagnostics?"DIAGNOSTICS":current_==Gps?"GPS":"LOGS");
        if(real && current_==Status && board_.acceptNodes) {
            status("CURRENT NODES",R::Warning,skateboard::Glyph::None);
            primary("ACCEPT",R::Warning,skateboard::Glyph::None);
        } else if(real && current_==Status && board_.nodesOn && !board_.nodes)
            status("NO LIVE NODES",R::Warning,skateboard::Glyph::None);
        if(current_==Status) {
            if(reported_) {
                card("BATTERY",board_.battery<0?"NO READING":text(board_.charging?"%d%% CHARGING":"%d%%",board_.battery));
                card("STORAGE",board_.card>0?"OK":board_.card==0?"NO CARD":"NOT USED YET");
            } else {card("BATTERY","72%");card("STORAGE","OK");}
            if(real) {
                card("MEM FREE",text("%u KB",board_.memoryFreeKb));
                // What the Wi-Fi scan is set to do. With NODES on this board stays on the meeting
                // channel and hears the others only through nodes.
                card("WIFI SCAN",wifiChannel_?text("FIXED CH %u",static_cast<unsigned>(wifiChannel_)):"SWEEPING");
                card("NODES",!board_.nodesOn?"OFF":board_.nodesElsewhere?"OTHER BOARD":!board_.nodes?"NONE LIVE":board_.nodesMissing?text("%u LIVE, LOST",board_.nodes):
                     board_.nodeScan==NodeScanState::Healthy?text("%u SCANNING",board_.nodes):
                     board_.nodeScan==NodeScanState::Starting?text("%u STARTING",board_.nodes):
                     board_.nodeScan==NodeScanState::Stalled?text("%u STALLED",board_.nodes):text("%u LIVE",board_.nodes));
                {
                    const unsigned long seconds=uint32_t(nowMs_-passAtMs_)/1000;
                    card("LAST PASS",!passed_ || int32_t(nowMs_-passAtMs_)<0?(passed_?"0 S AGO":"NONE YET"):
                         seconds<120?text("%lu S AGO",seconds):text("%lu MIN AGO",seconds/60));
                }
                card("WIFI",text("%u NETS",static_cast<unsigned>(board_.networks)));
                card("BLE",text("%u DEVICES",static_cast<unsigned>(board_.devices)));
                return;
            }
            card("MEM FREE","61%");
            card("UPTIME",text("%02lu:%02lu",static_cast<unsigned long>(beat()*2/60),static_cast<unsigned long>(beat()*2%60)));
            card("NODES",text("%u LIVE",static_cast<unsigned>(nodes_)));card("VERSION","0.1");
        } else if(current_==Gps && real) {
            const bool heard=board_.gps>=0, fixed=board_.gps>0;
            card("GPS",fixed?"FIX":heard?"NO FIX":"NOT HEARD");
            card("GEOTAG",fixed && board_.gpsDated?"READY":fixed?"WAIT DATE":"WAIT FIX");
            card("SATS USED",fixed?text("%u",board_.satellites):"--");
            card("IN VIEW",heard?text("%u",board_.inView):"--");
            card("LATITUDE",fixed?text("%.5f",board_.latitude):"--");
            card("LONGITUDE",fixed?text("%.5f",board_.longitude):"--");
        } else if(current_==Diagnostics && real) {
            // What is actually known, in the six lines the page holds. A scan that has not finished
            // a pass yet is still starting. SAVED/DROPPED is what was heard and kept against what
            // found no room; what the radio never handed over is not known and is not in it.
            scanFact("WIFI SCAN",board_.wifiPasses,board_.wifiFailed,board_.wifiAt,board_.wifiNone);
            scanFact("BLE SCAN",board_.blePasses,board_.bleFailed,board_.bleAt);
            fact("SAVED/DROPPED",text("%lu/%lu",static_cast<unsigned long>(board_.saved),static_cast<unsigned long>(board_.dropped)),board_.dropped?R::Warning:R::Success);
            fact("CARD",board_.card>0?"OK":board_.card==0?"NO CARD":"NOT USED YET",board_.card>0?R::Success:board_.card==0?R::Danger:R::Muted);
            if(board_.gps<0)fact("POSITION","GPS NOT HEARD",R::Muted);
            else if(board_.gps==0)fact("POSITION",text("NO FIX %u IN VIEW",board_.inView),R::Warning);
            else fact("POSITION",text("FIX %u SATS",board_.satellites),R::Success);
            // The last line is whichever matters most: an account that did not add up, the source
            // that has dropped most, or else the battery (its percentage is in the header).
            if(board_.unbalanced)fact("ACCOUNT",text("%lu PASSES OFF",static_cast<unsigned long>(board_.unbalanced)),R::Danger);
            else if(board_.dropped)fact("MOST DROPPED",board_.worstSource && board_.worstSource[0]?board_.worstSource:"-",R::Warning);
            else fact("BATTERY",board_.battery<0?"NO READING":board_.battery<=15?"LOW":"OK",board_.battery<0?R::Muted:board_.battery<=15?R::Danger:R::Success);
        } else if(current_==Diagnostics) {
            fact("CHECK","PASS",R::Success);fact("WIFI","OK",R::Success);fact("BLE","OK",R::Success);
            fact("CARD","OK",R::Success);fact("POSITION","NO FIX",R::Warning);fact("ERROR","CARD 09:12",R::Danger);
        } else {
            for(const auto& line:mock::logs) {
                auto& r=row(line.message,line.time);
                r.mark=line.level>=2?R::Danger:line.level==1?R::Warning:R::Success;
                r.valueRole=R::Muted;r.state=skateboard::Availability::Available;
            }
        }
    }
    bool on(skateboard::Action action) override {
        if(action==Primary && current_==Status && reported_ && board_.scanning && board_.acceptNodes){++acceptNodesRequests_;board_.acceptNodes=false;return false;}
        if(action>=TabBase && action<TabBase+3){
            if(action==TabBase+2 && reported_ && board_.scanning)current_=Gps;
            else current_=static_cast<Page>(action-TabBase+1);
        }
        return false;
    }
    bool ticked(uint32_t) override {return current_==Status || current_==Gps || current_==Diagnostics;}

private:
    // GPS keeps the four receiver readings together. Each coordinate has a full
    // row so a minus sign or third degree digit never shrinks just one value.
    struct GpsPage final : skateboard::Screen {
        explicit GpsPage(const StatusApp& page):page(page){}
        void paint(skateboard::Painter& p,skateboard::Size size,const skateboard::Theme& t) const override {
            const auto& cards=page.cardsModel();
            if(cards.count!=6)return;
            const auto chrome=skateboard::chrome(size);
            const int gap=chrome.gap;
            const skateboard::Rect body{chrome.body.x,chrome.body.y,chrome.body.w,size.height-chrome.body.y-gap};
            const bool wide=size.width>size.height;
            const int cols=wide?4:2,rows=wide?3:4;
            for(int i=0;i<4;++i) {
                const auto r=skateboard::cell(body,i,cols,rows,gap);
                p.panel(r,t);
                p.text({r.x+3,r.y+1,r.w-6,r.h/3},cards.cards[i].label,t.muted,t.textScale);
                p.text({r.x+3,r.y+r.h/3,r.w-6,r.h*2/3-1},cards.cards[i].value,t.bright,t.textScale+1);
            }
            for(int i=0;i<2;++i) {
                const auto r=skateboard::cell(body,rows-2+i,1,rows,gap);
                p.panel(r,t);
                const int labelW=std::max(r.w/3,9*6*t.textScale+gap);
                p.label({r.x+gap,r.y,labelW-gap,r.h},cards.cards[4+i].label,t.muted,skateboard::Align::Left,t.textScale);
                const skateboard::Rect number{r.x+labelW,r.y,r.w-labelW-gap,r.h};
                const int scale=skateboard::fitScale(number,"-180.00000",t.textScale+1);
                p.label(number,cards.cards[4+i].value,t.bright,skateboard::Align::Right,scale);
            }
        }
        skateboard::HitList hits(skateboard::Size) const override {return {};}
        const StatusApp& page;
    } gpsPage_{*this};
    const skateboard::Screen& custom() const override {return gpsPage_;}
    void scanFact(const char* label,uint32_t passes,bool failed,uint32_t at,bool none=false) {
        switch(scanState(passes,failed,at,nowMs_,none)) {
        case ScanState::None:     fact(label,"NO NODES",R::Muted);break;
        case ScanState::Starting: fact(label,"STARTING",R::Muted);break;
        case ScanState::Failed:   fact(label,"FAILED",R::Danger);break;
        case ScanState::Stalled:  fact(label,"STALLED",R::Warning);break;
        case ScanState::Healthy:  fact(label,passes==1?"1 PASS":text("%lu PASSES",static_cast<unsigned long>(passes)),R::Success);break;
        }
    }
    Page current_=Status;std::size_t nodes_=8;
    uint32_t acceptNodesRequests_=0;
    Board board_{};bool reported_=false;
    bool passed_=false;uint32_t passAtMs_=0,nowMs_=0;uint8_t wifiChannel_=0;
};
}
