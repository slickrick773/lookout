#pragma once
// The way driven over a map (manager_map.h), for a page that gives it a room (drive_way.h). FOLLOW keeps the
// newest place in the middle at one zoom; without it the whole way is shown at whatever zoom holds it,
// and on a small screen, once none does, the newest place is followed.
// With the page's own three buttons (hands(), drive_way.h) it opens following, and a finished drive whole. Closer and
// wider keep the newest place in the middle while it is followed; a drag, or either of them on the whole drive, leaves
// the map round a place of its own until the third button goes back.
#include "drive_route.h"
#include "drive_way.h"
#include "drone_map.h"
#include "manager_map.h"
#include "skateboard/slick.h"
namespace lookout::manager {
class Way final : public DriveWay {
public:
    enum : skateboard::Action {Follow=OverBack};
    explicit Way(bool button=true):button_(button) {map_.over(true);}   // The scale and the credit over the map: it has the whole room.
    void from(const drives::Route* route,Squares* maps) {route_=route;maps_=maps;stale_=true;}
    // Cameras other people have mapped, marked under the way. Null: none.
    void cameras(MappedCameras* list) {cameras_=list;map_.cameras(list);stale_=true;}
    // What stands at the newest place: an arrow, a dot, or a finished drive's flag (manager_map.h).
    // Given to the map with the next placing (moved()), never in the middle of a drawing.
    void end(MapTrail::End what,unsigned way=0) {if(what==end_ && (what!=MapTrail::End::Arrow || way==endWay_))return;
        if(hands_ && (what==MapTrail::End::Flag)!=(end_==MapTrail::End::Flag))home(what!=MapTrail::End::Flag);   // A drive is over, or the next one goes.
        end_=what;endWay_=way;stale_=true;
    }
    // A line for under the words when no map holds the place: what the card does hold. Kept by whoever gives it.
    void holding(const char* line) {holding_=line;}
    void drones(const DroneFacts* facts) override {droneFacts_=facts;}
    void changed() {stale_=true;}                              // The way has a new place.
    void follow(bool on) {if(on!=following_ || free_ || zoom_)home(on);}
    bool following() const {return following_;}
    bool mapped() const {return map_.mapped();}
    const MapTrail& map() const {return map_;}
    void room(skateboard::Rect room,int textScale) override {
        if(room.x==room_.x && room.y==room_.y && room.w==room_.w && room.h==room_.h && textScale==scale_)return;
        room_=room;scale_=textScale;stale_=true;
    }
    void clear(const skateboard::Rect* parts,std::size_t count) override {
        count=std::min(count,parts_.size());
        bool same=count==partCount_;
        for(std::size_t i=0;same && i<count;++i)same=parts[i].x==parts_[i].x && parts[i].y==parts_[i].y && parts[i].w==parts_[i].w && parts[i].h==parts_[i].h;
        if(same)return;
        partCount_=count;std::copy(parts,parts+count,parts_.begin());map_.clearParts(parts,count);stale_=true;
    }
    // Whose map it is is said under the scale for `creditMs` from when the map is first seen after a
    // start, and from then on the board's ABOUT page says it.
    void rest() override {resting_=stale_=true;}
    static constexpr uint32_t creditMs=MapTrail::creditMs;
    bool moved(uint32_t nowMs) override {
        if(credit_==Waiting && painted_){credit_=Showing;creditAt_=nowMs;}
        else if(credit_==Showing && nowMs-creditAt_>=creditMs){credit_=Said;map_.credited(false);stale_=true;}
        if(cameras_ && cameras_->due(nowMs))stale_=true;       // A card that refused them is asked again.
        if(maps_ && maps_->came(nowMs))stale_=true;            // Squares that draw themselves: more of the map is there.
        if(drones_.step(droneFacts_,nowMs))stale_=true;        // One has moved, has come or has gone.
        if(!stale_)return false;
        placing();
        // The first mark of a list, or of another kind in it, at a start or long after: what the marks are is said for as long again, from when it is seen.
        // Only one painted with a mark there counts as said (paint()): marks may come and go while another page is open.
        if(credit_!=Waiting && cameras_ && map_.noted() && (std::strcmp(cameras_->date(),readersSaid_) || map_.kindsMarked()&~kindsSaid_))sayAgain();
        // The way has come onto somebody else's map: that is said under the scale too, as the first was.
        if(map_.mapped() && credit_==Said && std::strcmp(map_.credit(),creditSaid_))sayAgain();
        if(map_.mapped())std::snprintf(creditSaid_,sizeof creditSaid_,"%s",map_.credit());
        return true;
    }
    void paint(skateboard::Painter& p,const skateboard::Theme& t) const override {
        if(room_.w<=0 || room_.h<=0)return;
        if(resting_)p.fill(room_,t.background);                // The one frame before it is placed again.
        else if(map_.mapped()) {
            map_.paint(p,t);painted_=true;
            if(credit_!=Said && cameras_ && map_.noted()) {
                if(std::strcmp(cameras_->date(),readersSaid_))kindsSaid_=0;
                kindsSaid_|=map_.kindsMarked();std::snprintf(readersSaid_,sizeof readersSaid_,"%s",cameras_->date());
            }
        }
        else {
            // No map, and why, in plain words: the way is not drawn without one.
            p.fill(room_,t.background);
            // Clear of the column the page lays down the way's left side; and of its buttons at the right, or under both where there is no room between.
            const bool under=hands_ && room_.h>room_.w*3/4;
            const int high=9*scale_,middle=under?room_.y+room_.h*3/4+high:room_.y+room_.h/2,column=under?8:std::min(room_.w/3,overColumn(scale_)+12);
            const skateboard::Rect clear{room_.x+column,middle-high,room_.w-column-8-(hands_ && !under && room_.w<720?overHandWide(scale_)+8:0),high};
            words(p,clear,why(map_.miss()),t.muted,scale_,-1);
            if(holding_ && holding_[0] && map_.miss()!=MapTrail::Miss::NoMaps)words(p,{clear.x,middle+2,clear.w,high},holding_,t.muted,std::max(1,scale_-1),1);
        }
        if(button_ && !hands_)p.button(follow(),"FOLLOW",overTheme(t),following_);
    }
    void addHits(skateboard::HitList& hits) const override {if(button_ && !hands_ && room_.h>0)hits.add(follow(),Follow);}
    bool act(skateboard::Action action) override {
        if(hands_)return byHand(action);
        if(!button_ || action!=Follow)return false;
        following_=!following_;stale_=true;
        return true;
    }
    void hands(bool on) override {if(on!=hands_){hands_=on;home(on && end_!=MapTrail::End::Flag);}}
    OverHand hand() const override {
        OverHand h;
        if(map_.mapped() && maps_){h.in=map_.nextZoom(*maps_,1)>=0;h.out=map_.nextZoom(*maps_,-1)>=0;}
        const bool over=end_==MapTrail::End::Flag;
        h.away=over?free_ || following_:free_ || zoom_ || !following_;
        h.back=!h.away?over?nullptr:"WHOLE":over?"WHOLE":"ME";
        return h;
    }
    void grab() override {if(map_.mapped()){from_=inMiddle();grabbed_=true;}else grabbed_=false;}
    bool more() const override {return maps_ && map_.mapped() && maps_->more();}
    void pan(int dx,int dy) override {
        if(!grabbed_)return;
        middle_=map_.dragged(from_,dx,dy);zoom_=map_.zoom();free_=true;following_=false;
        placing();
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
    // Where the map opens: followed at its own zoom, or the whole drive.
    void home(bool follow) {following_=follow;free_=false;zoom_=0;stale_=true;}
    squares::Share inMiddle() const {const auto g=map_.ground();return map_.placeAt(g.x+g.w/2,g.y+g.h/2);}
    void placing() {
        stale_=resting_=false;map_.end(end_,endWay_);
        if(!route_ || room_.w<=0 || room_.h<=0)return;
        map_.drones(drones_.flyers(),drones_.count());
        map_.followAt(following_ && zoom_?zoom_:MapTrail::followZoom);
        if(free_)map_.around(middle_,zoom_,true);
        map_.place(room_,scale_,*route_,maps_,free_?MapTrail::View::Around:following_?MapTrail::View::Following:MapTrail::View::Whole);
    }
    bool byHand(skateboard::Action action) {
        if(action==OverBack)home(end_==MapTrail::End::Flag?false:hand().away);
        else if(action==OverIn || action==OverOut) {
            const int zoom=map_.mapped() && maps_?map_.nextZoom(*maps_,action==OverIn?1:-1):-1;
            if(zoom<0)return true;
            // Following, or the whole drive no longer fits and its newest place is in the middle: that stays there.
            if(!free_ && map_.view()==MapTrail::View::Following)following_=true;
            else if(!free_){middle_=inMiddle();free_=true;following_=false;}
            zoom_=following_ && zoom==MapTrail::followZoom?0:static_cast<uint8_t>(zoom);
        } else return false;
        placing();
        return true;
    }
    bool hands_=false,free_=false,grabbed_=false;uint8_t zoom_=0;squares::Share middle_{},from_{};   // By hand: not round the newest place; and the zoom, 0 its own.
    MapTrail::End end_=MapTrail::End::Dot;unsigned endWay_=0;
    // One line, or two in a room too narrow for it at the smallest size, parted at the last space that fits. The
    // second goes under the first; `grows` -1 moves both up by it, to stay clear of what is under them.
    static void words(skateboard::Painter& p,skateboard::Rect r,const char* line,uint16_t color,int scale,int grows) {
        constexpr int letter=6;
        const int fits=r.w/letter,length=static_cast<int>(std::strlen(line));
        if(length<=fits){p.text(r,line,color,scale);return;}
        int cut=fits;while(cut>0 && line[cut]!=' ')--cut;
        char first[48];
        if(cut<=0 || cut>=static_cast<int>(sizeof first)){p.text(r,line,color,scale);return;}
        std::snprintf(first,sizeof first,"%.*s",cut,line);
        if(grows<0)r.y-=r.h;
        p.text(r,first,color,1);p.text({r.x,r.y+r.h,r.w,r.h},line+cut+1,color,1);
    }
    skateboard::Rect follow() const {return overButton(room_,scale_);}
    // This is called whatever page is open: not painted since, so the time begins when DRIVE is next on the glass.
    void sayAgain() {credit_=Waiting;painted_=false;map_.credited(true);}
    enum Credit : uint8_t {Waiting,Showing,Said};
    Credit credit_=Waiting;uint32_t creditAt_=0;mutable bool painted_=false;mutable char readersSaid_[11]{};mutable uint8_t kindsSaid_=0;char creditSaid_[40]{};const char* holding_=nullptr;
    const drives::Route* route_=nullptr;Squares* maps_=nullptr;MappedCameras* cameras_=nullptr;MapTrail map_;const DroneFacts* droneFacts_=nullptr;DroneMap drones_;
    std::array<skateboard::Rect,MapTrail::mostParts> parts_{};std::size_t partCount_=0;
    skateboard::Rect room_{};int scale_=1;bool button_,following_=false,stale_=false,resting_=false;
};
}
