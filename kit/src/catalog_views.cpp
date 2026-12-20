#include "skateboard/catalog_views.h"
#include <algorithm>
#include <cstdio>
namespace skateboard {
namespace {
bool roleValid(Role role){return static_cast<unsigned>(role)<static_cast<unsigned>(Role::Count);}
Control footer(Size s,std::size_t slot,const std::array<ControlModel,2>& items) {
    if(slot>=2)return {{},nullptr,0,Availability::Hidden};
    const auto c=chrome(s);const auto& m=items[slot];return {buttonBounds(c.footer,items.data(),2,slot,c.gap),m.label,m.action,m.state};
}
void base(Painter& p,Size s,const Theme& t,const char* title){p.fill({0,0,s.width,s.height},t.background);p.text(chrome(s).header,title,t.bright,t.textScale);}
}
bool validateLauncher(const LauncherModel& m) {
    if(!m.title || m.count>12 || (m.count && !m.items))return false;
    for(std::size_t i=0;i<m.count;++i){const auto& e=m.items[i];if(!e.id || !e.label || !e.action)return false;
        for(std::size_t j=0;j<i;++j)if(m.items[j].id==e.id)return false;}
    return true;
}
Control LauncherScreen::itemControl(Size s,std::size_t slot) const {
    if(!supported(s) || !model_.items || slot>=std::min<std::size_t>(model_.count,12))return {{},nullptr,0,Availability::Hidden};
    const auto c=chrome(s);const auto& e=model_.items[slot];
    // Three tiles across, or two on a portrait screen so longer names keep their size.
    const int columns=s.height>s.width?2:3;
    const int rows=static_cast<int>((std::min<std::size_t>(model_.count,12)+columns-1)/columns);
    return {cell(c.body,static_cast<int>(slot),columns,rows,c.gap),e.label,e.action,e.state,false,e.id};
}
Control LauncherScreen::footerControl(Size s,std::size_t slot) const {return footer(s,slot,model_.footer);}
void LauncherScreen::paint(Painter& p,Size s,const Theme& t) const {
    if(!supported(s))return;base(p,s,t,model_.title);
    if(!model_.count)p.text(chrome(s).body,"NO PAGES",t.muted,t.textScale);
    for(std::size_t i=0;i<std::min<std::size_t>(model_.count,12);++i)itemControl(s,i).paint(p,t);
    for(std::size_t i=0;i<2;++i)footerControl(s,i).paint(p,t);
}
HitList LauncherScreen::hits(Size s) const {
    HitList h;for(std::size_t i=0;i<std::min<std::size_t>(model_.count,12);++i)itemControl(s,i).addHit(h);
    for(std::size_t i=0;i<2;++i)footerControl(s,i).addHit(h);return h;
}
bool validateTask(const TaskModel& m){return m.title && m.phase && m.detail && roleValid(m.progressRole);}
TaskLayout taskLayout(Size s) {
    if(!supported(s))return {};const auto b=chrome(s).body;
    return {{b.x,b.y,b.w,b.h/4},{b.x,b.y+b.h/4,b.w,b.h/4},
        {b.x,b.y+b.h/2,b.w,std::max(8,b.h/6)},{b.x,b.y+b.h*3/4,b.w,b.h/4}};
}
Rect TaskScreen::progressBounds(Size s) const {
    const auto track=taskLayout(s).track;const uint32_t done=std::min(model_.completed,model_.total);
    return {track.x,track.y,model_.total?static_cast<int>(uint64_t(done)*track.w/model_.total):0,track.h};
}
Control TaskScreen::footerControl(Size s,std::size_t slot) const {return footer(s,slot,model_.footer);}
void TaskScreen::paint(Painter& p,Size s,const Theme& t) const {
    if(!supported(s))return;base(p,s,t,model_.title);const auto l=taskLayout(s);
    p.text(l.phase,model_.phase,t.bright,t.textScale-1+(s.width>=240?2:1));p.text(l.detail,model_.detail,t.muted,t.textScale);
    p.fill(l.track,t.panel);p.fill(progressBounds(s),color(t,model_.progressRole));p.outline(l.track,t.border);
    char percent[16];if(model_.total)std::snprintf(percent,sizeof(percent),"%u%%",static_cast<unsigned>(uint64_t(std::min(model_.completed,model_.total))*100/model_.total));
    else std::snprintf(percent,sizeof(percent),"WAITING");
    p.text(l.percentage,percent,t.text,t.textScale);for(std::size_t i=0;i<2;++i)footerControl(s,i).paint(p,t);
}
HitList TaskScreen::hits(Size s) const {HitList h;for(std::size_t i=0;i<2;++i)footerControl(s,i).addHit(h);return h;}
bool validateOperation(const OperationModel& m) {
    if(!m.title || !m.freshness || !m.detail || !m.error ||
       static_cast<unsigned>(m.phase)>static_cast<unsigned>(OperationPhase::Failed) ||
       static_cast<unsigned>(m.connection)>static_cast<unsigned>(ConnectionState::Error))return false;
    for(const auto& c:m.controls)if(c.state!=Availability::Hidden && (!c.label || !c.action))return false;
    return true;
}
OperationLayout operationLayout(Size s) {
    if(!supported(s))return {};const auto b=chrome(s).body;const int row=std::max(1,b.h/6);
    return {{b.x,b.y,b.w,row},{b.x,b.y+row,b.w,row},{b.x,b.y+row*2,b.w,row},
        {b.x,b.y+row*3,b.w,row},{b.x,b.y+row*4,b.w,row},
        {b.x+2,b.y+row*5+2,std::max(0,b.w-4),std::max(2,row-4)},
        {b.x,b.y+row*5,b.w,row}};
}
Control OperationScreen::control(Size s,std::size_t slot) const {
    if(slot>=2)return {{},nullptr,0,Availability::Hidden};const auto& m=model_.controls[slot];
    return {cell(chrome(s).footer,static_cast<int>(slot),2,1,chrome(s).gap),m.label,m.action,m.state};
}
void OperationScreen::paint(Painter& p,Size s,const Theme& t) const {
    if(!supported(s))return;base(p,s,t,model_.title);const auto l=operationLayout(s);
    static const char* phases[]={"IDLE","STARTING","RUNNING","STOPPING","FAILED"};
    static const char* connections[]={"UNKNOWN","CONNECTING","CONNECTED","DISCONNECTED","ERROR"};
    p.panel(l.phase,t);p.text(l.phase,phases[static_cast<unsigned>(model_.phase)],t.bright,t.textScale);
    p.label({l.connection.x+8,l.connection.y,l.connection.w/3-8,l.connection.h},"LINK",t.muted,Align::Left,t.textScale);p.label({l.connection.x+l.connection.w/3,l.connection.y,l.connection.w*2/3,l.connection.h},connections[static_cast<unsigned>(model_.connection)],t.text,Align::Left,t.textScale);
    p.label({l.freshness.x+8,l.freshness.y,l.freshness.w/3-8,l.freshness.h},"DATA",t.muted,Align::Left,t.textScale);p.label({l.freshness.x+l.freshness.w/3,l.freshness.y,l.freshness.w*2/3,l.freshness.h},model_.freshness,t.text,Align::Left,t.textScale);
    p.text(l.detail,model_.detail,t.text,t.textScale);
    if(model_.phase==OperationPhase::Failed && model_.error[0]){p.panel(l.error,t);p.text(l.error,model_.error,t.danger,t.textScale);}
    else p.text(l.error,"",t.muted,t.textScale);
    p.fill(l.track,t.panel);p.outline(l.track,t.border);
    if(model_.total) {
        const uint32_t done=std::min(model_.completed,model_.total);
        const int width=static_cast<int>(uint64_t(done)*l.track.w/model_.total);
        p.fill({l.track.x,l.track.y,width,l.track.h},t.accent);
    }
    char percent[16];if(model_.total)std::snprintf(percent,sizeof(percent),"%u%%",static_cast<unsigned>(uint64_t(std::min(model_.completed,model_.total))*100/model_.total));
    else std::snprintf(percent,sizeof(percent),"WAITING");
    p.text(l.percentage,percent,t.text,t.textScale);
    for(std::size_t i=0;i<2;++i)control(s,i).paint(p,t);
}
HitList OperationScreen::hits(Size s) const {HitList h;for(std::size_t i=0;i<2;++i)control(s,i).addHit(h);return h;}
bool validateDiagnostics(const DiagnosticsModel& m) {
    if(!m.title || m.count>6 || (m.count && !m.facts))return false;
    for(std::size_t i=0;i<m.count;++i)if(!m.facts[i].label || !m.facts[i].value || !roleValid(m.facts[i].valueRole))return false;return true;
}
Rect DiagnosticsScreen::factBounds(Size s,std::size_t slot) const {
    if(!model_.facts || slot>=std::min<std::size_t>(model_.count,6))return {};
    const auto c=chrome(s);return cell(c.body,static_cast<int>(slot),1,static_cast<int>(std::min<std::size_t>(model_.count,6)),0);
}
Control DiagnosticsScreen::footerControl(Size s,std::size_t slot) const {return footer(s,slot,model_.footer);}
void DiagnosticsScreen::paint(Painter& p,Size s,const Theme& t) const {
    if(!supported(s))return;base(p,s,t,model_.title);
    if(!model_.count)p.text(chrome(s).body,"NO FACTS",t.muted,t.textScale);
    for(std::size_t i=0;i<std::min<std::size_t>(model_.count,6) && model_.facts;++i) {
        const auto r=factBounds(s,i);p.panel(r,t);const int split=r.w*2/5;
        p.label({r.x+8,r.y,split-10,r.h},model_.facts[i].label,t.muted,Align::Left,t.textScale);
        p.label({r.x+split,r.y,r.w-split-8,r.h},model_.facts[i].value,color(t,model_.facts[i].valueRole),Align::Left,t.textScale);
    }
    for(std::size_t i=0;i<2;++i)footerControl(s,i).paint(p,t);
}
HitList DiagnosticsScreen::hits(Size s) const {HitList h;for(std::size_t i=0;i<2;++i)footerControl(s,i).addHit(h);return h;}
bool validateSpatial(const SpatialModel& m) {
    if(!m.title || m.count>16 || (m.count && !m.points) || m.maximumX<=m.minimumX || m.maximumY<=m.minimumY)return false;
    for(std::size_t i=0;i<m.count;++i){const auto& point=m.points[i];if(!point.id || !point.label || !point.action || !roleValid(point.role))return false;
        for(std::size_t j=0;j<i;++j)if(m.points[j].id==point.id)return false;}
    return true;
}
Rect SpatialScreen::plotBounds(Size s) const {
    if(!supported(s))return {};const auto b=chrome(s).body;const int side=std::min(b.w,b.h);return {b.x+(b.w-side)/2,b.y+(b.h-side)/2,side,side};
}
Control SpatialScreen::pointControl(Size s,std::size_t slot) const {
    if(!supported(s) || !model_.points || slot>=std::min<std::size_t>(model_.count,16) || model_.maximumX<=model_.minimumX || model_.maximumY<=model_.minimumY)
        return {{},nullptr,0,Availability::Hidden};
    const auto& e=model_.points[slot];const auto plot=plotBounds(s);
    if(e.x<model_.minimumX || e.x>model_.maximumX || e.y<model_.minimumY || e.y>model_.maximumY)return {{},nullptr,0,Availability::Hidden};
    const int x=plot.x+static_cast<int>((int64_t(e.x)-model_.minimumX)*(plot.w-1)/(int64_t(model_.maximumX)-model_.minimumX));
    const int y=plot.y+plot.h-1-static_cast<int>((int64_t(e.y)-model_.minimumY)*(plot.h-1)/(int64_t(model_.maximumY)-model_.minimumY));
    const int side=s.width>=240 && s.height>=240?44:20;
    return {intersect({x-side/2,y-side/2,side,side},plot),e.label,e.action,e.state,e.id==model_.selected,e.id};
}
Control SpatialScreen::footerControl(Size s,std::size_t slot) const {return footer(s,slot,model_.footer);}
void SpatialScreen::paint(Painter& p,Size s,const Theme& t) const {
    if(!supported(s))return;base(p,s,t,model_.title);const auto plot=plotBounds(s);p.panel(plot,t);
    p.outline({plot.x+plot.w/4,plot.y+plot.h/4,plot.w/2,plot.h/2},t.border);
    p.fill({plot.x+plot.w/2,plot.y,1,plot.h},t.border);p.fill({plot.x,plot.y+plot.h/2,plot.w,1},t.border);
    for(std::size_t i=0;i<std::min<std::size_t>(model_.count,16) && model_.points;++i) {
        const auto c=pointControl(s,i);if(c.state==Availability::Hidden)continue;c.paint(p,t);
        if(c.state==Availability::Available)p.fill({c.rect.x+2,c.rect.y+2,std::max(0,c.rect.w-4),3},color(t,model_.points[i].role));
    }
    for(std::size_t i=0;i<2;++i)footerControl(s,i).paint(p,t);
}
HitList SpatialScreen::hits(Size s) const {
    HitList h;for(std::size_t i=0;i<std::min<std::size_t>(model_.count,16);++i)pointControl(s,i).addHit(h);
    for(std::size_t i=0;i<2;++i)footerControl(s,i).addHit(h);return h;
}
bool validateDenseSpatial(const DenseSpatialModel& m){
    if(!m.title||m.count>48||(m.count&&!m.contacts)||m.first>m.count)return false;
    for(std::size_t i=0;i<m.count;++i){const auto& c=m.contacts[i];if(!c.id||!c.label||static_cast<unsigned>(c.state)>static_cast<unsigned>(Availability::Hidden))return false;for(std::size_t j=0;j<i;++j)if(m.contacts[j].id==c.id)return false;}return true;
}
Control DenseSpatialScreen::contactControl(Size s,std::size_t slot) const {
    if(!supported(s)||slot>=6||model_.first+slot>=model_.count)return {{},nullptr,0,Availability::Hidden};
    const auto& item=model_.contacts[model_.first+slot];const auto b=chrome(s).body;const Rect area{b.x,b.y,b.w,std::max(0,b.h-chrome(s).footer.h)};
    const std::size_t visible=std::min<std::size_t>(6,model_.count-model_.first);
    return {cell(area,static_cast<int>(slot),1,static_cast<int>(visible),chrome(s).gap),item.label,item.id,item.state,item.id==model_.selected,item.id};
}
Control DenseSpatialScreen::pagerControl(Size s,std::size_t slot) const {if(slot>=2)return {{},nullptr,0,Availability::Hidden};auto c=chrome(s);const auto& item=model_.pager[slot];return {cell(c.footer,static_cast<int>(slot),2,1,c.gap),item.label,item.action,slot==0&&model_.first==0?Availability::Disabled:slot==1&&model_.first+6>=model_.count?Availability::Disabled:item.state};}
void DenseSpatialScreen::paint(Painter& p,Size s,const Theme& t) const {if(!supported(s))return;base(p,s,t,model_.title);if(!model_.count)p.text(chrome(s).body,model_.stale?"NO CONTACTS / STALE":"NO CONTACTS",t.muted,t.textScale);for(std::size_t i=0;i<6;++i){auto c=contactControl(s,i);if(c.state!=Availability::Hidden)c.paint(p,t);if(model_.first+i<model_.count&&!model_.contacts[model_.first+i].fresh)p.text({c.rect.x+c.rect.w-44,c.rect.y,44,c.rect.h},"OLD",t.warning,t.textScale);}for(std::size_t i=0;i<2;++i)pagerControl(s,i).paint(p,t);}
HitList DenseSpatialScreen::hits(Size s) const {HitList h;for(std::size_t i=0;i<6;++i)contactControl(s,i).addHit(h);for(std::size_t i=0;i<2;++i)pagerControl(s,i).addHit(h);return h;}
bool validateFileBrowser(const FileBrowserModel& m) {
    if(!m.title || !m.path || m.count>6 || (m.count && !m.entries))return false;
    for(std::size_t i=0;i<m.count;++i) {
        const auto& e=m.entries[i];if(!e.id || !e.label || !e.action)return false;
        for(std::size_t j=0;j<i;++j)if(m.entries[j].id==e.id)return false;
    }
    return true;
}
Rect FileBrowserScreen::pathBounds(Size s) const {
    if(!supported(s))return {};const auto b=chrome(s).body;const int h=std::min(b.h,std::max(18,b.h/7));return {b.x,b.y,b.w,h};
}
Control FileBrowserScreen::entryControl(Size s,std::size_t slot) const {
    if(!supported(s) || !model_.entries || slot>=std::min<std::size_t>(model_.count,6))return {{},nullptr,0,Availability::Hidden};
    const auto b=chrome(s).body;const auto path=pathBounds(s);const int y=path.y+path.h+chrome(s).gap;
    const Rect rows{b.x,y,b.w,std::max(0,b.y+b.h-y)};const auto& e=model_.entries[slot];
    return {cell(rows,static_cast<int>(slot),1,static_cast<int>(std::max<std::size_t>(1,model_.count)),chrome(s).gap),e.label,e.action,e.state,e.id==model_.selected,e.id};
}
Control FileBrowserScreen::footerControl(Size s,std::size_t slot) const {return footer(s,slot,model_.footer);}
void FileBrowserScreen::paint(Painter& p,Size s,const Theme& t) const {
    if(!supported(s))return;base(p,s,t,model_.title);const auto path=pathBounds(s);p.panel(path,t);p.text(path,model_.path,t.bright,t.textScale);
    if(!model_.count)p.text(chrome(s).body,"EMPTY",t.muted,t.textScale);
    for(std::size_t i=0;i<std::min<std::size_t>(model_.count,6);++i)entryControl(s,i).paint(p,t);
    for(std::size_t i=0;i<2;++i)footerControl(s,i).paint(p,t);
}
HitList FileBrowserScreen::hits(Size s) const {
    HitList h;for(std::size_t i=0;i<std::min<std::size_t>(model_.count,6);++i)entryControl(s,i).addHit(h);
    for(std::size_t i=0;i<2;++i)footerControl(s,i).addHit(h);return h;
}
bool validateViewport(const ViewportModel& m) {
    if(!m.title || m.count>12 || (m.count && !m.features) || m.width<=0 || m.height<=0 ||
        int64_t(m.x)+m.width>INT32_MAX || int64_t(m.y)+m.height>INT32_MAX)return false;
    for(std::size_t i=0;i<m.count;++i) {
        const auto& f=m.features[i];if(!f.id || !f.label || !f.action || f.width<=0 || f.height<=0 || !roleValid(f.role) ||
            int64_t(f.x)+f.width>INT32_MAX || int64_t(f.y)+f.height>INT32_MAX)return false;
        for(std::size_t j=0;j<i;++j)if(m.features[j].id==f.id)return false;
    }
    return true;
}
Rect ViewportScreen::plotBounds(Size s) const {return supported(s)?chrome(s).body:Rect{};}
Control ViewportScreen::featureControl(Size s,std::size_t slot) const {
    if(!supported(s) || !model_.features || slot>=std::min<std::size_t>(model_.count,12) || model_.width<=0 || model_.height<=0)
        return {{},nullptr,0,Availability::Hidden};
    const auto& f=model_.features[slot];const auto plot=plotBounds(s);
    const int64_t left=std::max<int64_t>(model_.x,f.x),top=std::max<int64_t>(model_.y,f.y);
    const int64_t right=std::min<int64_t>(int64_t(model_.x)+model_.width,int64_t(f.x)+f.width);
    const int64_t bottom=std::min<int64_t>(int64_t(model_.y)+model_.height,int64_t(f.y)+f.height);
    if(right<=left || bottom<=top)return {{},nullptr,0,Availability::Hidden};
    const auto floorMap=[](int64_t delta,int extent,int pixels){return delta*pixels/extent;};
    const auto ceilMap=[](int64_t delta,int extent,int pixels){return (delta*pixels+extent-1)/extent;};
    const int x0=plot.x+static_cast<int>(floorMap(left-model_.x,model_.width,plot.w));
    const int y0=plot.y+static_cast<int>(floorMap(top-model_.y,model_.height,plot.h));
    const int x1=plot.x+static_cast<int>(ceilMap(right-model_.x,model_.width,plot.w));
    const int y1=plot.y+static_cast<int>(ceilMap(bottom-model_.y,model_.height,plot.h));
    const auto clipped=intersect({x0,y0,std::max(1,x1-x0),std::max(1,y1-y0)},plot);
    if(clipped.w<=0 || clipped.h<=0)return {{},nullptr,0,Availability::Hidden};
    return {clipped,f.label,f.action,f.state,f.id==model_.selected,f.id};
}
Control ViewportScreen::footerControl(Size s,std::size_t slot) const {return footer(s,slot,model_.footer);}
void ViewportScreen::paint(Painter& p,Size s,const Theme& t) const {
    if(!supported(s))return;base(p,s,t,model_.title);const auto plot=plotBounds(s);p.panel(plot,t);
    for(int i=1;i<4;++i) {
        const int x=plot.x+plot.w*i/4,y=plot.y+plot.h*i/4;
        p.fill({x,plot.y,1,plot.h},t.border);p.fill({plot.x,y,plot.w,1},t.border);
    }
    for(std::size_t i=0;i<std::min<std::size_t>(model_.count,12) && model_.features;++i) {
        const auto c=featureControl(s,i);if(c.state==Availability::Hidden)continue;c.paint(p,t);
        if(c.state==Availability::Available)p.fill({c.rect.x+2,c.rect.y+2,std::min(5,std::max(0,c.rect.w-4)),std::max(0,c.rect.h-4)},color(t,model_.features[i].role));
    }
    for(std::size_t i=0;i<2;++i)footerControl(s,i).paint(p,t);
}
HitList ViewportScreen::hits(Size s) const {
    HitList h;for(std::size_t i=0;i<std::min<std::size_t>(model_.count,12);++i)featureControl(s,i).addHit(h);
    for(std::size_t i=0;i<2;++i)footerControl(s,i).addHit(h);return h;
}
}
