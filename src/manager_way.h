#pragma once
// The way driven over a map (manager_map.h), for a page that gives it a room (drive_way.h). FOLLOW keeps the
// newest place in the middle at one zoom; without it the whole way is shown at whatever zoom holds it.
#include "drive_route.h"
#include "drive_way.h"
#include "manager_map.h"
#include "skateboard/slick.h"
namespace lookout::manager {
class Way final : public DriveWay {
public:
    enum : skateboard::Action {Follow=0xFFFFFFA1u};            // A number no page of LookoutApp's uses.
    explicit Way(bool button=true):button_(button) {map_.over(true);}   // The scale and the credit over the map: it has the whole room.
    void from(const drives::Route* route,Squares* maps) {route_=route;maps_=maps;stale_=true;}
    // A line for under the words when no map holds the place: what the card does hold. Kept by whoever gives it.
    void holding(const char* line) {holding_=line;}
    void changed() {stale_=true;}                              // The way has a new place.
    void follow(bool on) {if(on!=following_){following_=on;stale_=true;}}
    bool following() const {return following_;}
    bool mapped() const {return map_.mapped();}
    void room(skateboard::Rect room,int textScale) override {
        if(room.x==room_.x && room.y==room_.y && room.w==room_.w && room.h==room_.h && textScale==scale_)return;
        room_=room;scale_=textScale;stale_=true;
    }
    // Whose map it is is said under the scale for `creditMs` from when the map is first seen after a
    // start, and from then on the board's ABOUT page says it.
    static constexpr uint32_t creditMs=6000;               // Five seconds and the tick it is counted by.
    bool moved(uint32_t nowMs) override {
        if(credit_==Waiting && painted_){credit_=Showing;creditAt_=nowMs;}
        else if(credit_==Showing && nowMs-creditAt_>=creditMs){credit_=Said;map_.credited(false);stale_=true;}
        if(!stale_)return false;
        stale_=false;
        if(route_ && room_.w>0 && room_.h>0)map_.place(room_,scale_,*route_,maps_,following_?MapTrail::View::Following:MapTrail::View::Whole);
        // The way has come onto somebody else's map: that is said under the scale too, as the first was.
        if(map_.mapped() && credit_==Said && std::strcmp(map_.credit(),creditSaid_)){credit_=Waiting;map_.credited(true);}
        if(map_.mapped())std::snprintf(creditSaid_,sizeof creditSaid_,"%s",map_.credit());
        return true;
    }
    void paint(skateboard::Painter& p,const skateboard::Theme& t) const override {
        if(room_.w<=0 || room_.h<=0)return;
        if(map_.mapped()){map_.paint(p,t);painted_=true;}
        else {
            // No map, and why, in plain words: the way is not drawn without one.
            p.fill(room_,t.background);
            // Clear of the column the page lays down the way's left side.
            const int high=9*scale_,middle=room_.y+room_.h/2,column=std::min(room_.w/3,overColumn(scale_)+12);
            const skateboard::Rect clear{room_.x+column,middle-high,room_.w-column-8,high};
            p.text(clear,why(map_.miss()),t.muted,scale_);
            if(holding_ && holding_[0] && map_.miss()!=MapTrail::Miss::NoMaps)p.text({clear.x,middle+2,clear.w,high},holding_,t.muted,std::max(1,scale_-1));
        }
        if(button_)p.button(follow(),"FOLLOW",overTheme(t),following_);
    }
    void addHits(skateboard::HitList& hits) const override {if(button_ && room_.h>0)hits.add(follow(),Follow);}
    bool act(skateboard::Action action) override {
        if(!button_ || action!=Follow)return false;
        following_=!following_;stale_=true;
        return true;
    }
    static const char* why(MapTrail::Miss miss) {
        switch(miss) {
        case MapTrail::Miss::NoMaps: return "NO MAP ON THE CARD";
        case MapTrail::Miss::NotCovered: return "NO MAP PACK COVERS THIS PLACE";
        case MapTrail::Miss::TooWide: return "THE WAY IS WIDER THAN THE MAP: FOLLOW";
        case MapTrail::Miss::NoSquares: return "NO MAP SQUARES HERE";
        default: return "NO PLACE HEARD YET";
        }
    }
private:
    skateboard::Rect follow() const {return {room_.x+6,room_.y+overDrop(room_)+6,overColumn(scale_),overHigh(scale_)};}
    enum Credit : uint8_t {Waiting,Showing,Said};
    Credit credit_=Waiting;uint32_t creditAt_=0;mutable bool painted_=false;char creditSaid_[40]{};const char* holding_=nullptr;
    const drives::Route* route_=nullptr;Squares* maps_=nullptr;MapTrail map_;
    skateboard::Rect room_{};int scale_=1;bool button_,following_=false,stale_=false;
};
}
