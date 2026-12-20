#pragma once
#include "skateboard/connections.h"
#include "skateboard/catalog_views.h"
#include "skateboard/slick.h"
#include <algorithm>
#include <cstdio>
#include <optional>

namespace skateboard {
// A roster laid out as a grid of tiles, twelve to a screen, and a scrolling detail view, sharing a
// frame. A roster longer than the grid holds goes on in more grids to the right, reached by
// dragging sideways; `offset` is how far it has been dragged, in pixels. The product supplies
// identities, text and actions; both paint and input use the same layout.
struct FleetRow {char name[20]{},state[36]{};Role role=Role::Muted;Action action=0;};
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
};

class FleetScreen final : public Screen {
public:
    FleetScreen(const FleetModel& fleet,const ConnectionsModel& controls):m_(fleet),controls_(controls){}
    static constexpr int railHeight=6,widestTile=100;
    // Tiles in one grid: as many across as are 100 pixels wide or more (three on a tall screen,
    // two beside the bridges on a wide one), and as many rows as fit; twelve either way.
    int columns(Size s) const {return std::max(2,listArea(s).w/widestTile);}
    static int tileHeight(Size s) {return s.width>s.height?30:36;}
    int rows(Size s) const {
        const Rect a=listArea(s);
        const int filled=int((m_.count+size_t(columns(s))-1)/size_t(columns(s)));
        const int fit=std::max(1,(a.h-rosterStart-railHeight)/tileHeight(s));
        return std::max(1,std::min(fit,std::max(1,filled)));
    }
    int capacity(Size s) const {
        const Rect a=listArea(s);
        return columns(s)*std::max(1,(a.h-rosterStart-railHeight)/tileHeight(s));
    }
    int pages(Size s) const {return std::max(1,int((m_.count+size_t(capacity(s))-1)/size_t(capacity(s))));}
    // Where the roster's tiles are, and how far it can be dragged sideways.
    Rect rosterViewport(Size s) const {const Rect a=listArea(s);return {a.x,a.y+rosterStart,a.w,rows(s)*tileHeight(s)};}
    int rosterLimit(Size s) const {return (pages(s)-1)*listArea(s).w;}
    Rect detailViewport(Size s) const {return body(s);}
    int detailHeight(Size s) const {
        const int cols=factColumns(s);
        return int((m_.factCount+cols-1)/cols)*factHeight(s)+tableHeading+int(std::max<size_t>(1,m_.channelCount))*channelHeight;
    }
    int detailLimit(Size s) const {return m_.live?std::max(0,detailHeight(s)-body(s).h):0;}
    Rect acceptBounds(Size s) const {
        const Rect a=listArea(s);
        return {a.x,a.y+a.h+4,a.w,buttonHeight};
    }
    void paint(Painter& p,Size s,const Theme& t) const override {render(&p,nullptr,s,t);}
    HitList hits(Size s) const override {HitList h;render(nullptr,&h,s,slick);return h;}
private:
    const FleetModel& m_;const ConnectionsModel& controls_;
    static Rect body(Size s){const int top=chrome(s).header.h+4;return {4,top,s.width-8,s.height-top-4};}
    Rect listArea(Size s) const {
        auto r=body(s);
        if(s.width>s.height){r.w=(r.w-sectionGap)/2;}
        else r.h-=bridgeHeight+stackGap;
        if(controls_.accept)r.h-=buttonHeight+4;
        return r;
    }
    static constexpr int nodeButtonWidth=58,nodeButtonHeight=32,rosterStart=nodeButtonHeight+2;   // Lower than a button, so that twelve nodes show at once.
    static constexpr int bridgeHeight=154,sectionGap=24,stackGap=12;   // Side by side; one above the other.
    Rect other(Size s) const {
        auto r=body(s);
        if(s.width>s.height){r.w=(r.w-sectionGap)/2;r.x+=r.w+sectionGap;}
        else {
            const int end=rosterStart+rows(s)*tileHeight(s)+(pages(s)>1?railHeight:0);
            r.y+=controls_.accept?r.h-bridgeHeight:std::min(end+stackGap,r.h-bridgeHeight);
            r.h=bridgeHeight;
        }
        return r;
    }
    static constexpr int tableHeading=38,channelHeight=21;
    static int factColumns(Size s){return s.width>s.height?4:3;}
    static int factHeight(Size s){return s.width>s.height?30:34;}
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
            p.label({r.x+3,r.y+2,r.w-6,7},m_.facts[i].label,theme.muted,Align::Left,1);
            p.label({r.x+3,r.y+11,r.w-6,r.h-12},m_.facts[i].value,theme.bright,Align::Left,theme.textScale);
        }
        top+=int((m_.factCount+cols-1)/cols)*height;
        p.label({view.x,top,width,20},"SCAN TOTALS",theme.accentHigh,Align::Left,theme.textScale);
        const char* headings[]={"CH","TRIES","EMPTY","APs"};
        for(int j=0;j<4;++j)p.label(cell({view.x,top+20,width,18},j,4,1,2),headings[j],theme.muted,Align::Right,theme.textScale);
        top+=tableHeading;
        if(!m_.channelCount)p.label({view.x,top,width,channelHeight},m_.channelState,theme.muted,Align::Left,theme.textScale);
        for(size_t i=0;i<m_.channelCount;++i){
            Rect r{view.x,top+int(i)*channelHeight,width,channelHeight-1};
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
        const Rect a=listArea(s),b=other(s);
        const size_t total=m_.detail?m_.channelCount:m_.count;
        if(m_.detail){
            if(p)paintDetail(*p,s,t);
            return;
        }else{
            label({a.x,a.y,a.w-nodeButtonWidth-4,nodeButtonHeight},"NODES",t.accentHigh);
            if(hits && m_.diagnostics)hits->add({a.x,a.y,a.w-nodeButtonWidth-4,nodeButtonHeight},m_.diagnostics,true);
            control({a.x+a.w-nodeButtonWidth,a.y,nodeButtonWidth,nodeButtonHeight},controls_.rows[0].enabled?"ON":"OFF",controls_.rows[0].toggle,true);
            if(!total)label({a.x,a.y+rosterStart,a.w,44},controls_.rows[0].state,t.muted);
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
                        clipped->label({r.x+5,r.y+1,r.w-8,r.h-11},item.name,t.text,Align::Left,std::max(1,fitScale({0,0,r.w-8,r.h-11},item.name,t.textScale)));
                        // The second line is smaller, so that the tile stays narrow.
                        clipped->label({r.x+5,r.y+r.h-11,r.w-8,10},item.state,color(t,item.role),Align::Left,1);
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
            const Rect link{b.x,b.y+(narrow?132:106),b.w,48};
            if(p){p->fill(link,t.panel);p->outline(link,t.border);}
            label({link.x+5,link.y,link.w-10,25},controls_.accessoryLabel,t.text);
            label({link.x+5,link.y+25,link.w-10,22},m_.accessoryState,t.muted);
            if(hits)hits->add(link,controls_.accessory,true);
            if(controls_.accept)control(acceptBounds(s),controls_.acceptLabel,controls_.accept);
        }
    }
};
}
