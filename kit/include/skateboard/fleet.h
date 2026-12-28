#pragma once
#include "skateboard/connections.h"
#include "skateboard/catalog_views.h"
#include "skateboard/slick.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <optional>

namespace skateboard {
// A roster laid out as a grid of tiles, twelve to a screen, and a scrolling detail view, sharing a
// frame. A roster longer than the grid holds goes on in more grids to the right, reached by
// dragging sideways; `offset` is how far it has been dragged, in pixels. The product supplies
// identities, text and actions; both paint and input use the same layout.
// `cells` are a row's figures for the table (FleetColumn), after its name.
struct FleetRow {char name[20]{},state[36]{};Role role=Role::Muted;Action action=0;char cells[9][8]{};};
// The table: with columns given, the roster is one row to a node under a strip of the page's switches, scrolled
// up and down, and the bridges are a page of their own (`bridges`). Without, it is the grid of tiles beside them.
struct FleetControl {const char* caption="";const char* value="";Action action=0;bool on=false;};
struct FleetColumn {const char* heading="";uint8_t chars=0;bool right=false;};
struct FleetChannel {uint8_t channel=0;bool known=false;uint32_t attempts=0,empty=0,aps=0;};
struct FleetModel {
    const FleetRow* nodes=nullptr;size_t count=0,offset=0;   // offset: the roster's sideways scroll, in pixels.
    bool detail=false,live=false;
    const DiagnosticFact* facts=nullptr;size_t factCount=0;
    const FleetChannel* channels=nullptr;size_t channelCount=0;
    int detailOffset=0;
    const char* channelState="";
    const char* accessoryState="";
    Action previous=0,next=0,diagnostics=0;
    const FleetControl* controls=nullptr;size_t controlCount=0;
    const FleetColumn* columns=nullptr;size_t columnCount=0;   // The first is the row's name; the rest its cells in order.
    bool bridges=false;
    int across=0;                                              // How far a table wider than the page is dragged sideways, in pixels: every column but the first moves.
    const char* empty="";                                      // Said in the table's place while it has no row.
};

class FleetScreen final : public Screen {
public:
    FleetScreen(const FleetModel& fleet,const ConnectionsModel& controls):m_(fleet),controls_(controls){}
    static constexpr int railHeight=6,widestTile=100;
    // Tiles in one grid: as many across as are 100 pixels wide or more (three on a tall screen,
    // two beside the bridges on a wide one), and as many rows as fit; twelve either way.
    // On a large page (core.h) a tile is wider and taller, for its name in the page's text and its second
    // line a size under it: two across beside the bridges, fourteen at once.
    int columns(Size s) const {return std::max(2,listArea(s).w/(largePage(s)?180:widestTile));}
    static int tileHeight(Size s) {return largePage(s)?42:s.width>s.height?30:36;}
    static int tileSecond(Size s) {return largePage(s)?17:11;}          // The second line's height, and its text's size.
    static int tileSecondScale(Size s) {return largePage(s)?2:1;}
    int rows(Size s) const {
        const Rect a=listArea(s);
        const int filled=int((m_.count+size_t(columns(s))-1)/size_t(columns(s)));
        const int fit=std::max(1,(a.h-rosterStart(s)-railHeight)/tileHeight(s));
        return std::max(1,std::min(fit,std::max(1,filled)));
    }
    int capacity(Size s) const {
        const Rect a=listArea(s);
        return columns(s)*std::max(1,(a.h-rosterStart(s)-railHeight)/tileHeight(s));
    }
    int pages(Size s) const {return std::max(1,int((m_.count+size_t(capacity(s))-1)/size_t(capacity(s))));}
    // Where the roster's tiles are, and how far it can be dragged sideways.
    // In the table: the rows' room, and how far they can be dragged up.
    bool table() const {return m_.columns && m_.columnCount;}
    static int controlHeight(Size s){return largePage(s)?46:34;}
    static int headingHeight(Size s){return largePage(s)?18:11;}
    static int rowHeight(Size s){return largePage(s)?30:22;}
    // The strip: each switch as wide as its words need, the spare shared out; in two rows when one will not hold them.
    static int stripGap(Size s){return largePage(s)?6:4;}
    static int controlNeed(const FleetControl& c,Size s) {
        const int small=largePage(s)?2:1,big=largePage(s)?3:2;
        const int caption=int(std::strlen(c.caption)),value=int(std::strlen(c.value));
        return (value?std::max(caption*6*small,value*6*big):caption*6*big)+(largePage(s)?10:6);
    }
    int stripNeed(Size s,size_t from,size_t to) const {int sum=0;for(size_t i=from;i<to;++i)sum+=controlNeed(m_.controls[i],s);return sum+stripGap(s)*std::max(0,int(to-from)-1);}
    int stripRows(Size s) const {return m_.controlCount>1 && stripNeed(s,0,m_.controlCount)>body(s).w?2:1;}
    int stripHeight(Size s) const {return stripRows(s)*controlHeight(s)+(stripRows(s)-1)*stripGap(s);}
    Rect controlBounds(Size s,size_t index) const {
        const Rect b=body(s);const int rows=stripRows(s),gap=stripGap(s);
        const size_t first=rows==2?(m_.controlCount+1)/2:m_.controlCount;
        const size_t from=index<first?0:first,to=index<first?first:m_.controlCount;
        const int room=b.w-gap*(int(to-from)-1),need=stripNeed(s,from,to)-gap*(int(to-from)-1);
        int x=b.x;Rect out{};
        for(size_t i=from;i<=index;++i) {
            const int own=controlNeed(m_.controls[i],s);
            const int w=i+1==to?b.x+b.w-x:need<=room?own+(room-need)/int(to-from):own*room/std::max(1,need);
            out={x,b.y+(index<first?0:controlHeight(s)+gap),w,controlHeight(s)};x+=w+gap;
        }
        return out;
    }
    Rect rosterViewport(Size s) const {
        if(table()){const Rect b=body(s);const int top=stripHeight(s)+4+headingHeight(s);return {b.x,b.y+top,b.w,std::max(0,b.h-top-(acrossLimit(s)?acrossRail:0))};}
        const Rect a=listArea(s);return {a.x,a.y+rosterStart(s),a.w,rows(s)*tileHeight(s)};
    }
    // How far the table goes sideways: nothing where the page holds every column. Its text's size is the last one it was
    // drawn at, since a page's hits are asked for without its theme.
    static constexpr int acrossRail=5;
    static int tableGap(Size s){return largePage(s)?10:6;}
    int tableNeed(Size s) const {int sum=0;for(size_t i=0;i<m_.columnCount;++i)sum+=int(m_.columns[i].chars)*6*drawnScale_+tableGap(s);return sum;}
    int acrossLimit(Size s) const {return table() && !m_.bridges && !m_.detail?std::max(0,tableNeed(s)-(body(s).w-6)):0;}
    int rosterLimit(Size s) const {
        if(table())return std::max(0,int(m_.count)*rowHeight(s)-rosterViewport(s).h);
        return (pages(s)-1)*listArea(s).w;
    }
    Rect detailViewport(Size s) const {return body(s);}
    int detailHeight(Size s) const {
        const int cols=factColumns(s);
        return int((m_.factCount+cols-1)/cols)*factHeight(s)+tableHeading(s)+int(std::max<size_t>(1,m_.channelCount))*channelHeight(s);
    }
    int detailLimit(Size s) const {return m_.live?std::max(0,detailHeight(s)-body(s).h):0;}
    Rect acceptBounds(Size s) const {
        const Rect a=listArea(s);
        return {a.x,a.y+a.h+4,a.w,buttonHeight};
    }
    void paint(Painter& p,Size s,const Theme& t) const override {drawnScale_=t.textScale;render(&p,nullptr,s,t);}
    HitList hits(Size s) const override {HitList h;render(nullptr,&h,s,slick);return h;}
private:
    const FleetModel& m_;const ConnectionsModel& controls_;mutable int drawnScale_=2;
    static Rect body(Size s){const int top=chrome(s).header.h+4;return {4,top,s.width-8,s.height-top-4};}
    Rect listArea(Size s) const {
        auto r=body(s);
        if(s.width>s.height){r.w=(r.w-sectionGap)/2;}
        else r.h-=bridgeHeight+stackGap;
        if(controls_.accept)r.h-=buttonHeight+4;
        return r;
    }
    // Lower than a button, so that twelve nodes show at once.
    static int nodeButtonWidth(Size s){return largePage(s)?84:58;}
    static int nodeButtonHeight(Size s){return largePage(s)?40:32;}
    static int rosterStart(Size s){return nodeButtonHeight(s)+2;}
    static constexpr int bridgeHeight=154,sectionGap=24,stackGap=12;   // Side by side; one above the other.
    Rect other(Size s) const {
        auto r=body(s);
        if(s.width>s.height){r.w=(r.w-sectionGap)/2;r.x+=r.w+sectionGap;}
        else {
            const int end=rosterStart(s)+rows(s)*tileHeight(s)+(pages(s)>1?railHeight:0);
            r.y+=controls_.accept?r.h-bridgeHeight:std::min(end+stackGap,r.h-bridgeHeight);
            r.h=bridgeHeight;
        }
        return r;
    }
    // On a large page a fact has its label a size up and its value in the page's text, three across.
    static int tableTitle(Size s){return largePage(s)?26:20;}
    static int tableHeading(Size s){return largePage(s)?52:38;}
    static int channelHeight(Size s){return largePage(s)?27:21;}
    static int factColumns(Size s){return largePage(s)?3:s.width>s.height?4:3;}
    static int factHeight(Size s){return largePage(s)?44:s.width>s.height?30:34;}
    void paintDetail(Painter& painter,Size size,const Theme& theme) const {
        const Rect view=body(size);
        ClippedPainter p(painter,view);
        if(!m_.live){p.label(view,"NODE OFFLINE",theme.warning,Align::Center,theme.textScale);return;}
        const int limit=detailLimit(size);
        const int offset=std::clamp(m_.detailOffset,0,limit);
        const int width=view.w-(limit?6:0);
        const int cols=factColumns(size),height=factHeight(size);
        int top=view.y-offset;
        for(size_t i=0;i<m_.factCount;++i){
            Rect r=cell({view.x,top+int(i/cols)*height,width,height-2},i%cols,cols,1,2);
            if(!intersect(view,r).h)continue;
            p.fill(r,theme.panel);
            // Every label at the one small size, with the value clear below it: at the page's size a
            // long label shrank and a short one did not, and the value sat against both.
            const int small=largePage(size)?2:1;
            p.label({r.x+3,r.y+2,r.w-6,7*small},m_.facts[i].label,theme.muted,Align::Left,small);
            p.label({r.x+3,r.y+4+7*small,r.w-6,r.h-5-7*small},m_.facts[i].value,theme.bright,Align::Left,theme.textScale);
        }
        top+=int((m_.factCount+cols-1)/cols)*height;
        const int title=tableTitle(size),rowHigh=channelHeight(size);
        p.label({view.x,top,width,title},"SCAN TOTALS",theme.accentHigh,Align::Left,theme.textScale);
        const char* headings[]={"CH","TRIES","EMPTY","APs"};
        for(int j=0;j<4;++j)p.label(cell({view.x,top+title,width,tableHeading(size)-title-2},j,4,1,2),headings[j],theme.muted,Align::Right,theme.textScale);
        top+=tableHeading(size);
        if(!m_.channelCount)p.label({view.x,top,width,rowHigh},m_.channelState,theme.muted,Align::Left,theme.textScale);
        for(size_t i=0;i<m_.channelCount;++i){
            Rect r{view.x,top+int(i)*rowHigh,width,rowHigh-1};
            if(!intersect(view,r).h)continue;
            const auto& c=m_.channels[i];
            const uint32_t values[]={c.channel,c.attempts,c.empty,c.aps};
            p.fill(r,theme.panel);
            for(int j=0;j<4;++j){
                char value[12];std::snprintf(value,sizeof value,"%lu",static_cast<unsigned long>(values[j]));
                p.label(cell(r,j,4,1,2),j && !c.known?"--":value,theme.text,Align::Right,theme.textScale);
            }
        }
        if(limit){
            const int thumb=std::max(12,view.h*view.h/detailHeight(size));
            const Rect rail{view.x+view.w-3,view.y,3,view.h};
            p.fill(rail,theme.panel);p.fill({rail.x,rail.y+offset*(view.h-thumb)/limit,rail.w,thumb},theme.accentHigh);
        }
    }
    void render(Painter* p,HitList* hits,Size s,const Theme& t) const {
        if(p)p->fill(body(s),t.background);
        const auto label=[&](Rect r,const char* text,uint16_t ink,Align align=Align::Left){
            if(p)p->label(r,text,ink,align,std::max(1,fitScale(r,text,t.textScale)));
        };
        const auto control=[&](Rect r,const char* text,Action a,bool selected=false){
            Control c{r,text,a,Availability::Available,selected};
            if(p){
                auto fitted=t;
                fitted.textScale=fitScale({0,0,r.w-6,r.h},text,t.textScale);
                c.paint(*p,fitted);
            }
            if(hits)c.addHit(*hits);
        };
        const Rect a=listArea(s),b=m_.bridges?body(s):other(s);
        const size_t total=m_.detail?m_.channelCount:m_.count;
        if(m_.detail){
            if(p)paintDetail(*p,s,t);
            return;
        }else if(table() && !m_.bridges){
            renderTable(p,hits,s,t);
            return;
        }else{
          if(!m_.bridges){
            const int buttonWide=nodeButtonWidth(s),buttonHigh=nodeButtonHeight(s);
            label({a.x,a.y,a.w-buttonWide-4,buttonHigh},"NODES",t.accentHigh);
            if(hits && m_.diagnostics)hits->add({a.x,a.y,a.w-buttonWide-4,buttonHigh},m_.diagnostics,true);
            control({a.x+a.w-buttonWide,a.y,buttonWide,buttonHigh},controls_.rows[0].enabled?"ON":"OFF",controls_.rows[0].toggle,true);
            if(!total)label({a.x,a.y+rosterStart(s),a.w,44},controls_.rows[0].state,t.muted);
            {
                // The grid: page by page from the left, each page filled row by row, two across.
                const Rect view=rosterViewport(s);
                const int scroll=std::clamp(int(m_.offset),0,rosterLimit(s));
                const int per=capacity(s),across=columns(s),tileWidth=view.w/across,high=tileHeight(s);
                std::optional<ClippedPainter> clipped;
                if(p)clipped.emplace(*p,view);
                for(size_t i=0;i<total;++i){
                    const int page=int(i)/per,k=int(i)%per;
                    Rect r{view.x+page*view.w+(k%across)*tileWidth-scroll+1,view.y+(k/across)*high+1,tileWidth-2,high-3};
                    if(r.x+r.w<=view.x || r.x>=view.x+view.w)continue;
                    const auto& item=m_.nodes[i];
                    if(clipped){
                        clipped->fill(r,t.panel);clipped->outline(r,t.border);
                        const int second=tileSecond(s);
                        clipped->label({r.x+5,r.y+1,r.w-8,r.h-second},item.name,t.text,Align::Left,std::max(1,fitScale({0,0,r.w-8,r.h-second},item.name,t.textScale)));
                        // The second line is smaller, so that the tile stays narrow.
                        clipped->label({r.x+5,r.y+r.h-second,r.w-8,second-1},item.state,color(t,item.role),Align::Left,tileSecondScale(s));
                    }
                    if(hits){const Rect seen=intersect(view,r);if(seen.w>0 && seen.h>0)hits->add(seen,item.action,true);}
                }
                // How far along the roster is: a thin rail under it, only when there is more than one grid.
                if(p && rosterLimit(s)){
                    const Rect rail{view.x,view.y+view.h+1,view.w,3};
                    const int thumb=std::max(12,view.w/pages(s));
                    p->fill(rail,t.panel);p->fill({rail.x+scroll*(rail.w-thumb)/rosterLimit(s),rail.y,thumb,rail.h},t.accentHigh);
                }
            }
          }
            const auto& phone=controls_.rows[1];
            label({b.x,b.y,b.w,24},"BRIDGES",t.accentHigh);
            const bool narrow=b.w<280;                                 // Half a page on its side: the three choices take two rows, at full size.
            const int named=narrow?64:b.w/2;
            label({b.x,b.y+29,named,20},narrow?"PHONE":"PHONE BRIDGE",t.text);
            label({b.x+named,b.y+29,b.w-named,20},phone.state,color(t,phone.role),Align::Right);
            int x=b.x;for(int i=0;i<3;++i){
                const int w=narrow?(i==0?b.w-buttonWidths[1]-2:buttonWidths[1]+2):i==0?b.w/5:i==1?b.w*47/100:b.x+b.w-x;
                if(narrow && i==2)x=b.x+b.w-w+2;
                control({x,b.y+52+(narrow && i==2?buttonHeight+2:0),w-2,buttonHeight},phone.options[i].label,phone.options[i].action,phone.selected==size_t(i));x+=w;
            }
            if(controls_.accessory) {                               // A board with none to join has no place for one.
                const Rect link{b.x,b.y+(narrow?132:106),b.w,48};
                if(p){p->fill(link,t.panel);p->outline(link,t.border);}
                label({link.x+5,link.y,link.w-10,25},controls_.accessoryLabel,t.text);
                label({link.x+5,link.y+25,link.w-10,22},m_.accessoryState,t.muted);
                if(hits)hits->add(link,controls_.accessory,true);
            }
            if(controls_.accept && !m_.bridges)control(acceptBounds(s),controls_.acceptLabel,controls_.accept);
        }
    }
    // The table: the page's switches in one strip, each its caption over what it is set to; the columns'
    // headings; then a row to a node. Where the width does not hold every column the first stays and the rest are
    // dragged sideways under it, with a rail along the foot that says where they are.
    void renderTable(Painter* p,HitList* hits,Size s,const Theme& t) const {
        const bool large=largePage(s);
        const int small=large?2:1;
        for(size_t i=0;i<m_.controlCount;++i) {
            const auto& c=m_.controls[i];
            const Rect r=controlBounds(s,i);
            if(p) {
                p->fill(r,c.on?t.accent:t.panel);p->outline(r,c.on?t.accentHigh:t.border);
                const uint16_t ink=c.on?t.background:t.text;
                if(c.value[0]) {
                    p->label({r.x+2,r.y+3,r.w-4,7*small},c.caption,c.on?t.background:t.muted,Align::Center,std::max(1,fitScale({0,0,r.w-4,7*small},c.caption,small)));
                    const Rect value{r.x+2,r.y+5+7*small,r.w-4,r.h-7-7*small};
                    p->label(value,c.value,ink,Align::Center,std::max(1,fitScale(value,c.value,t.textScale)));
                } else p->label({r.x+2,r.y,r.w-4,r.h},c.caption,ink,Align::Center,std::max(1,fitScale({0,0,r.w-4,r.h},c.caption,t.textScale)));
            }
            if(hits && c.action)hits->add(r,c.action,true);
        }
        const Rect view=rosterViewport(s);
        const int wide=6*t.textScale,gap=tableGap(s);
        const size_t shown=m_.columnCount;const int used=tableNeed(s),sideways=acrossLimit(s),across=std::clamp(m_.across,0,sideways);
        // Shared out, so the table fills its room: what the rail beside a long roster leaves, or the last column would lose
        // the rail's width and draw its longest figures a size smaller than the rest.
        const int limit=m_.count?rosterLimit(s):0,room=view.w-(limit?6:0);
        const int spare=shown?std::max(0,room-used)/int(shown):0;
        const int first=int(m_.columns[0].chars)*wide+gap+spare;   // The first column stays where it is.
        std::optional<ClippedPainter> heads;
        if(p) {
            heads.emplace(*p,Rect{view.x+first,view.y-headingHeight(s),room-first,headingHeight(s)});
            int x=view.x;
            for(size_t j=0;j<shown;++j) {
                const int w=int(m_.columns[j].chars)*wide+gap+spare;
                Painter& on=j?static_cast<Painter&>(*heads):*p;
                on.label({x+gap/2-(j?across:0),view.y-headingHeight(s),w-gap,headingHeight(s)-1},m_.columns[j].heading,t.muted,m_.columns[j].right?Align::Right:Align::Left,small);
                x+=w;
            }
        }
        if(!m_.count){if(p)p->label({view.x,view.y,view.w,std::min(view.h,44)},m_.empty,t.muted,Align::Left,std::max(1,fitScale({0,0,view.w,44},m_.empty,t.textScale)));return;}
        const int scroll=std::clamp(int(m_.offset),0,limit),each=rowHeight(s),width=room;
        std::optional<ClippedPainter> clipped;
        std::optional<ClippedPainter> moving;                  // The columns that go sideways, kept off the first.
        if(p){clipped.emplace(*p,view);moving.emplace(*p,Rect{view.x+first,view.y,room-first,view.h});}
        for(size_t i=0;i<m_.count;++i) {
            const Rect r{view.x,view.y+int(i)*each-scroll,width,each-2};
            if(r.y+r.h<=view.y || r.y>=view.y+view.h)continue;
            const auto& item=m_.nodes[i];
            if(clipped) {
                clipped->fill(r,t.panel);
                int x=r.x,wordEnd=-1;                    // Where the word before ends, when that column starts at its left.
                for(size_t j=0;j<shown;++j) {
                    const int w=int(m_.columns[j].chars)*wide+gap+spare;
                    const char* text=j?item.cells[j-1]:item.name;
                    // The second column says what the row is, in its role's colour; the rest are figures.
                    Rect box{x+gap/2,r.y,w-gap,r.h};
                    // A figure too long for its column takes what a short word before it leaves, and keeps its size.
                    const int need=int(std::strlen(text))*wide,end=box.x+box.w;
                    if(m_.columns[j].right && need>box.w && wordEnd>=0){box.x=std::min(box.x,std::max(wordEnd+gap-2,end-need));box.w=end-box.x;}
                    wordEnd=m_.columns[j].right?-1:x+gap/2+std::min(need,w-gap);
                    if(j)box.x-=across;
                    (j?*moving:*clipped).label(box,text,j==1?color(t,item.role):t.text,m_.columns[j].right?Align::Right:Align::Left,t.textScale);
                    x+=w;
                }
            }
            if(hits){const Rect seen=intersect(view,r);if(seen.w>0 && seen.h>0)hits->add(seen,item.action,true);}
        }
        if(p && limit) {
            const int thumb=std::max(12,view.h*view.h/(int(m_.count)*each));
            const Rect rail{view.x+view.w-3,view.y,3,view.h};
            p->fill(rail,t.panel);p->fill({rail.x,rail.y+scroll*(view.h-thumb)/limit,rail.w,thumb},t.accentHigh);
        }
        if(p && sideways) {                                     // From the first column's end, which is where the moving ones begin.
            const Rect rail{view.x+first,view.y+view.h+1,room-first,3};
            const int thumb=std::max(12,rail.w*rail.w/(rail.w+sideways));
            p->fill(rail,t.panel);p->fill({rail.x+across*(rail.w-thumb)/sideways,rail.y,thumb,rail.h},t.accentHigh);
        }
    }
};
}
