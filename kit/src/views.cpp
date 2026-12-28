#include "skateboard/views.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
namespace skateboard {
namespace {
Control footer(Size s,std::size_t slot,const std::array<ControlModel,2>& items) {
    if(slot>=2)return {{},nullptr,0,Availability::Hidden};
    const auto c=chrome(s);const auto& m=items[slot];
    return {buttonBounds(c.footer,items.data(),2,slot,c.gap),m.label,m.action,m.state};
}
void base(Painter& p,Size s,const Theme& t,const char* title) {
    p.fill({0,0,s.width,s.height},t.background);p.text(chrome(s).header,title,t.bright,t.textScale);
}
}
TableLayout tableLayout(Size s,std::size_t count,std::size_t first) {
    TableLayout l{};if(!supported(s))return l;l.frame=chrome(s);
    const auto b=l.frame.body;const int filterHeight=s.height>=240?36:20;
    l.filter={b.x,b.y,b.w,filterHeight};l.headings={b.x,b.y+filterHeight+l.frame.gap,b.w,16};
    const int top=l.headings.y+l.headings.h+l.frame.gap;
    const int rowHeight=s.width>=240 && s.height>=240?44:20;
    const auto capacity=static_cast<std::size_t>(std::max(0,(b.y+b.h-top+l.frame.gap)/(rowHeight+l.frame.gap)));
    l.visible=first<count?std::min({l.rows.size(),capacity,count-first}):0;
    for(std::size_t i=0;i<l.visible;++i)l.rows[i]={b.x,top+static_cast<int>(i)*(rowHeight+l.frame.gap),b.w,rowHeight};
    return l;
}
bool validateTable(const TableModel& m) {
    if(!m.title || (m.count && !m.rows) || !m.filter.label || !m.filter.action)return false;
    for(const auto* label:m.columns)if(!label)return false;
    for(std::size_t i=0;i<m.count;++i) {
        const auto& row=m.rows[i];if(!row.id || !row.action)return false;
        for(const auto* value:row.cells)if(!value)return false;
        for(std::size_t j=0;j<i;++j)if(m.rows[j].id==row.id)return false;
    }
    return true;
}
Control TableScreen::filterControl(Size s) const {const auto& m=model_.filter;return {tableLayout(s,model_.count,model_.first).filter,m.label,m.action,m.state};}
Control TableScreen::rowControl(Size s,std::size_t slot) const {
    const auto l=tableLayout(s,model_.rows?model_.count:0,model_.first);
    if(slot>=l.visible)return {{},nullptr,0,Availability::Hidden};
    const auto& row=model_.rows[model_.first+slot];
    return {l.rows[slot],row.cells[0],row.action,row.state,row.id==model_.selected,row.id};
}
Control TableScreen::footerControl(Size s,std::size_t slot) const {return footer(s,slot,model_.footer);}
void TableScreen::paint(Painter& p,Size s,const Theme& t) const {
    if(!supported(s))return;base(p,s,t,model_.title);const auto l=tableLayout(s,model_.rows?model_.count:0,model_.first);
    filterControl(s).paint(p,t);
    for(int col=0;col<3;++col){auto h=cell(l.headings,col,3,1,0);h.x+=6;h.w-=6;p.label(h,model_.columns[col],t.muted,Align::Left,t.textScale);}
    if(!l.visible)p.text({l.frame.body.x,l.headings.y+l.headings.h,l.frame.body.w,24},"NO ROWS",t.muted,t.textScale);
    for(std::size_t i=0;i<l.visible;++i) {
        const auto c=rowControl(s,i);if(c.state==Availability::Hidden)continue;
        const bool selected=c.selected && c.state==Availability::Available;
        p.fill(c.rect,selected?t.accent:t.panel);p.outline(c.rect,selected?t.accentHigh:t.border);
        const auto fg=c.state==Availability::Available?(selected?t.onAccent:t.text):c.state==Availability::Disabled?t.disabled:t.unavailable;
        for(int col=0;col<3;++col){auto r=cell(c.rect,col,3,1,0);r.x+=6;r.w-=6;p.label(r,model_.rows[model_.first+i].cells[col],fg,Align::Left,t.textScale);}
    }
    for(std::size_t i=0;i<2;++i)footerControl(s,i).paint(p,t);
}
HitList TableScreen::hits(Size s) const {
    HitList h;filterControl(s).addHit(h);const auto l=tableLayout(s,model_.rows?model_.count:0,model_.first);
    for(std::size_t i=0;i<l.visible;++i)rowControl(s,i).addHit(h);
    for(std::size_t i=0;i<2;++i)footerControl(s,i).addHit(h);return h;
}
FormFieldLayout formFieldLayout(Size s,std::size_t count,std::size_t slot) {
    FormFieldLayout l{};if(!supported(s) || !count || count>3 || slot>=count)return l;
    const auto c=chrome(s);l.bounds=cell(c.body,static_cast<int>(slot),1,static_cast<int>(count),c.gap);
    const auto r=l.bounds;const int label=std::max(7,r.h/5),error=std::max(7,r.h/4);
    const int top=r.y+label,height=std::max(0,r.h-label-error),button=std::min(height,r.w/4);
    l.label={r.x,r.y,r.w,label};l.error={r.x,top+height,r.w,error};
    l.decrease={r.x,top,button,height};l.increase={r.x+r.w-button,top,button,height};
    l.value={r.x+button,top,r.w-2*button,height};return l;
}
bool validateForm(const FormModel& m) {
    if(!m.title || m.count>3 || (m.count && !m.fields))return false;
    for(std::size_t i=0;i<m.count;++i) {
        const auto& f=m.fields[i];if(!f.id || !f.label || !f.value || !f.error || !f.decrease.label || !f.increase.label || !f.decrease.action || !f.increase.action)return false;
        for(std::size_t j=0;j<i;++j)if(m.fields[j].id==f.id)return false;
    }
    return true;
}
Control FormScreen::fieldControl(Size s,std::size_t slot,bool increase) const {
    if(!model_.fields || slot>=std::min<std::size_t>(model_.count,3))return {{},nullptr,0,Availability::Hidden};
    const auto l=formFieldLayout(s,model_.count,slot);const auto& f=model_.fields[slot];const auto& c=increase?f.increase:f.decrease;
    return {increase?l.increase:l.decrease,c.label,c.action,c.state,false,f.id};
}
Control FormScreen::footerControl(Size s,std::size_t slot) const {return footer(s,slot,model_.footer);}
void FormScreen::paint(Painter& p,Size s,const Theme& t) const {
    if(!supported(s))return;base(p,s,t,model_.title);
    for(std::size_t i=0;i<std::min<std::size_t>(model_.count,3) && model_.fields;++i) {
        const auto l=formFieldLayout(s,model_.count,i);const auto& f=model_.fields[i];
        p.panel(l.bounds,t);p.text(l.label,f.label,t.muted,t.textScale);
        p.text(l.value,f.value,f.error[0]?t.danger:t.text,t.textScale-1+(s.width>=240 && l.value.h>=28?2:1));
        if(f.error[0]){p.outline(l.bounds,t.danger);p.text(l.error,f.error,t.danger,t.textScale);}
        fieldControl(s,i,false).paint(p,t);fieldControl(s,i,true).paint(p,t);
    }
    for(std::size_t i=0;i<2;++i)footerControl(s,i).paint(p,t);
}
HitList FormScreen::hits(Size s) const {
    HitList h;for(std::size_t i=0;i<std::min<std::size_t>(model_.count,3);++i){fieldControl(s,i,false).addHit(h);fieldControl(s,i,true).addHit(h);}
    for(std::size_t i=0;i<2;++i)footerControl(s,i).addHit(h);return h;
}
namespace {
constexpr int axisLine=16;
Rect channelPlot(Size size) {
    const int top=chrome(size).body.y+axisLine+10;
    return {42,top,std::max(0,size.width-46),std::max(0,size.height-top-2*axisLine-6)};
}
int channelLabelWidth(uint8_t channel,int scale) {
    return (channel>=100?3:channel>=10?2:1)*6*scale;
}
Rect channelColumn(Rect plot,const ChannelAxis& axis,std::size_t column,std::size_t count) {
    // Reserve full-size labels first, then share the remaining width.
    // Use the same widths for painting and touch at either text size.
    int before=0,total=0;
    for(std::size_t i=0;i<count;++i) {
        const int width=channelLabelWidth(axis.labels[i],2)+1;
        if(i<column)before+=width;
        total+=width;
    }
    const int spare=plot.w-total;
    const bool equal=plot.w/int(count)>=38 || spare<0;
    const int left=equal?int(column)*plot.w/int(count):before+int(column)*spare/int(count);
    const int right=equal?int(column+1)*plot.w/int(count):
        before+channelLabelWidth(axis.labels[column],2)+1+int(column+1)*spare/int(count);
    return {plot.x+left,plot.y,right-left,plot.h};
}
void channelLabels(Painter& p,Rect plot,const ChannelAxis& axis,std::size_t count,const Theme& t) {
    for(std::size_t i=0;i<count;++i) {
        const auto column=channelColumn(plot,axis,i,count);
        const bool selected=axis.labels[i]==axis.selected;
        char label[4];std::snprintf(label,sizeof label,"%u",unsigned(axis.labels[i]));
        if(channelLabelWidth(axis.labels[i],t.textScale)>column.w)continue;
        p.label({column.x,plot.y+plot.h,column.w,axisLine},label,
                selected?t.accentHigh:t.muted,Align::Center,t.textScale);
    }
}
void addChannelHits(HitList& hits,Rect plot,const ChannelAxis& axis,std::size_t count) {
    if(!axis.labels || !axis.firstAction)return;
    for(std::size_t i=0;i<count;++i) {
        auto column=channelColumn(plot,axis,i,count);
        column.h+=axisLine;
        hits.add(column,axis.firstAction+static_cast<Action>(i),true);
    }
}
bool pagedChannels(const ChannelAxis& axis) {return axis.previousPage || axis.nextPage;}
Rect channelPageBounds(Size size,bool next) {return {next?size.width-44:0,size.height-44,44,44};}
void paintChannelPages(Painter& p,Size size,const ChannelAxis& axis,const Theme& t) {
    if(!pagedChannels(axis))return;
    for(bool next:{false,true}) {
        const Action action=next?axis.nextPage:axis.previousPage;
        Control{channelPageBounds(size,next),next?">":"<",action,
                action?Availability::Available:Availability::Disabled}.paint(p,t);
    }
}
void addChannelPages(HitList& hits,Size size,const ChannelAxis& axis) {
    if(axis.previousPage)hits.add(channelPageBounds(size,false),axis.previousPage,true);
    if(axis.nextPage)hits.add(channelPageBounds(size,true),axis.nextPage,true);
}
constexpr uint16_t heatColors[]={0x1127,0x12ad,0x23ee,0x5df1,0xcf2d};
}
bool validateChart(const ChartModel& m) {
    return m.title && m.caption && m.count<=32 && (!m.count || m.samples) && m.maximum>m.minimum &&
        static_cast<unsigned>(m.guideRole)<static_cast<unsigned>(Role::Count);
}
Rect BarChartScreen::plotBounds(Size s) const {
    if(model_.channels.labels){auto r=channelPlot(s);if(pagedChannels(model_.channels))r.h=std::max(0,r.h-28);return r;}
    const auto b=chrome(s).body;return {b.x+28,b.y+8,std::max(0,b.w-32),std::max(0,b.h-32)};
}
Control BarChartScreen::footerControl(Size s,std::size_t slot) const {return footer(s,slot,model_.footer);}
void BarChartScreen::paint(Painter& p,Size s,const Theme& t) const {
    if(!supported(s))return;
    if(model_.channels.labels && validateChart(model_)) {
        const auto plot=plotBounds(s);
        p.fill({0,0,s.width,s.height},t.background);
        p.label({8,plot.y-axisLine-10,s.width-16,axisLine},model_.caption,t.muted,Align::Left,t.textScale);
        for(int tick=0;tick<=4;++tick) {
            const int y=plot.y+(plot.h-1)*(4-tick)/4;
            const auto value=int64_t(model_.minimum)+(int64_t(model_.maximum)-model_.minimum)*tick/4;
            char label[16];std::snprintf(label,sizeof label,"%ld",static_cast<long>(value));
            p.fill({plot.x,y,plot.w,1},t.border);
            p.label({0,y-axisLine/2,plot.x-4,axisLine},label,t.muted,Align::Right,t.textScale);
        }
        for(std::size_t i=0;i<model_.count;++i) {
            if(!model_.samples[i].present)continue;
            const auto column=channelColumn(plot,model_.channels,i,model_.count);
            const auto value=std::clamp(model_.samples[i].value,model_.minimum,model_.maximum);
            const int height=static_cast<int>((int64_t(value)-model_.minimum)*plot.h/(int64_t(model_.maximum)-model_.minimum));
            if(height)p.fill({column.x+2,plot.y+plot.h-height,std::max(1,column.w-4),height},
                model_.channels.labels[i]==model_.channels.selected?t.accentHigh:t.accent);
        }
        const bool any=model_.count && std::any_of(model_.samples,model_.samples+model_.count,
                                   [](const ChartSample& sample){return sample.present;});
        if(!any)p.label(plot,"NO SAMPLES",t.muted,Align::Center,t.textScale);
        channelLabels(p,plot,model_.channels,model_.count,t);
        for(std::size_t i=0;i<model_.count;++i)if(model_.samples[i].present && model_.channels.labels[i]==model_.channels.selected) {
            char label[32];
            std::snprintf(label,sizeof label,pagedChannels(model_.channels)?"CH %u / %ld NETS":"CH %u / %ld NETWORKS",unsigned(model_.channels.selected),static_cast<long>(model_.samples[i].value));
            p.label({pagedChannels(model_.channels)?48:8,s.height-axisLine,
                     s.width-(pagedChannels(model_.channels)?96:16),axisLine},label,t.accentHigh,Align::Left,t.textScale);
        }
        paintChannelPages(p,s,model_.channels,t);
        return;
    }
    base(p,s,t,model_.title);const auto plot=plotBounds(s);p.panel(plot,t);
    for(std::size_t i=0;i<2;++i)footerControl(s,i).paint(p,t);
    if(!validateChart(model_)){p.text(plot,"NO DATA",t.muted,t.textScale);return;}
    auto y=[&](int32_t value){
        const int64_t bounded=std::max<int64_t>(model_.minimum,std::min<int64_t>(value,model_.maximum));
        return plot.y+plot.h-1-static_cast<int>((bounded-model_.minimum)*(plot.h-1)/(int64_t(model_.maximum)-model_.minimum));
    };
    char high[16],low[16];std::snprintf(high,sizeof(high),"%ld",static_cast<long>(model_.maximum));std::snprintf(low,sizeof(low),"%ld",static_cast<long>(model_.minimum));
    p.text({plot.x-28,plot.y,26,12},high,t.muted,t.textScale);p.text({plot.x-28,plot.y+plot.h-12,26,12},low,t.muted,t.textScale);
    bool any=false;for(std::size_t i=0;i<model_.count;++i)any|=model_.samples[i].present;
    if(!any)p.text(plot,"NO DATA",t.muted,t.textScale);
    for(std::size_t i=0;i<model_.count;++i)if(model_.samples[i].present) {
        const auto slot=cell(plot,static_cast<int>(i),static_cast<int>(model_.count),1,1);const int top=y(model_.samples[i].value);
        p.fill({slot.x,top,slot.w,std::max(1,plot.y+plot.h-top)},t.accent);
    }
    if(model_.showGuide && model_.guide>=model_.minimum && model_.guide<=model_.maximum)
        p.fill({plot.x,y(model_.guide),plot.w,1},color(t,model_.guideRole));
    p.text({chrome(s).body.x,plot.y+plot.h+2,chrome(s).body.w,20},model_.caption,t.muted,t.textScale);
}
HitList BarChartScreen::hits(Size s) const {HitList h;if(model_.channels.labels){if(validateChart(model_)){addChannelHits(h,plotBounds(s),model_.channels,model_.count);addChannelPages(h,s,model_.channels);}return h;}for(std::size_t i=0;i<2;++i)footerControl(s,i).addHit(h);return h;}
DialogLayout dialogLayout(Size s) {
    DialogLayout l{};if(!supported(s))return l;
    l.bounds={s.width/10,s.height/5,s.width*8/10,s.height*3/5};const auto r=l.bounds;
    const int band=std::max(20,std::min(44,r.h/3)),gap=chrome(s).gap;
    l.title={r.x,r.y,r.w,band};l.message={r.x+gap,r.y+band,r.w-2*gap,r.h-2*band};
    for(int i=0;i<2;++i)l.controls[i]=cell({r.x+gap,r.y+r.h-band,r.w-2*gap,band-gap},i,2,1,gap);
    return l;
}
bool validateDialog(const DialogModel& m) {
    if(!m.title || !m.message)return false;
    for(const auto& c:m.controls)if(!c.label || !c.action)return false;return true;
}
Control DialogScreen::control(Size s,std::size_t slot) const {
    if(slot>=2)return {{},nullptr,0,Availability::Hidden};const auto& c=model_.controls[slot];
    const auto l=dialogLayout(s);const Rect a=l.controls[0],z=l.controls[1];
    return {buttonBounds({a.x,a.y,z.x+z.w-a.x,a.h},model_.controls.data(),2,slot,chrome(s).gap,true),c.label,c.action,c.state};
}
void DialogScreen::paint(Painter& p,Size s,const Theme& t) const {
    if(!supported(s))return;const auto l=dialogLayout(s);p.panel(l.bounds,t);p.text(l.title,model_.title,t.bright,t.textScale);p.text(l.message,model_.message,t.text,t.textScale);
    // Both answers at one size, the smaller of what each has room for: each fitted by itself, STOP stood taller than KEEP ON.
    Theme same=t;
    for(std::size_t i=0;i<2;++i)if(const Control c=control(s,i);c.label && c.state!=Availability::Hidden)same.textScale=fitScale({c.rect.x+3,c.rect.y,c.rect.w-6,c.rect.h},c.label,same.textScale);
    for(std::size_t i=0;i<2;++i)control(s,i).paint(p,same);
}
HitList DialogScreen::hits(Size s) const {HitList h;for(std::size_t i=0;i<2;++i)control(s,i).addHit(h);return h;}
bool validateLineHistory(const LineHistoryModel& m){return m.title&&m.count<=64&&(!m.count||m.samples)&&m.minimum<m.maximum;}
// The scale's figures are the small size a list row's second line has, and the gutter is as wide
// as the longest of them.
int LineHistoryScreen::gutter() const {
 if(!model_.unit)return 0;
 char figure[8];int longest=static_cast<int>(std::strlen(model_.unit));
 for(int v:{int(model_.minimum),int(model_.maximum),int(model_.threshold)})longest=std::max(longest,std::snprintf(figure,sizeof figure,"%d",v));
 return longest*6+4;
}
Rect LineHistoryScreen::plotBounds(Size s) const {if(!supported(s))return {};auto b=chrome(s).body;const int g=gutter();return {b.x+4+g,b.y+4,std::max(0,b.w-8-g),std::max(0,b.h-28)};}
void LineHistoryScreen::paint(Painter& p,Size s,const Theme& t) const {
 if(!supported(s))return;auto c=chrome(s);p.fill({0,0,s.width,s.height},t.background);p.text(c.header,model_.title,t.bright,t.textScale);
 auto r=plotBounds(s);p.panel(r,t);if(model_.stale)p.text({r.x,r.y,r.w,16},"STALE",t.warning,t.textScale);
 const auto yFor=[&](int32_t v){v=std::max<int32_t>(model_.minimum,std::min<int32_t>(model_.maximum,v));return r.y+r.h-1-static_cast<int>((int64_t(v-model_.minimum)*(r.h-1))/(model_.maximum-model_.minimum));};
 if(model_.unit){
  const int size=1,line=7,g=gutter();const Rect side{r.x-g,r.y,g-4,r.h};
  const auto figure=[&](int y,int v,uint16_t ink){char text[8];std::snprintf(text,sizeof text,"%d",v);p.label({side.x,y,side.w,line},text,ink,Align::Right,size);};
  figure(side.y,model_.maximum,t.muted);figure(side.y+side.h-line,model_.minimum,t.muted);
  // The threshold's figure sits level with its line, where that is clear of the two ends.
  const int at=yFor(model_.threshold)-line/2;
  if(model_.showThreshold && at>=side.y+line+2 && at+line<=side.y+side.h-line-2)figure(at,model_.threshold,t.warning);
  const Rect foot{r.x,r.y+r.h+4,r.w,line};
  p.label({side.x,foot.y,side.w,line},model_.unit,t.muted,Align::Right,size);
  p.label(foot,"OLDER",t.muted,Align::Left,size);p.label(foot,"NOW",t.muted,Align::Right,size);
 }
 if(!model_.count){p.text(r,"NO HISTORY",t.muted,t.textScale);return;}
 if(model_.showThreshold){int y=yFor(model_.threshold);p.fill({r.x,y,r.w,1},t.warning);}
 const std::size_t n=std::min<std::size_t>(model_.count,64);int px=0,py=0;bool prior=false;
 for(std::size_t i=0;i<n;++i){const auto& sample=model_.samples[i];if(!sample.present){prior=false;continue;}int x=r.x+(n<2?0:static_cast<int>(i)*(r.w-1)/static_cast<int>(n-1));int y=yFor(sample.value);if(prior){int dx=std::abs(x-px),dy=std::abs(y-py),steps=std::max(dx,dy);for(int k=0;k<=steps;++k){int xx=px+(steps?((x-px)*k/steps):0),yy=py+(steps?((y-py)*k/steps):0);p.fill({xx,yy,1,1},model_.showThreshold&&sample.value>=model_.threshold?t.danger:t.accent);}}else p.fill({x,y,2,2},t.accentHigh);px=x;py=y;prior=true;}
}
bool validateWaterfall(const WaterfallModel& m){return m.title&&m.rows<=16&&m.columns<=24&&((m.rows==0||m.columns==0)||m.bins);}
Rect WaterfallScreen::plotBounds(Size s) const {if(!supported(s))return {};if(model_.channels.labels){auto r=channelPlot(s);if(pagedChannels(model_.channels))r.h=std::max(0,r.h-28);return r;}auto b=chrome(s).body;return {b.x+4,b.y+4,std::max(0,b.w-8),std::max(0,b.h-24)};}
void WaterfallScreen::paint(Painter& p,Size s,const Theme& t) const {
 if(!supported(s))return;
 if(model_.channels.labels && validateWaterfall(model_)) {
    const auto plot=plotBounds(s);
    p.fill({0,0,s.width,s.height},t.background);
    p.label({8,plot.y-axisLine-10,s.width-16,axisLine},model_.title,t.muted,Align::Left,t.textScale);
    if(!model_.rows)p.label(plot,"NO SAMPLES",t.muted,Align::Center,t.textScale);
    for(std::size_t row=0;row<model_.rows;++row) {
        const int top=plot.y+int(row)*plot.h/int(model_.rows);
        const int bottom=plot.y+int(row+1)*plot.h/int(model_.rows);
        for(std::size_t col=0;col<model_.columns;++col) {
            const auto column=channelColumn(plot,model_.channels,col,model_.columns);
            const auto sample=model_.bins[row*model_.columns+col];
            p.fill({column.x+1,top,std::max(1,column.w-2),std::max(1,bottom-top-1)},
                   sample==255?t.border:heatColors[std::min<unsigned>(4,sample/2)]);
        }
        if(model_.ageSeconds && (row==0 || (model_.rows>=6 && row==model_.rows/2) ||
                                (model_.rows>=3 && row+1==model_.rows))) {
            char label[16];
            const auto age=model_.ageSeconds[row];
            if(age<60)std::snprintf(label,sizeof label,"%us",unsigned(age));
            else if(age<3600)std::snprintf(label,sizeof label,"%um",unsigned(age/60));
            else std::snprintf(label,sizeof label,"%uh",unsigned(std::min<uint32_t>(99,age/3600)));
            const int y=std::min(top,plot.y+plot.h-axisLine);
            p.label({0,y,plot.x-3,axisLine},label,t.muted,Align::Right,t.textScale);
        }
    }
    for(std::size_t col=0;col<model_.columns;++col)if(model_.channels.labels[col]==model_.channels.selected)
        p.outline(channelColumn(plot,model_.channels,col,model_.columns),t.accentHigh);
    channelLabels(p,plot,model_.channels,model_.columns,t);
    const bool paged=pagedChannels(model_.channels);
    for(int i=0;i<5;++i)p.fill({(paged?48:8)+i*12,s.height-13,10,9},heatColors[i]);
    p.label({paged?112:72,s.height-axisLine,paged?s.width-160:s.width-152,axisLine},
            "0-8+ NETWORKS",t.muted,Align::Left,t.textScale);
    if(!paged) {
        char selected[12];std::snprintf(selected,sizeof selected,"CH %u",unsigned(model_.channels.selected));
        p.label({s.width-80,s.height-axisLine,72,axisLine},selected,t.accentHigh,Align::Right,t.textScale);
    }
    paintChannelPages(p,s,model_.channels,t);
    if(model_.stale)p.label(plot,"STALE",t.warning,Align::Center,t.textScale);
    return;
 }
auto c=chrome(s);p.fill({0,0,s.width,s.height},t.background);p.text(c.header,model_.title,t.bright,t.textScale);auto r=plotBounds(s);p.panel(r,t);if(model_.stale)p.text({r.x,r.y,r.w,16},"STALE",t.warning,t.textScale);if(!model_.rows||!model_.columns){p.text(r,"NO SAMPLES",t.muted,t.textScale);return;}
 for(std::size_t y=0;y<model_.rows;++y)for(std::size_t x=0;x<model_.columns;++x){const auto v=model_.bins[y*model_.columns+x];const uint16_t role=v<64?t.panel:v<160?t.accent:v<224?t.warning:t.danger;const int xx=r.x+static_cast<int>(x)*r.w/static_cast<int>(model_.columns),yy=r.y+static_cast<int>(y)*r.h/static_cast<int>(model_.rows);p.fill({xx,yy,std::max(1,r.x+static_cast<int>(x+1)*r.w/static_cast<int>(model_.columns)-xx),std::max(1,r.y+static_cast<int>(y+1)*r.h/static_cast<int>(model_.rows)-yy)},role);}
}
HitList WaterfallScreen::hits(Size s) const {
    HitList hits;
    if(validateWaterfall(model_)){addChannelHits(hits,plotBounds(s),model_.channels,model_.columns);addChannelPages(hits,s,model_.channels);}
    return hits;
}

}
