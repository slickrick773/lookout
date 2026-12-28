#include "skateboard/presentation.h"
#include <algorithm>
#include <cstring>
namespace skateboard {
namespace {
int listRowGap(Size size,int rowLines) {
    return rowLines==denseListRows?2:rowLines==compactListRows?4:chrome(size).gap;
}
}
int buttonWidth(const char* label) {
    const int words=label?static_cast<int>(std::strlen(label))*12-2+6:0;       // Twice the 5 by 7 font, and a margin.
    for(int w:buttonWidths)if(words<=w)return w;
    return words;
}
Rect buttonBounds(Rect band,const ControlModel* row,std::size_t count,std::size_t slot,int gap,bool centred) {
    if(slot>=count)return {};
    int wide=0,n=0,before=0;
    for(std::size_t i=0;i<count;++i) {
        if(row[i].state==Availability::Hidden || !row[i].label)continue;
        wide=std::max(wide,buttonWidth(row[i].label));++n;if(i<slot)++before;
    }
    if(band.h<buttonHeight-4 || !n || n*wide+(n-1)*gap>band.w)return cell(band,n?before:static_cast<int>(slot),n?n:static_cast<int>(count),1,gap);
    const int all=n*wide+(n-1)*gap,height=std::min(buttonHeight,band.h);
    return {band.x+(centred?(band.w-all)/2:band.w-all)+before*(wide+gap),band.y+(band.h-height)/2,wide,height};
}
ListLayout listLayout(Size size,std::size_t count,std::size_t first,int rowLines) {
    ListLayout l{};if(!supported(size))return l;
    l.frame=chrome(size);l.viewport=l.frame.body;l.first=first;
    const int gap=listRowGap(size,rowLines);
    const int rowHeight=listRowPitch(size,rowLines)-gap;
    const auto& body=l.frame.body;
    const std::size_t slots=std::min<std::size_t>(8,(body.h+gap)/(rowHeight+gap));
    l.visible=first<count?std::min(slots,count-first):0;
    for(std::size_t i=0;i<l.visible;++i)l.rows[i]={body.x,body.y+static_cast<int>(i)*(rowHeight+gap),body.w,rowHeight};
    for(int i=0;i<2;++i)l.footer[i]=cell(l.frame.footer,i,2,1,l.frame.gap);
    return l;
}
// Rows are finger-sized where there is room: 44 pixels on a full page, 36 on a
// page shortened by a frame's bands, and 24 only on small displays.
int listRowPitch(Size s,int rowLines) {
    const bool large=largePage(s) && s.height>=240;
    if(rowLines==denseListRows)return (large?46:34)+listRowGap(s,rowLines);
    if(rowLines==compactListRows)return (large?54:40)+listRowGap(s,rowLines);
    return std::max(1,std::min(2,rowLines))*(s.width<240 || s.height<200?24:s.height<240?36:large?58:44)+chrome(s).gap;}
namespace {
Rect scrollViewport(Size s,bool footer=true,int rowLines=1) {
    auto body=chrome(s).body;
    // With no footer controls the rows use the footer band as well.
    if(!footer)body.h=s.height-body.y-chrome(s).gap;
    // Bounded row/hit storage even at the maximum supported logical size: eight whole rows and a
    // part of one, or eleven of the dense rows.
    body.h=std::min(body.h,(rowLines==denseListRows?11:8)*listRowPitch(s,rowLines)-listRowGap(s,rowLines));return body;
}
}
int listScrollLimit(Size s,std::size_t count,bool footer,int rowLines) {
    if(!supported(s) || !count)return 0;
    const auto pitch=listRowPitch(s,rowLines);
    const auto bounded=std::min<std::size_t>(count,static_cast<std::size_t>(INT32_MAX/pitch));
    return std::max(0,static_cast<int>(bounded)*pitch-listRowGap(s,rowLines)-scrollViewport(s,footer,rowLines).h);
}
ListLayout scrollingListLayout(Size s,std::size_t count,int offset,bool footer,int rowLines) {
    ListLayout l{};if(!supported(s))return l;
    l.frame=chrome(s);l.viewport=scrollViewport(s,footer,rowLines);
    const auto body=l.viewport;const int pitch=listRowPitch(s,rowLines),height=pitch-listRowGap(s,rowLines);
    offset=std::max(0,std::min(offset,listScrollLimit(s,count,footer,rowLines)));
    l.first=static_cast<std::size_t>(offset/pitch);
    int y=body.y-offset%pitch;
    if(y+height<=body.y){++l.first;y+=pitch;}
    for(std::size_t i=l.first;i<count && l.visible<l.rows.size() && y<body.y+body.h;++i,y+=pitch)
        l.rows[l.visible++]={body.x,y,body.w-12,height};
    for(int i=0;i<2;++i)l.footer[i]=cell(l.frame.footer,i,2,1,l.frame.gap);
    l.rail={body.x+body.w-6,body.y,6,body.h};
    const int limit=listScrollLimit(s,count,footer,rowLines);
    const int thumb=limit?std::max(12,static_cast<int>(int64_t(body.h)*body.h/(int64_t(body.h)+limit))):body.h;
    l.thumb={l.rail.x,body.y+(limit?static_cast<int>(int64_t(offset)*(body.h-thumb)/limit):0),6,thumb};
    if(!limit){l.rail={};l.thumb={};} // Everything fits: no marker.
    return l;
}
ListLayout ListScreen::layout(Size s) const {
    const bool footer=model_.footer[0].state!=Availability::Hidden || model_.footer[1].state!=Availability::Hidden;
    return model_.scrollOffset<0?listLayout(s,model_.rows?model_.count:0,model_.first,model_.rowLines):
        scrollingListLayout(s,model_.rows?model_.count:0,model_.scrollOffset,footer,model_.rowLines);
}
ListWindow listWindow(Size s,std::size_t count,int offset,bool footer,int rowLines) {
    const auto l=scrollingListLayout(s,count,offset,footer,rowLines);return {l.first,l.visible};
}
namespace {
// The row at a position in the whole list, or null when a windowed model does not hold it.
const ListRow* rowAt(const ListModel& m,std::size_t position) {
    if(!m.rows || position>=m.count)return nullptr;
    if(!m.windowCount)return &m.rows[position];
    return position>=m.windowFirst && position-m.windowFirst<m.windowCount?&m.rows[position-m.windowFirst]:nullptr;
}
}
bool validateList(const ListModel& m) {
    if(m.rowLines<1 || m.rowLines>denseListRows || !m.title || (m.count && !m.rows))return false;
    if(m.windowCount && (m.windowFirst>m.count || m.windowCount>m.count-m.windowFirst))return false;
    const std::size_t held=m.windowCount?m.windowCount:m.count;
    for(std::size_t i=0;i<held;++i) {
        if(!m.rows[i].id || !m.rows[i].label || !m.rows[i].value || !m.rows[i].action)return false;
        for(std::size_t j=0;j<i;++j)if(m.rows[i].id==m.rows[j].id)return false;
    }
    return true;
}
Control ListScreen::rowControl(Size size,std::size_t slot) const {
    const auto l=layout(size);
    if(slot>=l.visible)return {{},nullptr,0,Availability::Hidden};
    const ListRow* held=rowAt(model_,l.first+slot);
    if(!held)return {{},nullptr,0,Availability::Hidden};      // Outside the window the model supplied.
    const auto& row=*held;
    return {intersect(l.rows[slot],l.viewport),row.label,row.action,row.state,row.id==model_.selected,row.id};
}
Control ListScreen::footerControl(Size size,std::size_t slot) const {
    if(slot>=2)return {{},nullptr,0,Availability::Hidden};
    const auto& f=model_.footer[slot];const auto c=chrome(size);
    return {buttonBounds(c.footer,model_.footer.data(),2,slot,c.gap),f.label,f.action,f.state};
}
void ListScreen::paint(Painter& p,Size size,const Theme& t) const {
    if(!supported(size))return;
    const auto l=layout(size);
    p.fill({0,0,size.width,size.height},t.background);p.fill(l.frame.header,t.panel);
    p.text(l.frame.header,model_.title,t.bright,t.textScale);
    if(!l.visible)p.text(l.frame.body,"NO ITEMS",t.muted,t.textScale);
    for(std::size_t i=0;i<l.visible;++i) {
        const auto c=rowControl(size,i);if(c.state==Availability::Hidden)continue;
        const auto& row=*rowAt(model_,l.first+i);
        const bool selected=c.selected && c.state==Availability::Available;
        ClippedPainter clipped(p,l.viewport);Painter& ink=model_.scrollOffset>=0?static_cast<Painter&>(clipped):p;const auto rect=l.rows[i];
        ink.fill(rect,selected?t.accent:t.panel);ink.outline(rect,selected?t.accentHigh:t.border);
        const auto fg=c.state==Availability::Unavailable?t.unavailable:c.state==Availability::Disabled?t.disabled:selected?t.onAccent:t.text;
        const bool live=c.state==Availability::Available;
        // Optional health bar at the left edge, and a quieter middle column.
        const int bar=row.mark==Role::Count?0:3*t.textScale;
        if(bar)ink.fill({rect.x+2,rect.y+2,bar,rect.h-4},live?color(t,row.mark):fg);
        const int x=rect.x+8+(bar?bar+2:0),width=rect.x+rect.w-8-x;
        const bool middle=row.detail && row.detail[0],two=middle && row.extra && row.extra[0];
        const auto tint=[&](Role role){return selected || !live?fg:role==Role::Count?t.muted:color(t,role);};
        const uint16_t valueInk=tint(row.valueRole);
        if(row.subtitle) {
            const int bars=row.signalBars<0?0:std::min(5,row.signalBars);
            const int unit=t.textScale>=3?3:2;                // The signal bars: half as large again beside large text.
            const int barWidth=row.signalBars>=0?21*unit:
                row.value && row.value[0]?static_cast<int>(std::strlen(row.value))*6*t.textScale+8:0;
            const bool compact=row.smallerSecondary && model_.rowLines>=compactListRows;
            // A dense row with two lines gives the title the larger share, so it clears the top edge.
            const bool dense=model_.rowLines==denseListRows;
            const int titleHeight=compact && row.caption?16:dense?rect.h*3/5:rect.h/(row.caption?3:2);
            const int secondaryHeight=row.caption?(rect.h-titleHeight)/2:rect.h-titleHeight;
            const int secondaryScale=row.smallerSecondary?std::max(1,t.textScale-1):t.textScale;
            const char* title=row.label;
            char shortened[64];
            // With signal bars, the value is the figure they stand for. The bars then take the row's full
            // height, and the figure sits small at their foot, to their left, in their colour.
            const bool figure=row.signalBars>=0 && row.value && row.value[0];
            const int figureWidth=figure?static_cast<int>(std::strlen(row.value))*6*secondaryScale+6:0;
            const int beside=figure?barWidth+figureWidth:0;   // kept clear on the lower lines
            const int cells=std::clamp((width-barWidth)/(6*std::max(1,int(t.textScale))),0,63);
            if(row.elideTitle && title && std::strlen(title)>static_cast<size_t>(cells)) {
                const int dots=std::min(cells,3);
                std::memcpy(shortened,title,cells-dots);
                std::memset(shortened+cells-dots,'.',dots);
                shortened[cells]=0;
                title=shortened;
            }
            ink.label({x,rect.y,width-barWidth,titleHeight},title,fg,Align::Left,t.textScale);
            ink.label({x,rect.y+titleHeight,width-beside,secondaryHeight},row.subtitle,tint(Role::Muted),Align::Left,secondaryScale);
            const int foot=figure?rect.y+rect.h-4:rect.y+titleHeight-2,tallest=figure?rect.h-8:titleHeight-4;
            if(figure)ink.label({x+width-barWidth-figureWidth,foot-7*secondaryScale,figureWidth-4,7*secondaryScale},
                                row.value,tint(row.signalRole),Align::Right,secondaryScale);
            if(row.caption)ink.label({x,rect.y+titleHeight+secondaryHeight,width-beside,rect.h-titleHeight-secondaryHeight},
                                     row.caption,tint(Role::Muted),Align::Left,secondaryScale);
            if(row.signalBars<0 && barWidth)ink.label({x+width-barWidth,rect.y,barWidth,titleHeight},row.value,valueInk,Align::Right,t.textScale);
            if(row.signalBars>=0)for(int b=0;b<5;++b) {
                const int h=std::max(3,(b+1)*std::max(1,tallest)/5);
                const Rect segment{x+width-19*unit+b*4*unit,foot-h,5*unit/2,h};
                if(b<bars)ink.fill(segment,tint(row.signalRole));
                else ink.outline(segment,t.border);
            }
        } else if(two) {
            // Label, two short figures in their own columns, then the value.
            const int left=width*37/100,column=width*19/100;
            ink.label({x,rect.y,left-3,rect.h},row.label,fg,Align::Left,t.textScale);
            ink.label({x+left,rect.y,column,rect.h},row.detail,tint(row.detailRole),Align::Right,t.textScale);
            ink.label({x+left+column,rect.y,column,rect.h},row.extra,tint(row.extraRole),Align::Right,t.textScale);
            ink.label({x+left+2*column,rect.y,width-left-2*column,rect.h},row.value,valueInk,Align::Right,t.textScale);
        } else {
            // The value keeps room for six characters on a narrow screen; a longer name takes what a shorter value leaves.
            const int valued=row.value && row.value[0]?static_cast<int>(std::strlen(row.value))*6*t.textScale+8:0;
            const int left=middle?width*2/5:std::max(width*3/5,width-valued),mid=middle?width*3/10:0;
            ink.label({x,rect.y,left-3,rect.h},row.label,fg,Align::Left,t.textScale);
            if(middle)ink.label({x+left+4,rect.y,mid-6,rect.h},row.detail,tint(row.detailRole),Align::Left,t.textScale);
            ink.label({x+left+mid,rect.y,width-left-mid,rect.h},row.value,valueInk,Align::Right,t.textScale);
        }
    }
    if(model_.scrollOffset>=0) {
        p.fill(l.rail,t.border);p.fill(l.thumb,t.accent);
    }
    for(std::size_t i=0;i<2;++i)footerControl(size,i).paint(p,t);
}
HitList ListScreen::hits(Size size) const {
    HitList h;const auto l=layout(size);
    for(std::size_t i=0;i<l.visible;++i)rowControl(size,i).addHit(h);
    for(std::size_t i=0;i<2;++i)footerControl(size,i).addHit(h);
    return h;
}
bool validateDetail(const DetailModel& m) {
    if(!m.title || m.count>64 || (m.count && !m.fields) || (m.first && m.first>=m.count))return false;
    for(std::size_t i=0;i<m.count;++i)if(!m.fields[i].label || !m.fields[i].value)return false;
    return true;
}
std::size_t detailCapacity(Size size,bool inset) {
    const auto body=detailLayout(size,0,inset).body;
    const int row=size.width>=240 && size.height>=240?36:18;
    return static_cast<std::size_t>(std::max(4,std::min(8,body.h/row)));
}
DetailLayout detailLayout(Size size,std::size_t count,bool inset,std::size_t first,bool hasFooter) {
    DetailLayout l{};if(!supported(size))return l;
    l.bounds=inset?Rect{size.width/10,size.height/10,size.width*8/10,size.height*8/10}:Rect{0,0,size.width,size.height};
    const int gap=chrome(size).gap;const auto b=l.bounds;
    const int band=std::max(18,std::min(44,b.h/5));
    l.title={b.x,b.y,b.w,band};l.body={b.x+gap,b.y+band+gap,b.w-2*gap,b.h-(hasFooter?2:1)*band-2*gap};
    if(count<=4) {
        l.visible=l.capacity=count;
        for(std::size_t i=0;i<l.visible;++i)l.fields[i]=cell(l.body,static_cast<int>(i),1,static_cast<int>(l.visible),0);
    } else {
        // Fixed rows, one page at a time, with a position marker on the right.
        const int row=size.width>=240 && size.height>=240?36:18;
        l.capacity=static_cast<std::size_t>(std::max(4,std::min(8,l.body.h/row)));
        l.first=std::min(first,count-1);
        l.visible=std::min(count-l.first,l.capacity);
        const Rect rows{l.body.x,l.body.y,l.body.w-8,l.body.h};
        for(std::size_t i=0;i<l.visible;++i)l.fields[i]=cell(rows,static_cast<int>(i),1,static_cast<int>(l.capacity),0);
        l.rail={l.body.x+l.body.w-6,l.body.y+2,4,l.body.h-4};
        const int thumb=std::max(8,static_cast<int>(int64_t(l.rail.h)*static_cast<int64_t>(l.capacity)/static_cast<int64_t>(count)));
        const int travel=l.rail.h-thumb;
        const std::size_t last=count-std::min(count,l.capacity);
        l.thumb={l.rail.x,l.rail.y+(last?static_cast<int>(int64_t(travel)*static_cast<int64_t>(std::min(l.first,last))/static_cast<int64_t>(last)):0),4,thumb};
        if(count<=l.capacity){l.rail={};l.thumb={};} // Everything fits: no marker.
    }
    const Rect footer{b.x+gap,b.y+b.h-band,b.w-2*gap,band-gap};
    for(int i=0;i<2;++i)l.footer[i]=cell(footer,i,2,1,gap);
    return l;
}
int detailRowPitch(Size size) {return size.width>=240 && size.height>=240?36:18;}
int detailScrollLimit(Size size,std::size_t count,bool inset,bool footer) {
    if(!supported(size) || !count)return 0;
    const int pitch=detailRowPitch(size);
    const auto bounded=std::min<std::size_t>(count,static_cast<std::size_t>(INT32_MAX/pitch));
    return std::max(0,static_cast<int>(bounded)*pitch-(detailLayout(size,0,inset,0,footer).body.h-2));
}
DetailLayout scrollingDetailLayout(Size size,std::size_t count,bool inset,int offset,bool footer) {
    DetailLayout l=detailLayout(size,0,inset,0,footer);if(!supported(size))return l;
    const int pitch=detailRowPitch(size),limit=detailScrollLimit(size,count,inset,footer);
    offset=std::max(0,std::min(offset,limit));
    // Rows move inside the body's outline, one pixel in on every side.
    const Rect view{l.body.x+1,l.body.y+1,l.body.w-2,l.body.h-2};
    l.scrolling=true;l.capacity=static_cast<std::size_t>(std::max(1,view.h/pitch));
    l.first=static_cast<std::size_t>(offset/pitch);
    int y=view.y-offset%pitch;
    for(std::size_t i=l.first;i<count && l.visible<l.fields.size() && y<view.y+view.h;++i,y+=pitch)
        l.fields[l.visible++]={view.x,y,view.w-(limit?8:0),pitch};
    if(limit) {
        l.rail={l.body.x+l.body.w-6,l.body.y+2,4,l.body.h-4};
        const int thumb=std::max(8,static_cast<int>(int64_t(l.rail.h)*l.body.h/(int64_t(l.body.h)+limit)));
        l.thumb={l.rail.x,l.rail.y+static_cast<int>(int64_t(offset)*(l.rail.h-thumb)/limit),4,thumb};
    }
    return l;
}
DetailLayout DetailScreen::layout(Size size) const {
    const std::size_t count=model_.fields?model_.count:0;
    const bool footer=model_.footer[0].state!=Availability::Hidden || model_.footer[1].state!=Availability::Hidden;
    return model_.scrollOffset<0?detailLayout(size,count,inset_,model_.first,footer):
        scrollingDetailLayout(size,count,inset_,model_.scrollOffset,footer);
}
Control DetailScreen::footerControl(Size size,std::size_t slot) const {
    if(slot>=2)return {{},nullptr,0,Availability::Hidden};
    const auto l=layout(size);const auto& f=model_.footer[slot];
    const Rect a=l.footer[0],z=l.footer[1];
    return {buttonBounds({a.x,a.y,z.x+z.w-a.x,a.h},model_.footer.data(),2,slot,chrome(size).gap),f.label,f.action,f.state};
}
void DetailScreen::paint(Painter& p,Size size,const Theme& t) const {
    if(!supported(size))return;
    const auto l=layout(size);
    p.fill(l.bounds,t.background);p.outline(l.bounds,t.border);p.fill(l.title,t.panel);p.text(l.title,model_.title,t.bright,t.textScale);
    p.panel(l.body,t);
    for(std::size_t i=0;i<l.visible;++i) {
        const auto r=l.fields[i];
        const auto& field=model_.fields[l.first+i];
        const int labelWidth=static_cast<int>(std::strlen(field.label))*6*t.textScale+22;
        const int left=std::max(r.w*2/5,std::min(r.w*3/5,labelWidth));
        const bool highlighted=field.highlighted;
        // A scrolling page keeps the rows that cross the body's edge inside it.
        const Rect inner{l.body.x+1,l.body.y+1,l.body.w-2,l.body.h-2};
        ClippedPainter clipped(p,inner);Painter& ink=l.scrolling?static_cast<Painter&>(clipped):p;
        if(highlighted){ink.fill(r,t.accent);ink.outline(r,t.accentHigh);}
        ink.label({r.x+8,r.y,left-10,r.h},field.label,highlighted?t.onAccent:t.muted,Align::Left,t.textScale);
        ink.label({r.x+left,r.y,r.w-left-8,r.h},field.value,highlighted?t.onAccent:t.text,Align::Left,t.textScale);
    }
    if(l.rail.h>0){p.fill(l.rail,t.border);p.fill(l.thumb,t.accent);}
    for(std::size_t i=0;i<2;++i)footerControl(size,i).paint(p,t);
}
HitList DetailScreen::hits(Size size) const {
    HitList h;for(std::size_t i=0;i<2;++i)footerControl(size,i).addHit(h);return h;
}
namespace {
Control pageFooter(Size s,std::size_t slot,const std::array<ControlModel,2>& footer) {
    if(slot>=footer.size())return {{},nullptr,0,Availability::Hidden};
    const auto c=chrome(s);const auto& f=footer[slot];
    return {buttonBounds(c.footer,footer.data(),2,slot,c.gap),f.label,f.action,f.state};
}
void pageBase(Painter& p,Size s,const Theme& t,const char* title) {
    p.fill({0,0,s.width,s.height},t.background);p.text(chrome(s).header,title,t.bright,t.textScale);
}
}
bool validateDashboard(const DashboardModel& m) {
    if(!m.title || m.count>8 || (m.count && !m.cards))return false;
    for(std::size_t i=0;i<m.count;++i)if(!m.cards[i].label || !m.cards[i].value)return false;
    return true;
}
Rect DashboardScreen::cardBounds(Size s,std::size_t slot) const {
    const std::size_t count=std::min<std::size_t>(model_.count,8);
    if(!model_.cards || slot>=count)return {};
    // Two by two up to four cards; beyond that, more columns when wide, more rows when tall.
    const bool wide=s.width>s.height;
    const int columns=count<=4?2:wide?(count<=6?3:4):2;
    const int rows=count<=4?2:wide?2:(count<=6?3:4);
    const auto c=chrome(s);return cell(c.body,static_cast<int>(slot),columns,rows,c.gap);
}
Control DashboardScreen::footerControl(Size s,std::size_t slot) const {return pageFooter(s,slot,model_.footer);}
void DashboardScreen::paint(Painter& p,Size s,const Theme& t) const {
    pageBase(p,s,t,model_.title);
    for(std::size_t i=0;i<std::min<std::size_t>(model_.count,8) && model_.cards;++i) {
        const auto r=cardBounds(s,i);p.panel(r,t);
        p.text({r.x+3,r.y+1,r.w-6,r.h/3},model_.cards[i].label,t.muted,t.textScale);
        p.text({r.x+3,r.y+r.h/3,r.w-6,r.h*2/3-1},model_.cards[i].value,t.bright,t.textScale-1+(s.width>=240 && r.h>=60?2:1));
    }
    for(std::size_t i=0;i<2;++i)footerControl(s,i).paint(p,t);
}
HitList DashboardScreen::hits(Size s) const {
    HitList h;for(std::size_t i=0;i<2;++i)footerControl(s,i).addHit(h);return h;
}
bool validateSettings(const SettingsModel& m) {
    if(!m.title || m.count>4 || (m.count && !m.rows))return false;
    for(std::size_t i=0;i<m.count;++i)if(!m.rows[i].label || !m.rows[i].value || !m.rows[i].action)return false;
    return true;
}
Rect SettingsScreen::rowBounds(Size s,std::size_t slot) const {
    if(!model_.rows || slot>=std::min<std::size_t>(model_.count,4))return {};
    const auto c=chrome(s);return cell(c.body,static_cast<int>(slot),1,static_cast<int>(std::min<std::size_t>(model_.count,4)),c.gap);
}
Control SettingsScreen::rowControl(Size s,std::size_t slot) const {
    const auto r=rowBounds(s,slot);if(!r.w)return {{},nullptr,0,Availability::Hidden};
    const auto& row=model_.rows[slot];const int split=r.w/2;
    return {{r.x+split,r.y,r.w-split,r.h},row.value,row.action,row.state,row.selected};
}
Control SettingsScreen::footerControl(Size s,std::size_t slot) const {return pageFooter(s,slot,model_.footer);}
void SettingsScreen::paint(Painter& p,Size s,const Theme& t) const {
    pageBase(p,s,t,model_.title);
    for(std::size_t i=0;i<std::min<std::size_t>(model_.count,4) && model_.rows;++i) {
        const auto& row=model_.rows[i];if(row.state==Availability::Hidden)continue;
        const auto r=rowBounds(s,i);p.panel(r,t);
        const auto fg=row.state==Availability::Available?t.text:row.state==Availability::Disabled?t.disabled:t.unavailable;
        p.label({r.x+8,r.y,r.w/2-11,r.h},row.label,fg,Align::Left,t.textScale);rowControl(s,i).paint(p,t);
    }
    for(std::size_t i=0;i<2;++i)footerControl(s,i).paint(p,t);
}
HitList SettingsScreen::hits(Size s) const {
    HitList h;for(std::size_t i=0;i<std::min<std::size_t>(model_.count,4);++i)rowControl(s,i).addHit(h);
    for(std::size_t i=0;i<2;++i)footerControl(s,i).addHit(h);return h;
}
}
