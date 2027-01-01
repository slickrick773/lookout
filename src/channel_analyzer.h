#pragma once
#include "channel_blocks.h"
#include "lookout_themes.h"
#include "skateboard/views.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace lookout {
// Drive's small bars: the band's colour, a baseline, and one pixel for a measured zero. Missing
// samples have no bar. The Channels page draws the same figures as blocks (channel_blocks.h).
inline void paintChannelBar(skateboard::Painter& p,skateboard::Rect bar,int value,int maximum,
                            bool highBand,const skateboard::Theme& theme) {
    if(bar.h<3 || bar.w<=0 || maximum<=0)return;
    const int height=std::max(1,int(int64_t(std::clamp(value,0,maximum))*(bar.h-2)/maximum));
    p.fill({bar.x,bar.y+bar.h-1-height,bar.w,height},highBand?theme.accentHigh:theme.accent);
}

// Both instruments use the same channel columns for drawing and touch.
class ChannelPage : public skateboard::Screen {
public:
    enum : skateboard::Action {LowBand=2,HighBand=3};
    static constexpr int visibleColumns=7,unitsPerChannel=256;
    void scrollPosition(int units){scrollUnits_=units;}
    int limit(skateboard::Rect plot) const {return std::max(0,int(count_)*plot.w/visibleColumns-plot.w);}
    int offset(skateboard::Rect plot) const {
        constexpr int divisor=visibleColumns*unitsPerChannel;
        return std::min(limit(plot),(scrollUnits_*plot.w+divisor/2)/divisor);
    }
    static int scrollUnits(int pixels,int width) {
        return (pixels*visibleColumns*unitsPerChannel+width/2)/std::max(1,width);
    }
    skateboard::Rect viewport(skateboard::Size size) const {
        auto r=plotBounds(size);r.h+=18;return r;
    }
    skateboard::HitList hits(skateboard::Size size) const override {
        skateboard::HitList hits;
        const auto plot=plotBounds(size);
        if(plot.h<3 || !axis_.labels)return hits;
        for(bool high:{false,true})bandControl(plot,high).addHit(hits);
        for(std::size_t i=0;i<count_;++i) {
            auto r=column(plot,i);r.h+=18;
            r=skateboard::intersect(r,viewport(size));
            if(r.w && r.h)hits.add(r,axis_.firstAction+static_cast<skateboard::Action>(i));
        }
        return hits;
    }
protected:
    skateboard::Rect plotBounds(skateboard::Size size) const {
        const auto c=skateboard::chrome(size);
        const int top=c.body.y+skateboard::buttonHeight+2;
        return {c.body.x+gutter_,top,c.body.w-gutter_,size.height-top-28-19};
    }
    skateboard::Rect column(skateboard::Rect plot,std::size_t i) const {
        if(scrollable()){
            const int left=int(i)*plot.w/visibleColumns,right=int(i+1)*plot.w/visibleColumns;
            return {plot.x+left-offset(plot),plot.y,right-left,plot.h};
        }
        return skateboard::cell(plot,int(i),int(count_),1,0);
    }
    bool scrollable() const {return count_>visibleColumns && axis_.labels && axis_.labels[0]>14;}
    void paintScrollPosition(skateboard::Painter& p,skateboard::Rect plot,const skateboard::Theme& t) const {
        if(!scrollable())return;
        const int width=int(count_)*plot.w/visibleColumns;
        const int y=plot.y+plot.h+18;
        p.fill({plot.x,y,plot.w,2},t.border);
        p.fill({plot.x+offset(plot)*plot.w/width,y,plot.w*plot.w/width,2},t.accentHigh);
    }
    ChannelPage(const skateboard::ChannelAxis& axis,const std::size_t& count,int gutter=0)
        :axis_(axis),count_(count),gutter_(gutter) {}
    void paintHeading(skateboard::Painter& p,skateboard::Rect plot,const char* scale,
                      const skateboard::Theme& theme) const {
        using namespace skateboard;
        const Rect heading{plot.x-gutter_,plot.y-26,plot.w+gutter_,24};
        const auto high=bandControl(plot,true);
        bandControl(plot,false).paint(p,theme);
        high.paint(p,theme);
        const int start=high.rect.x+high.rect.w+3;
        p.label({start,heading.y,heading.x+heading.w-start,heading.h},scale,theme.muted,Align::Right,1);
        p.fill({plot.x,heading.y+heading.h,plot.w,1},theme.border);
    }
    void paintLabel(skateboard::Painter& p,skateboard::Rect col,unsigned channel,
                    bool selected,const skateboard::Theme& theme) const {
        using namespace skateboard;
        char name[4];std::snprintf(name,sizeof name,"%u",channel);
        const Rect label{col.x,col.y+col.h,col.w,18};
        if(selected)p.fill(label,theme.panel);
        p.text(label,name,selected?theme.bright:theme.muted,theme.textScale);
        if(selected)p.fill({col.x+1,label.y+label.h-1,col.w-2,1},theme.accentHigh);
    }
private:
    skateboard::Control bandControl(skateboard::Rect plot,bool high) const {
        const int width=std::min(skateboard::buttonWidths[0],(plot.w+gutter_)/2-2);
        return {{plot.x-gutter_+(high?width+4:0),plot.y-skateboard::buttonHeight-2,width,skateboard::buttonHeight},high?"5 GHz":"2.4 GHz",
                high?HighBand:LowBand,skateboard::Availability::Available,(axis_.labels[0]>14)==high};
    }
    const skateboard::ChannelAxis& axis_;
    const std::size_t& count_;
    const int gutter_;
    int scrollUnits_=0;
};

class ChannelAnalyzer final : public ChannelPage {
public:
    explicit ChannelAnalyzer(const skateboard::ChartModel& model):ChannelPage(model.channels,model.count),model_(model) {}
    void showFrameRate(bool frames) {frames_=frames;}
    // The scans before this one, newest first as in the waterfall, to stand behind it; or none.
    void history(const skateboard::WaterfallModel* scans) {scans_=scans;}
    void paint(skateboard::Painter& p,skateboard::Size size,const skateboard::Theme& theme) const override {
        using namespace skateboard;
        const auto plot=plotBounds(size);
        p.fill({0,0,size.width,size.height},theme.background);
        if(plot.h<3 || !model_.count || !model_.channels.labels)return;
        char scale[28];
        // Seventeen letters fit beside the band switches upright: MAX and four figures of frames still do.
        std::snprintf(scale,sizeof scale,"MAX %ld %s",long(model_.maximum),frames_?"FRAMES/S":"NETWORKS");
        paintHeading(p,plot,scale,theme);
        const Ramp ramp=heatRamp(theme);
        const uint16_t haze=blend(theme.background,ramp[11],120);
        paintAir(p,plot,theme,haze);
        const bool figures=count_()>0 && column(plot,0).w>=26;
        constexpr int ranks=6;
        const int foot=plot.y+plot.h-1,tallest=std::max(8,plot.h-1-Blocks::deep*Blocks::up-(scans_?ranks*Blocks::up:0)-(figures?18:2));
        const Blocks blocks{ramp,haze,tallest};
        const auto high_=[&](int value){return std::max(1,int(int64_t(std::clamp<int>(value,0,model_.maximum))*tallest/model_.maximum));};
        for(int quarter=1;quarter<4;++quarter)for(int x=plot.x;x<plot.x+plot.w;x+=6)p.fill({x,foot-tallest*quarter/4,2,1},blend(theme.background,theme.border,120));
        bool any=false;
        const char* detail=model_.caption;
        char selection[40];
        ClippedPainter clipped(p,viewport(size));
        const auto shown=[&](const Rect& col){return col.x+col.w>plot.x && col.x<plot.x+plot.w;};
        const auto front=[](const Rect& col){return std::max(3,col.w*62/100);};
        // From the back to the front, and left to right, so that each hides what it stands before.
        if(scans_ && scans_->bins && scans_->columns==model_.count && !scans_->stale)
            for(int back=std::min<int>(ranks,static_cast<int>(scans_->rows)-1);back>0;--back)for(std::size_t i=0;i<model_.count;++i) {
                const auto col=column(plot,i);const uint8_t count=scans_->bins[static_cast<std::size_t>(back)*scans_->columns+i];
                if(count && count!=255 && shown(col))blocks.paint(clipped,col.x+2,foot,front(col),high_(count),back,ranks);
            }
        for(std::size_t i=0;i<model_.count;++i) {
            const auto col=column(plot,i);
            const auto sample=model_.samples[i];
            const unsigned channel=model_.channels.labels[i];
            const bool selected=channel==model_.channels.selected;
            if(sample.present) {
                any=true;
                const int tall=high_(sample.value);
                if(shown(col))blocks.paint(clipped,col.x+2,foot,front(col),tall);
                if(figures && shown(col)) {
                    char value[8];std::snprintf(value,sizeof value,"%ld",long(std::min<int32_t>(sample.value,999)));
                    const Rect at{col.x,foot-tall-Blocks::deep*Blocks::up-18,front(col)+8,16};
                    for(const Point off:{Point{-1,0},Point{1,0},Point{0,-1},Point{0,1},Point{2,2}})      // An edge, to stand clear of what is behind.
                        clipped.text({at.x+off.x,at.y+off.y,at.w,at.h},value,theme.background,theme.textScale);
                    clipped.text(at,value,selected?theme.bright:theme.text,theme.textScale);
                }
                if(selected && !frames_) {
                    std::snprintf(selection,sizeof selection,"CH %u / %ld %s",channel,long(sample.value),
                                  sample.value==1?"NETWORK":"NETWORKS");
                    detail=selection;
                }
            }
        }
        for(std::size_t i=0;i<model_.count;++i) {       // The channel numbers last, over everything.
            const auto col=column(plot,i);const unsigned channel=model_.channels.labels[i];
            if(shown(col))paintLabel(clipped,col,channel,channel==model_.channels.selected,theme);
        }
        if(!any)p.text(plot,"NO SAMPLES",theme.muted,theme.textScale);
        p.fill({plot.x,plot.y+plot.h-1,plot.w,1},theme.border);
        const int inset=plot.x;
        const Rect footer{inset,plot.y+plot.h+19,size.width-2*inset,size.height-(plot.y+plot.h+19)};
        const char* signal=frames_?std::strstr(detail,", STRONGEST "):nullptr;
        if(signal && fitScale(footer,detail,theme.textScale)<theme.textScale) {
            char rate[32];
            std::snprintf(rate,sizeof rate,"%.*s",int(signal-detail),detail);
            const int each=footer.h/2,scale=std::clamp((each-2)/7,1,std::max(1,int(theme.textScale)));      // As large as two lines stand clear of each other.
            p.text({footer.x,footer.y,footer.w,each},rate,theme.text,scale);
            p.text({footer.x,footer.y+each,footer.w,each},signal+2,theme.muted,scale);
        } else p.text(footer,detail,theme.text,theme.textScale);
        paintScrollPosition(p,plot,theme);
    }
private:
    std::size_t count_() const {return model_.count;}
    const skateboard::ChartModel& model_;const skateboard::WaterfallModel* scans_=nullptr;
    bool frames_=false;
};
}
