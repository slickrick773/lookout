#pragma once
#include "skateboard/frame.h"
#include "skateboard/presentation.h"
#include <cstring>
namespace skateboard {
struct ConnectionModel {
    const char* label="";const char* state="";bool enabled=false;
    Role role=Role::Muted;Action toggle=0;bool focused=false;
    std::array<ControlModel,3> options{{{"",0},{"",0},{"",0}}};
    std::size_t selected=0;
};
struct ConnectionsModel {
    std::array<ConnectionModel,2> rows{};
    const char* acceptLabel="ACCEPT LOSS";Action accept=0;
    const char* choiceLabel=nullptr;const char* choiceValue=nullptr;Action choose=0;
    const char* accessoryLabel=nullptr;Action accessory=0;
};
// Two connection controls with full-size state text. The product supplies all
// observed state and decides whether accepting a loss is meaningful.
class ConnectionsScreen final : public Screen {
public:
    explicit ConnectionsScreen(const ConnectionsModel& model):model_(model){}
    Rect row(Size size,std::size_t i) const {
        const auto c=chrome(size);
        const int height=model_.choose || hasOptions(0) || hasOptions(1)?56:76;
        const int offset=i==0?0:(hasOptions(0)?90:height)+6;
        return {c.gap,c.header.h+c.gap+offset,size.width-2*c.gap,hasOptions(i)?90:height};
    }
    Rect optionBounds(Size size,std::size_t rowIndex,std::size_t option) const {
        const auto r=row(size,rowIndex);
        const auto& options=model_.rows[rowIndex].options;
        int units=0, prior=0;
        for(std::size_t i=0;i<options.size();++i) {
            const int weight=1+static_cast<int>(std::strlen(options[i].label));
            if(i<option)prior+=weight;
            units+=weight;
        }
        const int width=r.w-28; // Side padding and two gaps.
        const int start=width*prior/units;
        const int end=width*(prior+1+static_cast<int>(std::strlen(options[option].label)))/units;
        return {r.x+8+start+6*static_cast<int>(option),r.y+r.h-42,end-start,buttonHeight};
    }
    Rect choiceBounds(Size size) const {const auto r=row(size,1);return {r.x,r.y+r.h+6,r.w,44};}
    Rect accessoryBounds(Size size) const {
        const auto r=choiceBounds(size);
        return action(size,r,0);
    }
    Rect acceptBounds(Size size) const {
        const auto r=choiceBounds(size);
        return action(size,r,1);
    }
    void paint(Painter& p,Size size,const Theme& t) const override {
        p.fill({0,0,size.width,size.height},t.background);
        for(std::size_t i=0;i<2;++i){const auto r=row(size,i);const auto& m=model_.rows[i];
            p.fill(r,t.panel);p.outline(r,m.focused?t.accentHigh:t.border);
            if(hasOptions(i)) {
                p.label({r.x+8,r.y+3,r.w-16,20},m.label,t.text,Align::Left,t.textScale);
                p.label({r.x+8,r.y+24,r.w-16,20},m.state,color(t,m.role),Align::Left,t.textScale);
                for(std::size_t option=0;option<m.options.size();++option) {
                    const auto& c=m.options[option];
                    Control{optionBounds(size,i,option),c.label,c.action,c.state,option==m.selected}.paint(p,t);
                }
                continue;
            }
            const int line=r.h==56?22:32;
            p.label({r.x+8,r.y+4,r.w-76,line},m.label,t.text,Align::Left,t.textScale);
            p.label({r.x+r.w-64,r.y+4,56,line},m.enabled?"ON":"OFF",color(t,m.role),Align::Right,t.textScale);
            p.label({r.x+8,r.y+line+6,r.w-16,line},m.state,color(t,m.role),Align::Left,t.textScale);
        }
        if(model_.choose) {
            const auto r=choiceBounds(size);
            p.fill(r,t.panel);p.outline(r,t.border);
            p.label({r.x+8,r.y,r.w/2-8,r.h},model_.choiceLabel,t.text,Align::Left,t.textScale);
            p.label({r.x+r.w/2,r.y,r.w/2-8,r.h},model_.choiceValue,t.accentHigh,Align::Right,t.textScale);
        }
        if(model_.accessory)Control{accessoryBounds(size),model_.accessoryLabel,model_.accessory}.paint(p,t);
        if(model_.accept)Control{acceptBounds(size),model_.acceptLabel,model_.accept}.paint(p,t);
    }
    HitList hits(Size size) const override {
        HitList h;
        for(std::size_t i=0;i<model_.rows.size();++i) {
            const auto& m=model_.rows[i];
            if(hasOptions(i)) {
                for(std::size_t option=0;option<m.options.size();++option) {
                    const auto& c=m.options[option];
                    Control{optionBounds(size,i,option),c.label,c.action,c.state}.addHit(h);
                }
            } else if(m.toggle)h.add(row(size,i),m.toggle,true);
        }
        if(model_.choose)h.add(choiceBounds(size),model_.choose,true);
        if(model_.accessory)h.add(accessoryBounds(size),model_.accessory,true);
        if(model_.accept)h.add(acceptBounds(size),model_.accept,true);return h;
    }
private:
    Rect action(Size,Rect r,std::size_t slot) const {
        const auto shown=[](const char* label,Action does){return ControlModel{label,does,does?Availability::Available:Availability::Hidden};};
        const ControlModel both[]={shown(model_.accessoryLabel,model_.accessory),shown(model_.acceptLabel,model_.accept)};
        return buttonBounds({r.x,r.y+(model_.choose?r.h+6:0),r.w,buttonHeight},both,2,slot,6);
    }
    bool hasOptions(std::size_t i) const {return model_.rows[i].options[0].action!=0;}
    const ConnectionsModel& model_;
};
}
