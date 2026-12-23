#pragma once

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
    enum : skateboard::Action {OpenLowBand=510,OpenHighBand=511,OpenSavedFiles=512};
    enum class Mark : uint8_t {None, Queued, Logged, Failed};

    DriveApp(skateboard::Input& input,skateboard::Size size) : SectionApp(input,size) {low_.fill(-1);high_.fill(-1);start();}
    void open() {current_=dashboardPage();sampled_=false;rebuild();}
    // Networks heard on a channel in the last thirty seconds, or -1 when there is no table yet.
    using Networks=int(*)(const void* context,uint8_t channel);
    void networkSource(Networks source,const void* context) {source_=source;context_=context;}
    bool refreshChannels(uint32_t now) {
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
        if(current_==Saved && (csv()>=0 || track()>=0))
            result.add(frame().layout(size).status,OpenSavedFiles);
        return result;
    }
    bool canUpload() const {return hasSaved_ && csv()>=0 && live_.uploadable && !requested_ && !stopping_ && !disabled_;}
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
        card("DISTANCE",feet<1000?text("%lu ft",feet):text("%lu.%02lu mi",hundredths/100,hundredths%100));
    }
    void build() override {
        using Stage=DriveReport;
        title("DRIVE");
        secondary_=nullptr;
        switch(current_) {
        case Live: {
            counters(live_);
            if(!disabled_ && !stopping_ && (requested_ || live_.stage==Stage::Ready)) {
                primary(requested_?"STOP DRIVE":"START DRIVE",R::Bright,skateboard::Glyph::None);
                if(mark_!=Mark::Queued)secondary_="POI";
            }
            const char* label=disabled_?(sending_?"SENDING":"UNAVAILABLE"):live_.label();
            const bool warning=live_.card==0 || live_.stage==Stage::WaitFix || live_.stage==Stage::WaitDate || live_.stage==Stage::WaitCard ||
                               live_.stage==Stage::Recovering || live_.stage==Stage::Unavailable || stopping_ || (disabled_ && !sending_);
            if(mark_==Mark::Queued)status("POI QUEUED",R::Warning);
            else if(mark_==Mark::Logged)status("POI SAVED",R::Success);
            else if(mark_==Mark::Failed)status("POI FAILED",R::Danger);
            else status(automatic_?text("AUTO %s",label):label,warning?R::Warning:requested_?R::Danger:R::Muted);
            break;
        }
        case Saved:
            counters(saved_);
            if(canUpload())secondary_="SEND";
            if(!disabled_ && live_.stage==Stage::Ready)primary("START DRIVE",R::Bright,skateboard::Glyph::None);
            if(saved_.csv>=0 && !live_.uploadable)status("CHECK CARD",R::Warning);
            else status(csv()>=0 || track()>=0?text("%s >",saved_.label()):saved_.label(),saved_.stage==Stage::Saved?R::Success:R::Warning);
            break;
        case Stop: ask("STOP THIS DRIVE?","CLOSE CSV AND GPX","STOP","KEEP ON");break;
        case Upload: ask("SEND THIS DRIVE?","RESTARTS. SCANS PAUSE.","SEND","BACK");break;
        }
    }
    bool on(skateboard::Action action) override {
        switch(current_) {
        case Live:
            if(action==ButtonA)poi();
            else if(action==Primary) {
                if(requested_)current_=Stop;
                else if(startDrive(false) && mark_!=Mark::Queued)mark_=Mark::None;
            }
            break;
        case Saved:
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
            if(app_.secondary_)secondary(size).addHit(hits);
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
            p.label({body.x+2,y+1,body.w-action.w-5,action.h},"NETWORKS BY CH",t.text,Align::Left,t.textScale);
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
        static constexpr int labelHeight=18,tickHeight=9;
        skateboard::Rect bandPlot(skateboard::Size size,int band) const {
            const auto c=skateboard::chrome(size);
            const auto control=secondary(size).rect;
            const int top=control.y+control.h+2;
            return skateboard::cell({c.body.x,top,c.body.w,size.height-c.gap-top-labelHeight-tickHeight},band,2,1,12);
        }
        skateboard::Control secondary(skateboard::Size size) const {
            const auto c=skateboard::chrome(size);
            const int bodyHeight=size.height-c.body.y-c.gap;
            // On the portrait handheld, the lower 70% of the body is about half the display.
            const int summaryHeight=size.height>size.width?bodyHeight*3/10:bodyHeight/3+12;
            return {{size.width-c.gap-skateboard::buttonWidths[0],c.body.y+summaryHeight+(size.height>size.width?-7:1),skateboard::buttonWidths[0],skateboard::buttonHeight},app_.secondary_,ButtonA};
        }
        const DriveApp& app_;
    };
    Dashboard dashboard_{*this};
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
    bool requested_=false,stopping_=false,automatic_=false,hasSaved_=false,inputChanged_=false,disabled_=false,sending_=false;
};
}
