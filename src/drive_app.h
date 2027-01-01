#pragma once

#include "drive_way.h"
#include "section_app.h"
#include "wifi_dwell.h"
#include "recon_app.h"

namespace lookout {

struct DriveReport {
    enum Stage : uint8_t {Ready, Unavailable, Starting, WaitFix, WaitDate, WaitCard, Collecting,
                          Writing, Recovering, Finishing, Saved, Partial, Empty};
    Stage stage=Unavailable;
    uint32_t elapsed=0, metres=0, wifiRows=0, bleRows=0, dropped=0, trackDropped=0;
    int csv=-1, track=-1;
    uint8_t bridge=0;
    uint8_t pace=255;              // SCAN PLAN in force (wifi_dwell.h), 255 if not known.
    bool paceAuto=false;           // It is DRIVING because the drive is moving, not because it is set (scan_pace_auto.h).
    bool fixed=false, dated=false, uploadable=false;
    int8_t card=-1;

    bool completed() const {return stage==Saved || stage==Partial || stage==Empty;}
    const char* label() const {
        switch(stage) {
        case Ready: return card==0?"NO CARD":"READY";
        case Unavailable: return "UNAVAILABLE";
        case Starting: return "STARTING";
        case WaitFix: return "WAIT GPS";
        case WaitDate: return "WAIT DATE";
        case WaitCard: return "WAIT CARD";
        case Collecting: return "COLLECTING";
        case Writing: return "RECORDING";
        case Recovering: return "RECOVERING";
        case Finishing: return card==0?"REINSERT CARD":"FINISHING";
        case Saved: return "SAVED";
        case Partial: return "SAVED WITH GAPS";
        case Empty: return "NO FILES SAVED";
        }
        return "";
    }
};

class DriveApp final : public SectionApp {
public:
    enum Page : uint8_t {Live=1, Saved, Stop, Upload};
    enum : skateboard::Action {OpenLowBand=510,OpenHighBand=511,OpenSavedFiles=512,PanTo=515,PanEnd=516};
    enum class Mark : uint8_t {None, Queued, Logged, Failed};

    DriveApp(skateboard::Input& input,skateboard::Size size) : SectionApp(input,size) {low_.fill(-1);high_.fill(-1);start();}
    void open() {current_=dashboardPage();sampled_=false;rebuild();}
    // Networks heard on a channel in the last thirty seconds, or -1 when there is no table yet.
    using Networks=int(*)(const void* context,uint8_t channel);
    void networkSource(Networks source,const void* context) {source_=source;context_=context;}
    bool refreshChannels(uint32_t now) {
        if(choice_ && over()){sampled_=false;return false;}       // Not on the glass: read when they are next opened, and nothing drawn again for them.
        if(!first() || (sampled_ && now-sampleAt_<1000))return false;
        sampled_=true;sampleAt_=now;
        bool changed=false;
        auto read=[&](const auto& channels,auto& samples) {
            for(size_t i=0;i<channels.size();++i) {
                const int value=source_?source_(context_,channels[i]):-1;
                if(value!=samples[i]){samples[i]=value;changed=true;}
            }
        };
        read(recon::lowChannels,low_);read(ReconApp::surveyHighChannels,high_);
        return changed;
    }
    void refreshHeader() {rebuild();}
    bool requested() const {return requested_;}
    bool automatic() const {return automatic_;}
    bool waitingForFinish() const {return stopping_;}
    uint32_t marks() const {return marks_;}
    int csv() const {return saved_.csv;}
    int track() const {return saved_.track;}
    skateboard::HitList hits(skateboard::Size size) const override {
        auto result=SectionApp::hits(size);
        if(current_==Saved && !over() && (csv()>=0 || track()>=0))               // With a way it is the word over the way's corner (Dashboard).
            result.add(frame().layout(size).status,OpenSavedFiles);
        return result;
    }
    // The way driven as the board draws it (drive_way.h), as the live page's body in place of the channels. None: as it was.
    void way(DriveWay* way) {way_=way;}
    // On a handheld the way is the page while the board says there is a map (`mapThere`), and the channels are while there
    // is none. With no map the page is as it is without a way.
    void choice(bool on) {if(on!=choice_){choice_=on;rebuild();}if(way_)way_->hands(on);}
    bool mapThere(bool there) {                                // True if the page that shows is another now.
        if(there==mapThere_)return false;
        mapThere_=there;sampled_=false;rebuild();
        return first() && way_ && choice_;                     // The map comes or goes.
    }
    // The card has a map and the board no memory for it now: said beside the page's own button, until there is.
    bool mapNoRoom(bool none) {                                // True if the page that shows is another now.
        const bool was=lacksRoom();
        mapNoRoom_=none;return first() && was!=lacksRoom();
    }
    // The map is what the page shows, or would if DRIVE were open: a board that has little to spare draws and reads for it only then.
    bool mapShown() const {return first() && over();}          // Not under a question.
    // The size of the page's text, which is chosen in SETTINGS: what is touched over the way is then where it is drawn.
    void overText(int scale) {overText_=scale;}
    // What can be touched over the way and what each does, as one number. While it stays the same a drawing of the
    // page moves nothing under a finger. Zero: not the handheld's map page.
    uint32_t touchable() const {
        if(!choice_ || !over() || !first())return 0;
        const auto hand=way_->hand();
        return 1u|current_<<1|(wayPrimary_?16u:0)|(secondary_?32u:0)|(requested_?64u:0)|(opensFiles()?128u:0)|(hand.in?256u:0)|(hand.out?512u:0)|(hand.back?1024u:0)|static_cast<uint32_t>(overText_)<<16;
    }
    skateboard::Rect wayRoom() const {return !way_?skateboard::Rect{}:choice_?overSmall(Dashboard::wayRoom(size()),overText_).map:Dashboard::wayRoom(contentSize());}   // The channels page has a foot, and the map's room does not wait for it to go.
    // The parts of that room nothing lies over, on a handheld.
    OverClear wayClear() const {
        if(!way_ || !choice_)return {};
        return overClear(Dashboard::wayRoom(size()),overText_);
    }
    // A finger on the handheld's map drags it: one put down on the map itself, and not on what lies over it. Until it has
    // gone `slop` pixels it is no drag, and from then on it can be no tap.
    skateboard::Action dispatch(skateboard::PointerEvent event,bool ready) override {
        using Phase=skateboard::PointerPhase;
        const skateboard::Point at{event.point.x-origin().x,event.point.y-origin().y};
        const bool mine=choice_ && over() && first() && event.generation==generation();
        if(event.phase==Phase::Down) {
            const auto room=wayRoom();
            touching_=mine && ready && skateboard::contains(room,at.x,at.y) && !hits(size()).find(event.point);
            dragging_=false;touchedAt_=at;
        } else if(touching_ && !mine)touching_=dragging_=false;
        else if(touching_) {
            const int dx=at.x-touchedAt_.x,dy=at.y-touchedAt_.y;
            if(!dragging_ && event.phase==Phase::Move && std::max(std::abs(dx),std::abs(dy))>=slop){
                dragging_=true;
                if(moved_){baseX_=panX_;baseY_=panY_;}     // The last drag's end waits for a frame yet: this one goes on from there.
                else {baseX_=baseY_=0;way_->grab();}
            }
            const bool ends=event.phase!=Phase::Move,was=dragging_;
            if(was && event.phase!=Phase::Cancel){const int x=baseX_+dx,y=baseY_+dy;moved_=moved_ || x!=panX_ || y!=panY_ || way_->more();panX_=x;panY_=y;}
            if(ends)touching_=dragging_=false;
            if(was)return ends?PanEnd:moved_?PanTo:0;
        }
        return SectionApp::dispatch(event,ready);
    }
    bool liveScroll(skateboard::Action action) const override {return action==PanTo || action==PanEnd || SectionApp::liveScroll(action);}
    skateboard::Repaint perform(skateboard::Action action) override {
        if(action!=PanTo && action!=PanEnd)return SectionApp::perform(action);
        if(!choice_ || !over() || !first())return {{},true,false};
        if(moved_){way_->pan(panX_,panY_);++pans_;}
        moved_=false;
        auto room=wayRoom();room.x+=origin().x;room.y+=origin().y;
        return {room,true,false};                 // The map alone, and all that lies over it: the rest is as it was.
    }
    uint32_t pans() const {return pans_;}                       // Drawings a drag has asked for, since the start.
    bool canUpload() const {return sends_ && hasSaved_ && csv()>=0 && live_.uploadable && !requested_ && !stopping_ && !disabled_;}
    // A board with nothing to send a drive over offers no SEND; its finished drive's page is otherwise the same.
    void sends(bool on) {sends_=on;rebuild();}
    void sendStays(bool on) {if(on!=sendStays_){sendStays_=on;rebuild();}}   // A board that stays up while it sends: the question says what that costs instead.
    Page page() const {return current_;}
    const DriveReport& live() const {return live_;}

    // No drive is offered. `sending`: the board was started only to send recordings, and says so. Otherwise
    // nothing would carry a recording to the card, and the page says that: it is not sending anything.
    void disable(bool sending) {disabled_=true;sending_=sending;rebuild();}
    // The drive ends as STOP on its page ends it: the files are closed by the firmware.
    void stop() {
        if(!requested_)return;
        requested_=false;stopping_=true;automatic_=false;
        live_.stage=DriveReport::Finishing;
        if(mark_!=Mark::Queued)mark_=Mark::None;
        current_=Live;rebuild();
    }
    bool startDrive(bool automatic) {
        if(disabled_ || requested_ || stopping_ || live_.stage!=DriveReport::Ready)return false;
        requested_=true;automatic_=automatic;current_=Live;
        live_.stage=DriveReport::Starting;
        rebuild();
        return true;
    }
    // What the landing page's buttons do: the same as the ones here.
    bool canPoi() const {return !disabled_ && !stopping_ && mark_!=Mark::Queued && (requested_ || live_.stage==DriveReport::Ready);}
    void poi() {
        if(disabled_ || stopping_ || mark_==Mark::Queued)return;
        if(live_.card==0){mark_=Mark::Failed;markAt_=beat();}
        else {++marks_;mark_=Mark::Queued;}
        rebuild();
    }
    bool canStart() const {return !disabled_ && !requested_ && !stopping_ && live_.stage==DriveReport::Ready;}
    // A recording another board makes, which this page only asks for and shows (a manager's, of a handheld's):
    // the page is set to what that board says it is doing, with no summary of a drive that is not its own.
    bool followed(bool recording) {
        if(disabled_ || (requested_==recording && !stopping_))return false;
        requested_=recording;stopping_=false;automatic_=false;current_=Live;
        rebuild();
        return true;
    }
    // A recording this page followed has ended, and the board has files of its own to close and to tell of:
    // the page waits for the report of them, as it does after STOP on a board that records itself.
    bool finishing() {
        if(disabled_ || (!requested_ && stopping_))return false;
        requested_=false;stopping_=true;automatic_=false;current_=Live;
        live_.stage=DriveReport::Finishing;
        rebuild();
        return true;
    }
    void askStop() {if(requested_){current_=Stop;rebuild();}}
    bool report(const DriveReport& next,bool visible) {
        if(disabled_)return false;
        const bool done=next.completed();
        if(done && !stopping_)return false;
        if(next.stage==DriveReport::Ready && requested_)return false;
        const auto& old=live_;
        if(!done && old.stage==next.stage && old.elapsed==next.elapsed && old.metres==next.metres &&
           old.wifiRows==next.wifiRows && old.bleRows==next.bleRows && old.dropped==next.dropped &&
           old.trackDropped==next.trackDropped && old.uploadable==next.uploadable && old.bridge==next.bridge &&
           old.fixed==next.fixed && old.dated==next.dated && old.card==next.card && old.pace==next.pace && old.paceAuto==next.paceAuto)return false;
        live_=next;
        if(done) {
            saved_=next;hasSaved_=true;stopping_=false;automatic_=false;
            live_.stage=DriveReport::Ready;
            live_.elapsed=live_.metres=live_.wifiRows=live_.bleRows=live_.dropped=live_.trackDropped=0;
            current_=Saved;inputChanged_=visible;
        }
        rebuild();
        return true;
    }
    bool inputChanged() {bool value=inputChanged_;inputChanged_=false;return value;}
    bool markResult(Mark result) {
        if(mark_==result)return false;
        markAt_=beat();
        mark_=result;rebuild();return true;
    }

protected:
    uint32_t pageId() const override {return current_;}
    bool first() const override {return current_==Live || current_==Saved;}
    Kind kind() const override {return first()?Kind::Custom:Kind::Dialog;}
    const skateboard::Screen& custom() const override {return dashboard_;}
    bool ticked(uint32_t now) override {
        if((mark_!=Mark::Logged && mark_!=Mark::Failed) || now-markAt_<2)return false;
        mark_=Mark::None;
        return current_==Live;
    }

    Page dashboardPage() const {return hasSaved_ && !requested_ && !stopping_?Saved:Live;}
    void counters(const DriveReport& report) {
        const unsigned long seconds=report.elapsed;
        card("WI-FI",text("%lu",static_cast<unsigned long>(report.wifiRows)));
        card("BLE",text("%lu",static_cast<unsigned long>(report.bleRows)));
        card("TIME",seconds>=3600?text("%luH %02luM",seconds/3600,seconds/60%60):text("%02lu:%02lu",seconds/60,seconds%60));
        // Shown in feet and miles; the card's files stay in metres, as their formats ask.
        const unsigned long long metres=report.metres;
        const unsigned long feet=static_cast<unsigned long>((metres*3281+500)/1000);
        const unsigned long hundredths=static_cast<unsigned long>((metres*10000+80467)/160934);   // Of a mile: 1,609.34 m.
        if(feet<1000)card("DISTANCE",text("%lu ft",feet));
        else if(!choice_ || !over() || hundredths<1000)card("DISTANCE",text("%lu.%02lu mi",hundredths/100,hundredths%100));
        else {                                                 // Over a handheld's map a figure has room for seven: tenths from ten miles, whole miles from a hundred.
            const unsigned long tenths=static_cast<unsigned long>((metres*1000+80467)/160934);
            card("DISTANCE",tenths<1000?text("%lu.%lu mi",tenths/10,tenths%10):text("%lu mi",static_cast<unsigned long>((metres*100+80467)/160934)));
        }
    }
    void build() override {
        using Stage=DriveReport;
        title("DRIVE");
        secondary_=nullptr;
        switch(current_) {
        case Live: {
            counters(live_);
            wayPrimary_=nullptr;
            if(!disabled_ && !stopping_ && (requested_ || live_.stage==Stage::Ready)) {
                wayPrimary_=requested_?"STOP DRIVE":"START DRIVE";
                if(!over())primary(wayPrimary_,R::Bright,skateboard::Glyph::None);     // With a way the button is over the way, and the page has no foot.
                if(mark_!=Mark::Queued)secondary_="POI";
            }
            const char* label=disabled_?(sending_?"SENDING":"UNAVAILABLE"):live_.label();
            const bool warning=live_.card==0 || live_.stage==Stage::WaitFix || live_.stage==Stage::WaitDate || live_.stage==Stage::WaitCard ||
                               live_.stage==Stage::Recovering || live_.stage==Stage::Unavailable || stopping_ || (disabled_ && !sending_);
            if(mark_==Mark::Queued)said("POI QUEUED",R::Warning);
            else if(mark_==Mark::Logged)said("POI SAVED",R::Success);
            else if(mark_==Mark::Failed)said("POI FAILED",R::Danger);
            else said(automatic_?text("AUTO %s",label):label,warning?R::Warning:requested_?R::Danger:R::Muted);
            break;
        }
        case Saved:
            counters(saved_);
            wayPrimary_=nullptr;
            if(canUpload())secondary_="SEND";
            if(!disabled_ && live_.stage==Stage::Ready) {
                wayPrimary_="START DRIVE";
                if(!over())primary(wayPrimary_,R::Bright,skateboard::Glyph::None);     // As on the live page: with a way the button is over the way.
            }
            if(saved_.csv>=0 && !live_.uploadable)said("CHECK CARD",R::Warning);
            else said(csv()>=0 || track()>=0?text("%s >",saved_.label()):saved_.label(),saved_.stage==Stage::Saved?R::Success:R::Warning);
            break;
        case Stop: ask("STOP THIS DRIVE?","CLOSE CSV AND GPX","STOP","KEEP ON");break;
        case Upload: ask("SEND THIS DRIVE?",sendStays_?"NODE LINK PAUSES.":"RESTARTS. SCANS PAUSE.","SEND","BACK");break;
        }
    }
    bool on(skateboard::Action action) override {
        switch(current_) {
        case Live:
            if(wayActs(action))break;
            if(action==ButtonA)poi();
            else if(action==Primary) {
                if(requested_)current_=Stop;
                else if(startDrive(false) && mark_!=Mark::Queued)mark_=Mark::None;
            }
            break;
        case Saved:
            if(wayActs(action))break;
            if(action==ButtonA && canUpload())current_=Upload;
            else if(action==Primary)startDrive(false);
            break;
        case Stop:
            if(action==Yes)stop();
            else if(action==No || action==Navigate)current_=Live;
            break;
        case Upload:
            if(action==No || action==Navigate)current_=Saved;
            break;
        }
        return false;
    }

private:
    // The shared frame owns the header and recording controls. Only the body is
    // specific to Drive. Channel samples are copied before painting a strip.
    class Dashboard final : public skateboard::Screen {
    public:
        explicit Dashboard(const DriveApp& app):app_(app) {}
        skateboard::HitList hits(skateboard::Size size) const override {
            skateboard::HitList hits;
            if(app_.secondary_ && !(app_.choice_ && app_.over() && !small(size,1).wide))secondary(size).addHit(hits);
            if(app_.choice_ && app_.over() && !small(size,1).wide) {
                const auto o=small(size,app_.overText_);
                const auto hand=app_.over()->hand();
                if(app_.opensFiles())hits.add(o.files,OpenSavedFiles);
                hits.add(overTouch(o,o.in),OverIn,hand.in);hits.add(overTouch(o,o.out),OverOut,hand.out);
                if(hand.back)hits.add(overTouch(o,o.back),OverBack);
                if(app_.secondary_)hits.add(overTouch(o,o.second),ButtonA);
                if(app_.wayPrimary_)hits.add(overTouch(o,o.button),Primary);
                return hits;
            }
            if(app_.over()) {
                const int scale=app_.choice_?app_.overText_:app_.theme().textScale;      // As it is drawn: the size chosen in SETTINGS.
                app_.way_->addHits(hits);
                if(app_.choice_) {
                    const auto o=small(size,scale);const auto hand=app_.over()->hand();
                    hits.add(overTouch(o,o.in),OverIn,hand.in);hits.add(overTouch(o,o.out),OverOut,hand.out);
                    if(hand.back)hits.add(overTouch(o,o.back),OverBack);
                }
                if(app_.wayPrimary_)hits.add(wayButton(size,app_.wayPrimary_,scale),Primary);
                // The finished drive's word opens its files, as the same word on the frame does without a way.
                if(app_.current_==Saved && (app_.csv()>=0 || app_.track()>=0) && app_.wayStatus_[0])hits.add(wayChip(size,scale),OpenSavedFiles);
                return hits;
            }
            for(int band=0;band<2;++band) {
                auto target=bandPlot(size,band);
                if(target.h<=0)continue;
                target.h+=tickHeight+labelHeight;
                hits.add(target,band?OpenHighBand:OpenLowBand);
            }
            return hits;
        }
        void paint(skateboard::Painter& p,skateboard::Size size,const skateboard::Theme& t) const override {
            using namespace skateboard;
            const auto c=chrome(size);
            const Rect body{c.body.x,c.body.y,c.body.w,size.height-c.body.y-c.gap};
            p.fill({0,0,size.width,size.height},t.background);
            if(app_.choice_ && app_.over() && !small(size,1).wide){paintSmall(p,size,t);return;}
            if(app_.over()) {                                  // The way has the whole page; everything else is laid over it.
                app_.way_->paint(p,t);
                const int scale=t.textScale,small=scale>=3?2:1;
                // Down the left side under the way's own button, clear of a notice across the page's head: the four counts.
                const Rect counts=app_.choice_?this->small(size,scale).counts:wayCounts(size,scale);
                const skateboard::Theme over=overTheme(t);const int figure=overFigure(scale);
                if(app_.choice_) {                             // Under the counts, and drawn as the page's other buttons.
                    const auto o=this->small(size,scale);const auto hand=app_.over()->hand();skateboard::Theme none=over;none.bright=none.text=t.disabled;
                    p.button(o.out,"-",hand.out?over:none,false);p.button(o.in,"+",hand.in?over:none,false);
                    if(hand.back)p.button(o.back,hand.back,over,hand.away);
                }
                for(int i=0;i<4;++i) {
                    const Rect tile=cell(counts,i,1,4,wayEdge-2);
                    const auto& metric=app_.cardsModel().cards[i];
                    p.fill(tile,t.background);p.outline(tile,t.border);
                    p.label({tile.x+6,tile.y+4,tile.w-8,7*small},metric.label,t.muted,Align::Left,small);
                    p.label({tile.x+6,tile.y+7*small+7,tile.w-8,7*figure},metric.value,over.bright,Align::Left,figure);
                }
                if(app_.secondary_)secondary(size).paint(p,over);
                // At the foot's right: the button that starts or stops the recording, and over it what the recording is doing.
                const Rect button=wayButton(size,app_.wayPrimary_?app_.wayPrimary_:"",scale);
                if(app_.wayPrimary_)p.button(button,app_.wayPrimary_,over,false);
                if(app_.wayStatus_[0]) {
                    const Rect chip=wayChip(size,scale);
                    p.fill(chip,t.background);p.outline(chip,t.border);
                    p.fill({chip.x+3*t.textScale,chip.y+chip.h/2-2*t.textScale,4*t.textScale,4*t.textScale},skateboard::color(t,app_.wayStatusRole_));
                    p.label({chip.x+9*t.textScale,chip.y,chip.w-10*t.textScale,chip.h},app_.wayStatus_,skateboard::color(t,app_.wayStatusRole_),Align::Left,t.textScale);
                }
                // The scan's plan, when it is known, over what the recording is doing: the line the page without
                // a way has under its figures. Lit when the drive itself has made it BALANCE (scan_pace_auto.h).
                if(const auto& live=app_.live();live.pace<wifidwell::Count) {
                    const Rect chip=wayPlan(size,scale);const int word=5*6*small;
                    p.fill(chip,t.background);p.outline(chip,t.border);
                    p.label({chip.x+4*small,chip.y,word,chip.h},"PLAN",t.muted,Align::Left,small);
                    p.label({chip.x+4*small+word,chip.y,chip.w-4*small-word,chip.h},wifidwell::label(live.pace),live.paceAuto?t.success:t.text,Align::Left,small);
                }
                return;
            }
            const Rect action=secondary(size).rect;
            const int y=action.y-1;
            const int distanceH=size.height>size.width?26:18;
            const int metricsH=y-body.y-distanceH;
            for(int i=0;i<3;++i) {
                const Rect col=cell({body.x,body.y,body.w,metricsH},i,3,1,0);
                const auto& metric=app_.cardsModel().cards[i];
                p.text({col.x,col.y,col.w,metricsH/3},metric.label,t.muted,2);
                p.text({col.x,col.y+metricsH/3,col.w,metricsH-metricsH/3},metric.value,t.bright,4);
                if(i)p.fill({col.x,col.y+3,1,metricsH-6},t.border);
            }
            const auto& distance=app_.cardsModel().cards[3];
            // The scan's plan at the left of the line and the distance at the right. With a plan to show, the word
            // DISTANCE goes: a plan's name and DISTANCE read as one thing. The plan is lit when the drive itself has
            // made it BALANCE (scan_pace_auto.h).
            const auto& live=app_.live();const bool paced=live.pace<wifidwell::Count;
            char distanceText[40];
            if(paced)std::snprintf(distanceText,sizeof distanceText,"%s",distance.value);
            else std::snprintf(distanceText,sizeof distanceText,"%s  %s",distance.label,distance.value);
            p.label({body.x,y-distanceH,body.w-2,distanceH},distanceText,t.text,Align::Right,t.textScale);
            if(paced) {
                const int word=5*6*t.textScale;
                p.label({body.x+2,y-distanceH,word,distanceH},"PLAN",t.muted,Align::Left,t.textScale);
                p.label({body.x+2+word,y-distanceH,7*6*t.textScale,distanceH},wifidwell::label(live.pace),live.paceAuto?t.success:t.text,Align::Left,t.textScale);
            }
            p.fill({body.x,y,body.w,1},t.border);
            const int beside=app_.lacksRoom()?action.x-noRoomAt(size).x:0;
            p.label({body.x+2,y+1,body.w-action.w-beside-5,action.h},"NETWORKS BY CH",t.text,Align::Left,t.textScale);
            if(app_.lacksRoom()) {                             // Two small lines beside the button's place, of nine letters each.
                static constexpr const char* words="NO MEMORY FOR A MAP";
                const Rect at=noRoomAt(size);
                char first[10];std::snprintf(first,sizeof first,"%.9s",words);
                p.label({at.x,at.y+at.h/2-9,at.w,7},first,t.warning,Align::Center,1);
                p.label({at.x,at.y+at.h/2+2,at.w,7},words+10,t.warning,Align::Center,1);
            }
            if(app_.secondary_)secondary(size).paint(p,t);
            // Each band on its own scale, so a quiet 5 GHz still shows; four networks at least,
            // so one network on one channel is not a full bar.
            for(int band=0;band<2;++band) {
                const Rect area=bandPlot(size,band);
                if(area.h<=0)continue;
                const int* rates=band?app_.high_.data():app_.low_.data();
                const int n=band?int(app_.high_.size()):int(app_.low_.size());
                const int peak=std::max(4,*std::max_element(rates,rates+n));
                bool known=false;
                for(int i=0;i<n;++i) {
                    if(rates[i]<0)continue;
                    known=true;
                    paintChannelBar(p,cell(area,i,n,1,1),rates[i],peak,band!=0,t);
                }
                if(!known)p.text(area,"NO SAMPLES",t.muted,1);
                p.fill({area.x,area.y+area.h-1,area.w,1},t.border);
                // Which bar is which channel: the three that do not overlap at 2.4 GHz, and the first
                // of each run at 5 GHz, each under its own bar.
                for(int i=0;i<n;++i) {
                    const int channel=band?int(ReconApp::surveyHighChannels[i]):int(recon::lowChannels[i]);
                    if(band?(channel!=36 && channel!=100 && channel!=149):(channel!=1 && channel!=6 && channel!=11))continue;
                    char tick[4];const int width=std::snprintf(tick,sizeof tick,"%d",channel)*6;
                    const Rect bar=cell(area,i,n,1,1);
                    const int x=std::clamp(bar.x+bar.w/2-width/2,area.x,area.x+area.w-width);
                    p.label({x,area.y+area.h+1,width,7},tick,t.muted,Align::Left,1);
                }
                // Under them the band, and what a full bar is: the most networks on one of its channels.
                const Rect foot{area.x,area.y+area.h+tickHeight,area.w,labelHeight};
                p.label(foot,band?"5 GHz":"2.4 GHz",t.muted,Align::Left,t.textScale);
                if(known) {
                    char most[16];std::snprintf(most,sizeof most,"PEAK %d",peak);
                    p.label({foot.x,foot.y+foot.h-11,foot.w,7},most,t.muted,Align::Right,1);
                }
            }
        }
    private:
        static constexpr int labelHeight=18,tickHeight=9,wayEdge=6;
    public:
        static skateboard::Rect wayRoom(skateboard::Size size) {          // From the header to the page's end.
            const int top=skateboard::chrome(size).header.h;
            return {0,top,size.width,size.height-top};
        }
    private:
        // Over the way: the counts between its two corner buttons, and the recording's button at its lower right.
        static skateboard::Rect wayCounts(skateboard::Size size,int scale) {
            const auto room=wayRoom(size);
            const int gap=wayEdge-2;
            return {room.x+wayEdge,room.y+overDrop(room)+wayEdge+overHigh(scale)+gap,overColumn(scale),4*overTile(scale)+3*gap};
        }
        static skateboard::Rect wayButton(skateboard::Size size,const char* label,int scale) {
            const auto room=wayRoom(size);
            const int wide=std::max(skateboard::buttonWidths[1],overWide(label,scale)),high=overHigh(scale);
            return {room.x+room.w-wayEdge-wide,room.y+room.h-wayEdge-high,wide,high};
        }
        // What the recording is doing, over the button, or in its place when there is none.
        skateboard::Rect wayChip(skateboard::Size size,int scale) const {
            const auto button=wayButton(size,app_.wayPrimary_?app_.wayPrimary_:"",scale);
            const int wide=std::min(size.width/2,(static_cast<int>(std::strlen(app_.wayStatus_))*6+10)*scale),high=7*scale+10;
            return {size.width-wayEdge-wide,(app_.wayPrimary_?button.y-wayEdge:button.y+button.h)-high,wide,high};
        }
        // The scan's plan: a small line's worth over that, as wide as the longest plan's name.
        skateboard::Rect wayPlan(skateboard::Size size,int scale) const {
            const int small=scale>=3?2:1,wide=(5+7)*6*small+8*small,high=7*small+8;
            const auto button=wayButton(size,app_.wayPrimary_?app_.wayPrimary_:"",scale);
            const int under=app_.wayStatus_[0]?wayChip(size,scale).y:app_.wayPrimary_?button.y:button.y+button.h;
            return {size.width-wayEdge-wide,under-(wayEdge-2)-high,wide,high};
        }
        // The handheld's map page: where everything is over the way (overSmall), and drawing it.
        OverSmall small(skateboard::Size size,int scale) const {
            return overSmall(wayRoom(size),scale);
        }
        void paintSmall(skateboard::Painter& p,skateboard::Size size,const skateboard::Theme& t) const {
            using namespace skateboard;
            app_.over()->paint(p,t);
            const int scale=t.textScale,caption=captionScale(scale),figure=overFigure(scale),line=7*caption;
            const auto o=small(size,scale);
            p.fill(o.panel,t.panel);
            p.fill(o.panel.y>o.map.y?Rect{o.panel.x,o.panel.y,o.panel.w,1}:Rect{o.panel.x,o.panel.y,1,o.panel.h},t.border);
            for(int i=0;i<4;++i) {
                const Rect tile=cell(o.counts,i,1,4,4);
                const auto& metric=app_.cardsModel().cards[i];
                p.fill(tile,t.background);p.outline(tile,t.border);
                p.label({tile.x+6,tile.y+4,tile.w-8,line},metric.label,t.muted,Align::Left,caption);
                p.label({tile.x+6,tile.y+line+7,tile.w-8,7*figure},metric.value,t.accentHigh,Align::Left,figure);
            }
            const auto hand=app_.over()->hand();
            overSign(p,o.in,true,hand.in,t,scale);overSign(p,o.out,false,hand.out,t,scale);
            if(hand.back)overPress(p,o.back,hand.back,t,scale,hand.away?Press::Lit:Press::Plain);
            if(app_.secondary_)overPress(p,o.second,app_.secondary_,t,o.pressScale);
            if(app_.wayPrimary_)overPress(p,o.button,app_.requested_?"STOP":"START",t,o.pressScale,app_.requested_?Press::Stop:Press::Start);
            if(const char* word=app_.wayStatus_;word[0]) {
                // Two lines on its side for a word too long for one, parted at a space; the mark is beside the first.
                const uint16_t ink=skateboard::color(t,app_.wayStatusRole_);
                const int mark=line+4,letters=static_cast<int>(std::strlen(word)),fits=(o.status.w-mark)/(6*caption);
                int cut=letters;
                if(letters>fits && o.statusLines>1){for(cut=fits;cut>0 && (word[cut]!=' ' || letters-cut<=2);)--cut;if(cut<=0)cut=letters;}   // Never the arrow alone.
                char head[28];std::snprintf(head,sizeof head,"%.*s",cut,word);
                const int y=cut<letters || o.statusLines<2?o.status.y:o.status.y+o.status.h-line;     // One line alone stands next to the button.
                p.fill({o.status.x,y,line,line},ink);
                p.label({o.status.x+mark,y,o.status.w-mark,line},head,ink,Align::Left,caption);
                if(cut<letters)p.label({o.status.x+mark,y+line+2,o.status.w-mark,line},word+cut+1,ink,Align::Left,caption);
            }
            if(const auto& live=app_.live();live.pace<wifidwell::Count) {
                p.label({o.plan.x,o.plan.y,5*6*caption,line},"PLAN",t.muted,Align::Left,caption);
                p.label({o.plan.x+5*6*caption,o.plan.y,o.plan.w-5*6*caption,line},wifidwell::label(live.pace),live.paceAuto?t.success:t.text,Align::Right,caption);
            }
        }
        skateboard::Rect noRoomAt(skateboard::Size size) const {
            const auto other=secondary(size).rect;
            return {other.x-(wayEdge-2)-skateboard::buttonWidths[0],other.y,skateboard::buttonWidths[0],skateboard::buttonHeight};
        }
        skateboard::Rect bandPlot(skateboard::Size size,int band) const {
            const auto c=skateboard::chrome(size);
            const auto control=secondary(size).rect;
            const int top=control.y+control.h+2;
            return skateboard::cell({c.body.x,top,c.body.w,size.height-c.gap-top-labelHeight-tickHeight},band,2,1,12);
        }
        skateboard::Control secondary(skateboard::Size size) const {
            const auto c=skateboard::chrome(size);
            if(app_.over()) {                                  // Over the way's corner.
                const auto room=wayRoom(size);
                const int scale=app_.theme().textScale,wide=overWide(app_.secondary_?app_.secondary_:"POI",scale);
                return {{room.x+room.w-wayEdge-wide,room.y+overDrop(room)+wayEdge,wide,overHigh(scale)},app_.secondary_,ButtonA};
            }
            const int bodyHeight=size.height-c.body.y-c.gap;
            // On the portrait handheld, the lower 70% of the body is about half the display.
            const int summaryHeight=size.height>size.width?bodyHeight*3/10:bodyHeight/3+12;
            return {{size.width-c.gap-skateboard::buttonWidths[0],c.body.y+summaryHeight+(size.height>size.width?-7:1),skateboard::buttonWidths[0],skateboard::buttonHeight},app_.secondary_,ButtonA};
        }
        const DriveApp& app_;
    };
    Dashboard dashboard_{*this};
    // What the page's foot says: on the frame, or with a way over the way's corner.
    void said(const char* label,R role) {
        if(!over()){status(label,role);return;}
        std::snprintf(wayStatus_,sizeof wayStatus_,"%s",label);wayStatusRole_=role;
    }
    // The way, when it is what the page shows.
    DriveWay* over() const {return way_ && (!choice_ || mapThere_)?way_:nullptr;}
    bool lacksRoom() const {return way_ && choice_ && !mapThere_ && mapNoRoom_;}
    bool opensFiles() const {return current_==Saved && (csv()>=0 || track()>=0) && wayStatus_[0];}
    // The way's own button. Any tap here starts the input afresh; where the way is the only page it is done again with the next report.
    bool wayActs(skateboard::Action action) {
        if(!over() || !way_->act(action))return false;
        inputChanged_=inputChanged_ || !choice_;
        return true;
    }
    static constexpr int slop=8;
    bool touching_=false,dragging_=false,moved_=false;skateboard::Point touchedAt_{};int panX_=0,panY_=0,baseX_=0,baseY_=0;uint32_t pans_=0;
    DriveWay* way_=nullptr;bool choice_=false,mapThere_=false,mapNoRoom_=false;int overText_=1;const char* wayPrimary_=nullptr;char wayStatus_[28]{};R wayStatusRole_=R::Muted;
    Networks source_=nullptr;const void* context_=nullptr;
    std::array<int,recon::lowChannels.size()> low_{};
    std::array<int,ReconApp::surveyHighChannels.size()> high_{};
    const char* secondary_=nullptr;
    bool sampled_=false;
    uint32_t sampleAt_=0;
    Page current_=Live;
    DriveReport live_{},saved_{};
    uint32_t marks_=0,markAt_=0;
    Mark mark_=Mark::None;
    bool requested_=false,stopping_=false,automatic_=false,hasSaved_=false,inputChanged_=false,disabled_=false,sending_=false,sends_=true,sendStays_=false;
};
}
