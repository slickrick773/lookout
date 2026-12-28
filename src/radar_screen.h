#pragma once
// RADAR's page: a scope. The glass is clear: near black, with thin rings and ticks round its rim. A faint
// beam goes round it every few seconds, and every thing heard is a point of light on it with a soft glow of
// its own, which flares and throws a ring as the beam crosses it and settles until the beam comes again.
// The louder a thing is, the nearer the middle. Wi-Fi is a square in the theme's accent, Bluetooth a diamond
// in its green; one with no name is fainter; an alert is larger, in its alert colour, and never dims.
//
// Where a mark is round the dial says nothing of where the thing is, unless the holder has turned with a
// directional antenna and radar.h has found its way: then the mark is moved there, straight ahead at the
// top, and joined to the middle by a line. The page says which of the two it is showing.
//
// The glass and the glows are painted pixel by pixel from whole numbers, a strip at a time: a glow is light
// added to what is under it, which only a pixel's own sum can do.
#include "lookout_themes.h"
#include "skateboard/heat.h"
#include "skateboard/views.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace lookout {
struct RadarDot {
    skateboard::ItemId id=0;const char* label="";
    int dbm=0,strength=0;                    // strength 0 to 100: louder is nearer the middle.
    bool placed=false,alert=false,ble=false; // Its way is known; it is on the alerts list; Bluetooth.
    bool named=false;                        // It gives a name, or its maker is known.
    int16_t dx=0,dy=0;                       // Where it lies from the middle, in 1/1024 of its distance: right, up.
    uint16_t turn=0;                         // The same as 1024ths of a circle, clockwise from the top.
    skateboard::Role role=skateboard::Role::Muted;
    skateboard::Action action=0;
    void toward(int degrees) {
        const double r=degrees*3.14159265358979/180;
        dx=static_cast<int16_t>(std::lround(std::sin(r)*1024));dy=static_cast<int16_t>(std::lround(std::cos(r)*1024));
        turn=static_cast<uint16_t>(((degrees%360+360)%360)*1024/360);
    }
};
// A name on the scope: whose, what it says, and where it was last settled.
struct RadarLabel {skateboard::ItemId id=0;skateboard::Rect box{};char words[15]{};uint16_t turn=0;bool alert=false;uint8_t side=0;skateboard::Role role=skateboard::Role::Text;};
struct RadarView {
    const RadarDot* dots=nullptr;std::size_t count=0;skateboard::ItemId selected=0;
    const char* name="";const char* reading="";const char* state="";bool stateGood=false;
    unsigned wifi=0,ble=0,heard=0,placed=0;  // How many of each are drawn, how many are heard in all, how many placed.
    int level=-1;                            // The one picked: its level, 0 (-95 dBm) to 100 (-35), or -1.
    skateboard::Role levelRole=skateboard::Role::Text;
    // About 200 heard gave only a handful of names, and 20 up was still too few. 48 was a crowd, with one name ten times over: 30, and a name twice at most, so the places go to
    // different names.
    std::array<RadarLabel,30> labels{};
    // The filters: a kind left off the
    // glass, and the word for what is on it (HEARD, NAMED or ALERTS) with its count in `heard`. A tap on the
    // Wi-Fi count, the Bluetooth count or that word asks for its action.
    bool wifiOff=false,bleOff=false,some=false;const char* heardWord="HEARD";
    uint8_t range=0;                         // How near a thing must be to be on the glass: 0 any, 1 near, 2 close.
    skateboard::Action wifiAction=0,bleAction=0,onlyAction=0,rangeAction=0;
    skateboard::Rect clip{};                 // Only this part is being drawn (a frame of the beam's): empty for all of it.
    uint16_t beam=0;                         // Where the beam is: 1024ths of a circle, clockwise from the top.
};
class RadarPage final : public skateboard::Screen {
public:
    // Drawn; tappable; lit at once in one strip. The kit's list of places to tap holds 48 (HitList::capacity), and
    // the four filters, the header, its symbols, the arrow back and the bar come after the marks: with 40 marks
    // they found it full and the board took no tap on them (2026-12-18). tests/radar_test.cpp holds the sum.
    static constexpr std::size_t most=256,touchable=28,glows=128;
    explicit RadarPage(const RadarView& view):v_(view) {}
    // `big`: a wide screen with room either side of the scope (800 by 480). The scope is in the middle; the counts
    // are down its left, each a tile, and the one picked and two filters down its right. Only an alert and the one
    // picked are named on the glass, in letters twice the size.
    struct Layout {skateboard::Rect info{},list{},filters{},left{},right{};skateboard::Point middle{};int radius=0,line=0,nameScale=1;bool wide=false,big=false;};
    static constexpr int tiles=3;
    static skateboard::Rect tile(const Layout& l,int which) {
        const int gap=6,h=(l.left.h-(tiles-1)*gap)/tiles;
        return {l.left.x,l.left.y+which*(h+gap),l.left.w,h};
    }
    // What a frame of the beam's has to draw again: the box round the wedge from where the beam's light ended
    // when `from` was drawn to where the beam is now (`to`), both 1024ths of a turn clockwise from the top. The
    // rest of the glass stays as it was drawn: a mark moves when the beam next finds it, as on a real scope.
    static skateboard::Rect swept(skateboard::Size size,int scale,uint16_t from,uint16_t to) {
        using namespace skateboard;
        const Layout l=layout(size,scale);const int R=l.radius+1;
        const Rect all{l.middle.x-R,l.middle.y-R,2*R+1,2*R+1};
        const int begin=(from-flare-8)&1023,span=(to-begin)&1023;
        if(span>400)return all;
        int x0=0,x1=0,y0=0,y1=0;
        const auto reach=[&](int turn){
            const double a=turn*6.283185307179586/1024;const int x=static_cast<int>(std::lround(R*std::sin(a))),y=static_cast<int>(std::lround(-R*std::cos(a)));
            x0=std::min(x0,x);x1=std::max(x1,x);y0=std::min(y0,y);y1=std::max(y1,y);};
        reach(begin);reach(begin+span);
        for(int axis=(begin/256+1)*256;axis<begin+span;axis+=256)reach(axis);
        const int pad=7*scale;                               // A mark's light and ring reach past the wedge's edge.
        return intersect({l.middle.x+x0-pad,l.middle.y+y0-pad,x1-x0+1+2*pad,y1-y0+1+2*pad},all);
    }
    // The parts whose words change: the four corners of the scope (0 to 3: top left, top right, bottom left,
    // bottom right) and the words under or beside it (4). Empty for a part this shape of screen does not have.
    static constexpr int parts=5;
    static skateboard::Rect part(skateboard::Size size,int scale,int which) {
        using namespace skateboard;
        const Layout l=layout(size,scale);
        if(l.big)return which==4?l.right:which>=1 && which<=3?l.left:Rect{};
        if(which==4)return l.wide?Rect{l.info.x,l.info.y,l.info.w,l.filters.y+l.filters.h-l.info.y}:l.info;
        if(l.wide || which<0 || which>3)return {};
        return cornerBox(l,which,cornerSide(l.radius),cornerSide(l.radius));
    }
    // A corner of the scope's square, `w` by `h` from the corner itself (0 to 3: top left, top right, bottom left,
    // bottom right). A filter's button is what of that corner lies outside the scope: two straight edges and one
    // that follows the rim.
    static constexpr int cornerSide(int radius) {return radius*53/100;}
    static skateboard::Rect cornerBox(const Layout& l,int which,int w,int h) {
        const int R=l.radius;
        return {which&1?l.middle.x+R-w+1:l.middle.x-R,which&2?l.middle.y+R-h+1:l.middle.y-R,w,h};
    }
    // Where a filter is tapped (0 Wi-Fi, 1 Bluetooth, 2 the word for what is shown, 3 the range). Upright they are
    // the scope's own corners, where the counts are; on its side, four buttons under the list, two and two.
    static const char* rangeWord(uint8_t range) {return range==1?"NEAR":range==2?"CLOSE":"ALL";}
    static skateboard::Rect filterBox(skateboard::Size size,int scale,int which) {
        using namespace skateboard;
        const Layout l=layout(size,scale);
        if(!l.wide)return cornerBox(l,which==0?2:which==1?3:which==2?1:0,66,48);   // Where a finger lands on it.
        if(l.big) {                                      // The Wi-Fi and Bluetooth tiles; two buttons under the one picked.
            if(which<2)return tile(l,which);
            const int half=(l.filters.w-6)/2;
            return {which==2?l.filters.x:l.filters.x+half+6,l.filters.y,half,l.filters.h};
        }
        const int gap=4;const Rect r=l.filters;const int w=(r.w-gap)/2,h=(r.h-gap)/2;
        return {which==0 || which==2?r.x:r.x+w+gap,which<2?r.y:r.y+h+gap,w,h};
    }
    static Layout layout(skateboard::Size size,int scale) {
        using namespace skateboard;
        Layout l;if(!supported(size))return l;
        const Chrome c=chrome(size);const Rect b=c.body;const int bottom=c.footer.y+c.footer.h;
        l.line=9*scale+2;l.wide=size.width>size.height;
        if(l.wide && size.width>=720 && size.height>=340) {     // The page's own room, under the header.
            l.big=true;l.nameScale=2;
            l.radius=(bottom-b.y)/2-2;
            l.middle={b.x+b.w/2,b.y+(bottom-b.y)/2};
            const int edge=6,gap=10,top=b.y+2,high=bottom-b.y-4,side=l.middle.x-l.radius-gap-(b.x+edge);
            l.left={b.x+edge,top,side,high};
            l.right={l.middle.x+l.radius+gap,top,side,high};
            const int button=52;
            l.filters={l.right.x,top+high-button,side,button};
            l.info={l.right.x,top,side,high-button-8};
        } else if(l.wide) {                              // The scope at the left, full height; the words and the loudest beside it.
            l.radius=(bottom-b.y)/2-2;
            l.middle={b.x+l.radius+2,b.y+(bottom-b.y)/2};
            const int x=l.middle.x+l.radius+10;
            l.info={x,b.y,b.x+b.w-x,3*l.line};
            const int high=2*40+4;                       // Two rows of buttons a finger finds.
            l.filters={x,bottom-high-2,b.x+b.w-x-4,high};
            l.list={x,b.y+3*l.line+4,b.x+b.w-x,l.filters.y-4-(b.y+3*l.line+4)};
        } else {                                         // The scope on top, as wide as the screen; the words under it.
            const int words=3*l.line;
            l.radius=std::min(b.w/2-2,(bottom-b.y-words-4)/2);
            l.middle={b.x+b.w/2,b.y+l.radius+2};
            l.info={b.x,bottom-words,b.w,words};
        }
        return l;
    }
    static skateboard::Point at(const Layout& l,const RadarDot& d) {
        const int strength=std::max(0,std::min(100,d.strength));
        const int distance=l.radius*(10+84*(100-strength)/100)/100;
        return {l.middle.x+d.dx*distance/1024,l.middle.y-d.dy*distance/1024};
    }
    skateboard::HitList hits(skateboard::Size size) const override {
        using namespace skateboard;
        HitList hits;const Layout l=layout(size,scale_);const int reach=20;      // A finger, not a pixel.
        // The first added is underneath: the quiet first, the loud over them, the one picked under all so a
        // tap where two overlap goes to the other.
        const auto add=[&](std::size_t i) {
            const RadarDot& d=v_.dots[i];if(!d.action)return;
            const Point p=at(l,d);hits.add({p.x-reach,p.y-reach,2*reach,2*reach},d.action,true,d.id);
        };
        const std::size_t n=std::min({v_.count,most,touchable});
        for(std::size_t i=0;i<n;++i)if(v_.dots[i].id==v_.selected)add(i);
        for(std::size_t i=n;i-->0;)if(v_.dots[i].id!=v_.selected)add(i);
        // The filters over everything: a mark under one cannot take its tap.
        const Action filter[4]={v_.wifiAction,v_.bleAction,v_.onlyAction,v_.rangeAction};
        for(int i=0;i<4;++i)if(filter[i])hits.add(filterBox(size,scale_,i),filter[i],true);
        return hits;
    }
    void paint(skateboard::Painter& p,skateboard::Size size,const skateboard::Theme& t) const override {
        using namespace skateboard;
        if(!supported(size))return;
        scale_=t.textScale;
        const Layout l=layout(size,t.textScale);const int s=t.textScale,cx=l.middle.x,cy=l.middle.y;
        const Ramp ramp=heatRamp(t);
        const std::size_t n=std::min(v_.count,most);
        p.fill({0,0,size.width,size.height},t.background);
        scope(p,l,ramp,t,n);
        // The quiet first, so the loud and the alerts lie over them; the one picked last of all.
        for(int pass=0;pass<3;++pass)for(std::size_t i=n;i-->0;) {
            const RadarDot& d=v_.dots[i];
            if((d.id==v_.selected?2:d.alert?1:0)==pass)mark(p,l,d,t,d.id==v_.selected);
        }
        p.fill({cx-s,cy-s,2*s,2*s},t.bright);                // The holder.
        names(p,t,l.nameScale);
        if(l.big){panels(p,l,size,t,ramp,n);return;}
        const Align side=l.wide?Align::Left:Align::Center;
        p.label({l.info.x,l.info.y,l.info.w,l.line},v_.name,t.bright,side,s);
        p.label({l.info.x,l.info.y+l.line,l.info.w,l.line},v_.reading,t.text,side,s);
        if(l.wide) {
            p.label({l.info.x,l.info.y+2*l.line,l.info.w,l.line},v_.state,v_.stateGood?t.success:t.muted,side,s);
            // Lit: on the glass. The third says what is shown, lit when that is less than everything.
            p.button(filterBox(size,s,0),"WI-FI",t,!v_.wifiOff);p.button(filterBox(size,s,1),"BLE",t,!v_.bleOff);
            p.button(filterBox(size,s,2),v_.some?v_.heardWord:"ALL",t,v_.some);
            p.button(filterBox(size,s,3),v_.range?rangeWord(v_.range):"RANGE",t,v_.range!=0);
        }
        else {corners(p,l,t,ramp);meter(p,{l.info.x+24,l.info.y+2*l.line+3,l.info.w-48,l.line-8},t,ramp);}
        // Beside the scope when there is room: the loudest, by name, with their levels.
        int y=l.list.y;
        for(std::size_t i=0;i<n && y+l.line<=l.list.y+l.list.h;++i,y+=l.line) {
            const RadarDot& d=v_.dots[i];char level[8];std::snprintf(level,sizeof level,"%d",d.dbm);
            p.label({l.list.x,y,l.list.w-40,l.line},d.label,d.id==v_.selected?t.bright:kind(d,t),Align::Left,s);
            p.label({l.list.x+l.list.w-40,y,38,l.line},level,t.muted,Align::Right,s);
        }
    }
private:
    static constexpr int flare=100;                       // How long a mark stays lit behind the beam: 1024ths of a circle.
    static constexpr int trail=100;                       // How far behind the beam its glow reaches: 1024ths of a circle.
    // 1024ths of a circle, clockwise from the top, for a point `dx` right of and `dy` below the middle.
    static int turnOf(int dx,int dy) {
        const int ax=dx<0?-dx:dx,ay=dy<0?-dy:dy;
        if(!ax && !ay)return 0;
        // The angle from the nearer axis, 0 to 45 degrees, in 1024ths of a circle; then which eighth it is in.
        const int part=ax<ay?quarter[static_cast<std::size_t>(ax*64/ay)]:quarter[static_cast<std::size_t>(ay*64/ax)];
        const int fromUp=ax<ay?part:256-part;            // From straight up or down, toward the side: 0 to 256.
        const int a=dy<0?(dx>=0?fromUp:1024-fromUp):(dx>=0?512-fromUp:512+fromUp);
        return a&1023;
    }
    // Names on the scope itself, small, for the few that matter most. Which, and where, is kept in the view
    // (labelAll, labelSwept): a name is drawn where it was last settled, whole, whatever part is being drawn.
    void names(skateboard::Painter& p,const skateboard::Theme& t,int k) const {
        using namespace skateboard;
        for(const RadarLabel& n:v_.labels) {
            if(!n.id)continue;
            p.fill(n.box,blend(t.background,t.panel,128));
            p.text({n.box.x+2,n.box.y+2,n.box.w-4,7*k},n.words,n.alert?color(t,n.role):t.bright,k);
        }
    }
    static bool wantsName(const Layout& l,const RadarView& v,std::size_t i) {
        const RadarDot& d=v.dots[i];
        if(l.big)return d.label && *d.label && (d.alert || d.id==v.selected);
        return d.label && *d.label && (d.alert || d.named);
    }
    // A name beside its mark: to its right (0; to its left where the rim is in the way), to its left (1), under
    // it (2) or over it (3). The other sides are for a name whose first is taken.
    static constexpr int sides=4;
    static RadarLabel nameFor(const Layout& l,const RadarDot& d,int side=0) {
        RadarLabel n;n.id=d.id;n.turn=d.turn;n.alert=d.alert;n.role=d.role;n.side=static_cast<uint8_t>(side);
        int wide=0;while(d.label[wide] && wide<14)++wide;
        std::snprintf(n.words,sizeof n.words,"%.14s",d.label);
        // At the usual size: 9 to the side, 8 under, 18 over, 11 high. Twice the size on a big screen.
        const skateboard::Point q=at(l,d);const int k=l.nameScale,w=wide*6*k+4,h=7*k+4,off=5+4*k;
        n.box=side==1?skateboard::Rect{q.x-off-w,q.y-h/2,w,h}:side==2?skateboard::Rect{q.x-w/2,q.y+off-1,w,h}:side==3?skateboard::Rect{q.x-w/2,q.y-off-h+2,w,h}:skateboard::Rect{q.x+off,q.y-h/2,w,h};
        if(side==0 && n.box.x+w>l.middle.x+l.radius)n.box.x=q.x-off-w;     // No room to its right: on its left.
        return n;
    }
    // The first side of its mark where a name fits; false where none does.
    static bool nameSomewhere(const Layout& l,const RadarView& v,const RadarDot& d,RadarLabel& out) {
        for(int side=0;side<sides;++side){out=nameFor(l,d,side);if(nameFits(l,v,out))return true;}
        return false;
    }
    // Inside the scope's square, and over no other name.
    static bool nameFits(const Layout& l,const RadarView& v,const RadarLabel& n) {
        const skateboard::Rect& b=n.box;
        if(b.x<l.middle.x-l.radius || b.x+b.w>l.middle.x+l.radius || b.y<l.middle.y-l.radius || b.y+b.h>l.middle.y+l.radius)return false;
        for(const RadarLabel& o:v.labels)if(o.id && o.id!=n.id && !(b.x+b.w<o.box.x || o.box.x+o.box.w<b.x || b.y+b.h<o.box.y || o.box.y+o.box.h<b.y))return false;
        if((!n.alert || l.big) && n.id!=v.selected) {        // A name twice at most; an alert's, and the picked one's, always (on a big screen an alert's twice too: its names are large).
            int same=0;
            for(const RadarLabel& o:v.labels)same+=o.id && o.id!=n.id && !std::strcmp(o.words,n.words);
            if(same>=2)return false;
        }
        if(!l.wide) {                                        // Clear of the four corners' words (as part() has them).
            // Clear of the four buttons: none of its corners, nor the middles of its long sides, in a corner of the
            // square and past the rim.
            const int side=cornerSide(l.radius);const long rim=static_cast<long>(l.radius+2)*(l.radius+2);
            for(const skateboard::Point q:{skateboard::Point{b.x,b.y},skateboard::Point{b.x+b.w,b.y},skateboard::Point{b.x,b.y+b.h},skateboard::Point{b.x+b.w,b.y+b.h},
                                           skateboard::Point{b.x+b.w/2,b.y},skateboard::Point{b.x+b.w/2,b.y+b.h}}) {
                const long dx=q.x-l.middle.x,dy=q.y-l.middle.y;
                if(dx*dx+dy*dy<=rim)continue;
                for(int i=0;i<4;++i){const skateboard::Rect c=cornerBox(l,i,side,side);if(q.x>=c.x && q.x<c.x+c.w && q.y>=c.y && q.y<c.y+c.h)return false;}
            }
        }
        return true;
    }
    static skateboard::Rect both(skateboard::Rect a,skateboard::Rect b) {
        if(a.w<=0 || a.h<=0)return b;
        if(b.w<=0 || b.h<=0)return a;
        const int x=std::min(a.x,b.x),y=std::min(a.y,b.y);
        return {x,y,std::max(a.x+a.w,b.x+b.w)-x,std::max(a.y+a.h,b.y+b.h)-y};
    }
public:
    // The names, settled afresh for the whole scope: alerts, the one picked, then the loudest that have a name.
    static void labelAll(RadarView& v,skateboard::Size size,int scale) {
        const Layout l=layout(size,scale);const std::size_t n=std::min(v.count,most);
        v.labels={};std::size_t used=0;
        for(int pass=0;pass<3 && used<v.labels.size();++pass)for(std::size_t i=0;i<n && used<v.labels.size();++i) {
            const RadarDot& d=v.dots[i];
            if((d.alert?0:d.id==v.selected?1:2)!=pass || !wantsName(l,v,i))continue;
            RadarLabel name;
            if(nameSomewhere(l,v,d,name))v.labels[used++]=name;
        }
    }
    // The names of the marks the beam has crossed between `from` and `to`, settled again: one is moved with its
    // mark, taken off, or put on. Returns the box round every name that changed, to be drawn with that frame.
    static skateboard::Rect labelSwept(RadarView& v,skateboard::Size size,int scale,uint16_t from,uint16_t to) {
        const Layout l=layout(size,scale);const std::size_t n=std::min(v.count,most);
        const int span=(to-from)&1023;
        const auto crossed=[&](int turn){return ((turn-from)&1023)<=span;};
        skateboard::Rect changed{};
        for(RadarLabel& name:v.labels) {
            if(!name.id || !crossed(name.turn))continue;
            std::size_t k=0;while(k<n && v.dots[k].id!=name.id)++k;
            const skateboard::Rect old=name.box;
            if(k==n || !wantsName(l,v,k)){name=RadarLabel{};changed=both(changed,old);continue;}
            const RadarLabel now=nameFor(l,v.dots[k],name.side);       // On the side it has, while it fits there.
            if(now.box.x==old.x && now.box.y==old.y && now.box.w==old.w && !std::strcmp(now.words,name.words) && now.alert==name.alert){name.turn=now.turn;continue;}
            name=RadarLabel{};changed=both(changed,old);
            RadarLabel moved;
            if(nameFits(l,v,now)){name=now;changed=both(changed,now.box);}
            else if(nameSomewhere(l,v,v.dots[k],moved)){name=moved;changed=both(changed,moved.box);}
        }
        for(int pass=0;pass<3;++pass)for(std::size_t i=0;i<n;++i) {
            const RadarDot& d=v.dots[i];
            if((d.alert?0:d.id==v.selected?1:2)!=pass || !wantsName(l,v,i) || !crossed(d.turn))continue;
            RadarLabel* room=nullptr;bool has=false;
            for(RadarLabel& name:v.labels){has=has || name.id==d.id;if(!name.id && !room)room=&name;}
            if(has || !room)continue;
            const RadarLabel name=nameFor(l,d);
            if(pass<2)for(RadarLabel& o:v.labels) {             // An alert's name, or the picked one's, puts out a lesser name in its way.
                const bool lesser=o.id && !o.alert && o.id!=v.selected && o.id!=d.id;
                const skateboard::Rect& b=name.box;
                if(lesser && !(b.x+b.w<o.box.x || o.box.x+o.box.w<b.x || b.y+b.h<o.box.y || o.box.y+o.box.h<b.y)){changed=both(changed,o.box);o=RadarLabel{};}
            }
            for(RadarLabel& o:v.labels)if(!o.id){room=&o;break;}
            RadarLabel fitted;
            if(nameSomewhere(l,v,d,fitted)){*room=fitted;changed=both(changed,fitted.box);}
        }
        return changed;
    }
private:
    // A big screen's two sides. Left: how many Wi-Fi and Bluetooth are on the glass, each tile its filter (a tap
    // takes the kind off, and it says OFF), and how many alerts. Right: the one picked, its level large, what it
    // is, a bar, and what the picture means; under it what is shown and how near.
    void panels(skateboard::Painter& p,const Layout& l,skateboard::Size size,const skateboard::Theme& t,const skateboard::Ramp& ramp,std::size_t n) const {
        using namespace skateboard;
        const int s=t.textScale,small=std::max(1,s-1),pad=10;
        unsigned alerts=0;const RadarDot* picked=nullptr;
        for(std::size_t i=0;i<n;++i){alerts+=v_.dots[i].alert;if(v_.dots[i].id==v_.selected)picked=&v_.dots[i];}
        RadarDot plain;plain.ble=true;plain.named=true;RadarDot wifiDot;wifiDot.named=true;
        const char* const caption[tiles]={"WI-FI","BLUETOOTH","ALERTS"};
        const bool off[tiles]={v_.wifiOff,v_.bleOff,false};
        const unsigned count[tiles]={v_.wifi,v_.ble,alerts};
        const uint16_t ink[tiles]={kind(wifiDot,t),kind(plain,t),alerts?t.warning:t.muted};
        for(int i=0;i<tiles;++i) {
            const Rect r=tile(l,i);
            if(p.kept(r).h<=0)continue;
            p.fill(r,t.panel);p.outline(r,i==2 && alerts?t.warning:t.border);
            p.label({r.x+pad,r.y+8,r.w-2*pad,7*small},caption[i],t.muted,Align::Left,small);
            char words[8];if(off[i])std::snprintf(words,sizeof words,"OFF");else std::snprintf(words,sizeof words,"%u",count[i]);
            const int top=r.y+8+7*small+8,large=std::max(1,std::min(s+3,(r.y+r.h-8-top)/7));
            p.label({r.x+pad,top,r.w-2*pad,7*large},words,off[i]?t.disabled:ink[i],Align::Left,large);
        }
        const Rect c=l.info;
        if(p.kept(c).h>0) {
            const uint16_t own=color(t,v_.levelRole);
            p.fill(c,t.panel);p.outline(c,picked && picked->alert?own:t.border);
            const int x=c.x+pad,w=c.w-2*pad;int y=c.y+pad;
            p.label({x,y,w,7*s},v_.name,t.bright,Align::Left,s);y+=7*s+10;
            if(picked) {
                char level[8];std::snprintf(level,sizeof level,"%d",picked->dbm);
                const int large=s+3;
                p.label({x,y,w,7*large},level,own,Align::Left,large);y+=7*large+8;
                const char* what=std::strstr(v_.reading,"dBm");
                p.label({x,y,w,7*small},what?what:v_.reading,t.text,Align::Left,small);y+=7*small+10;
                meter(p,{x,y,w,10},t,ramp);y+=10+12;
            }
            // What the picture means, on two lines where one is too long for the side.
            const uint16_t said=v_.stateGood?t.success:t.muted;
            const int fits=w/(6*small);const std::size_t length=std::strlen(v_.state);
            if(static_cast<int>(length)<=fits)p.label({x,y,w,7*small},v_.state,said,Align::Left,small);
            else {
                int cut=std::min<int>(fits,static_cast<int>(length));
                while(cut>0 && v_.state[cut]!=' ')--cut;
                char first[32];std::snprintf(first,sizeof first,"%.*s",cut>0?std::min(cut,31):std::min(fits,31),v_.state);
                p.label({x,y,w,7*small},first,said,Align::Left,small);
                p.label({x,y+7*small+5,w,7*small},v_.state+(cut>0?cut+1:std::min<int>(fits,static_cast<int>(length))),said,Align::Left,small);
            }
        }
        p.button(filterBox(size,s,2),v_.some?v_.heardWord:"ALL",t,v_.some);
        p.button(filterBox(size,s,3),v_.range?rangeWord(v_.range):"RANGE",t,v_.range!=0);
    }
    // In the four corners the scope leaves free: what the picture means, how many are heard, and how many of
    // each kind are drawn, each beside its own shape in its own colour.
    void corners(skateboard::Painter& p,const Layout& l,const skateboard::Theme& t,const skateboard::Ramp&) const {
        using namespace skateboard;
        const int s=t.textScale,R=l.radius,x0=l.middle.x-R,y0=l.middle.y-R,x1=l.middle.x+R,y1=l.middle.y+R,line=10,side=cornerSide(R);
        // Each corner takes a tap, so each is a button: what of the corner lies outside the scope, its inner edge
        // following the rim, not square. Lit while its
        // filter is on. It lies wholly outside the scope, so it covers no mark.
        const long rim=static_cast<long>(R+4)*(R+4);
        const auto outside=[&](int x,int y){const long dx=x-l.middle.x,dy=y-l.middle.y;return dx*dx+dy*dy>rim;};
        for(int i=0;i<4;++i) {
            const Rect box=cornerBox(l,i,side,side);
            if(v_.clip.w>0 && v_.clip.h>0 && (!intersect(box,v_.clip).w || !intersect(box,v_.clip).h))continue;
            const Rect show=p.kept(box);
            const bool lit=i==0?v_.range!=0:i==1?v_.some:i==2?v_.wifiOff:v_.bleOff;
            const uint16_t edge=lit?t.accentHigh:t.border;
            for(int y=show.y;y<show.y+show.h;++y) {
                int from=0;uint16_t ink=0;bool run=false;
                const auto end=[&](int x){if(run)p.fill({from,y,x-from,1},ink);run=false;};
                for(int x=show.x;x<show.x+show.w;++x) {
                    if(!outside(x,y)){end(x);continue;}
                    const bool border=x==box.x || x==box.x+box.w-1 || y==box.y || y==box.y+box.h-1 ||
                                      !outside(x-1,y) || !outside(x+1,y) || !outside(x,y-1) || !outside(x,y+1);
                    const uint16_t now=border?edge:t.panel;
                    if(run && now!=ink)end(x);
                    if(!run){run=true;from=x;ink=now;}
                }
                end(show.x+show.w);
            }
        }
        // The words are the page's own size. Small ones went to the boards first and were too small to read. The long
        // word is on a button's wide side (six letters) and the short on its narrow one (four, clear of the
        // rim): so a range says NEAR ONLY, not RANGE NEAR.
        char count[8];
        (void)line;
        const uint16_t wifi=v_.wifiOff?t.disabled:t.accent,ble=v_.bleOff?t.disabled:t.success;
        const int in=3,wide=72,narrow=48,high=7*s,pitch=8*s,top=y0+in,low=y1-in-high+1;
        // What the picture means, and how near a thing must be to be on it. With nothing asked for it says what it
        // always said: RANGE ONLY (which way a thing lies is not known), or how many a turn has PLACED. A tap asks
        // for the near, then the close, and it says that, lit.
        if(v_.range) {
            p.label({x0+in,top,wide,high},rangeWord(v_.range),t.accentHigh,Align::Left,s);p.label({x0+in,top+pitch,narrow,high},"ONLY",t.accentHigh,Align::Left,s);
        } else if(v_.placed) {
            std::snprintf(count,sizeof count,"%u",v_.placed);
            p.label({x0+in,top,wide,high},"PLACED",t.success,Align::Left,s);p.label({x0+in,top+pitch,narrow,high},count,t.success,Align::Left,s);
        } else {p.label({x0+in,top,wide,high},"RANGE",t.muted,Align::Left,s);p.label({x0+in,top+pitch,narrow,high},"ONLY",t.muted,Align::Left,s);}
        std::snprintf(count,sizeof count,"%u",v_.heard);
        // The word for what is on the glass: plain for everything, lit for a part of it.
        p.label({x1-in-wide+1,top,wide,high},v_.heardWord,v_.some?t.accentHigh:t.muted,Align::Right,s);p.label({x1-in-narrow+1,top+pitch,narrow,high},count,t.text,Align::Right,s);
        // A kind left off says OFF where its count was, in the colour of a thing not there.
        if(v_.wifiOff)std::snprintf(count,sizeof count,"OFF");else std::snprintf(count,sizeof count,"%u",v_.wifi);
        shape(p,{x0+in+2,low-pitch+high/2},2,false,wifi);
        p.label({x0+in+8,low-pitch,narrow-8,high},count,wifi,Align::Left,s);p.label({x0+in,low,wide,high},"WI-FI",wifi,Align::Left,s);
        if(v_.bleOff)std::snprintf(count,sizeof count,"OFF");else std::snprintf(count,sizeof count,"%u",v_.ble);
        shape(p,{x1-in-2,low-pitch+high/2},2,true,ble);
        p.label({x1-in-8-(narrow-8)+1,low-pitch,narrow-8,high},count,ble,Align::Right,s);p.label({x1-in-wide+1,low,wide,high},"BLE",ble,Align::Right,s);
    }
    // The level of the one picked, as a bar: empty at -95 dBm, full at -35.
    void meter(skateboard::Painter& p,skateboard::Rect r,const skateboard::Theme& t,const skateboard::Ramp& ramp) const {
        using namespace skateboard;
        if(v_.level<0)return;
        p.fill(r,ramp[6]);
        const uint16_t ink=color(t,v_.levelRole);
        const int lit=r.w*std::min(100,v_.level)/100;
        for(int x=0;x<lit;x+=4)p.fill({r.x+x,r.y,3,r.h},blend(ramp[10],ink,110+145*x/std::max(1,r.w)));
    }
    // The glass: near black, three thin rings, ticks round the rim every ten degrees and longer every thirty,
    // a faint beam and the fainter glow it leaves; and over that the light of every mark, added.
    struct Light {int16_t x,y,reach,ring;int32_t reach2;uint8_t strength,ringStrength,r,g,b;};
    void scope(skateboard::Painter& p,const Layout& l,const skateboard::Ramp& ramp,const skateboard::Theme& t,std::size_t n) const {
        using namespace skateboard;
        const int cx=l.middle.x,cy=l.middle.y,R=l.radius,s=t.textScale;
        Rect show=p.kept({cx-R,cy-R,2*R+1,2*R+1});
        if(v_.clip.w>0 && v_.clip.h>0)show=intersect(show,v_.clip);
        if(show.w<=0 || show.h<=0)return;
        // The lights that reach this strip.
        std::array<Light,glows> lights;std::size_t lit=0;
        const int pulse=(v_.beam*4&1023)<512?(v_.beam*4&1023):1023-(v_.beam*4&1023);     // 0 to 511 and back, four times a turn.
        for(std::size_t i=0;i<n;++i) {
            const RadarDot& d=v_.dots[i];const Point q=at(l,d);
            const int behind=(v_.beam-d.turn)&1023,half=size(d,s);
            // The loudest and all that matter keep a light of their own; the rest are points, brighter as the beam passes.
            const bool matters=d.alert || d.id==v_.selected;
            if(lit==glows || (i>=72 && !matters && behind>=flare))continue;
            int strength=d.alert?100+pulse*60/511:i<72?24+d.strength*40/100:0;
            if(behind<flare)strength=std::max(strength,(matters?200:120+d.strength*60/100)-behind*100/flare);   // Lit as the beam crosses it.
            const int reach=half+s+strength*5*s/510;
            const int ring=behind<110 && (matters || i<24)?half+2+behind*5*s/110:0;   // A ring from the few loudest, no more.
            const int far=std::max(reach,ring+2);
            if(q.y+far<show.y || q.y-far>=show.y+show.h)continue;
            const uint16_t own=kind(d,t);
            lights[lit++]={static_cast<int16_t>(q.x),static_cast<int16_t>(q.y),static_cast<int16_t>(reach),static_cast<int16_t>(ring),reach*reach,
                           static_cast<uint8_t>(strength),static_cast<uint8_t>(ring?150-behind*150/110:0),
                           static_cast<uint8_t>(own>>11),static_cast<uint8_t>((own>>5)&63),static_cast<uint8_t>(own&31)};
        }
        const int rings[3]={R/3,2*R/3,R-1};
        const int inTicks=(R-4)*(R-4),inLong=(R-9)*(R-9);
        const uint16_t glass=ramp[28],clear=blend(t.background,ramp[2],40);          // The glass barely tints what is behind it.
        std::array<uint16_t,480> line;std::array<const Light*,glows> near;
        for(int y=show.y;y<show.y+show.h;++y) {
            const int dy=y-cy,room=R*R-dy*dy;
            if(room<0)continue;
            int half=0;while((half+1)*(half+1)<=room)++half;
            const int from=std::max(show.x,cx-half),to=std::min(show.x+show.w-1,cx+half);
            if(from>to)continue;
            std::size_t close=0;
            for(std::size_t i=0;i<lit;++i){const int far=std::max<int>(lights[i].reach,lights[i].ring+2);if(y>=lights[i].y-far && y<=lights[i].y+far)near[close++]=&lights[i];}
            for(int x=from;x<=to;++x) {
                const int dx=x-cx,r2=dx*dx+dy*dy,turn=turnOf(dx,dy),behind=(v_.beam-turn)&1023;
                int shade=0;
                for(int ring:rings)if(r2>=ring*ring-ring && r2<=ring*ring+ring)shade=ring==R-1?24:14;   // A bullseye: the rings are plain to see.
                if(!shade && (dx==0 || dy==0))shade=11;                           // And the cross through its middle.
                if(r2>=inLong && (turn*12+20&1023)<40)shade=26;                    // Every thirty degrees: a thin stroke.
                else if(r2>=inTicks && (turn*36+60&1023)<120)shade=16;             // Every ten: a shorter one.
                uint16_t ink=shade?ramp[shade]:clear;
                if(behind<trail) {                                               // The beam's glow: faint, the glass shows through.
                    int glow=(trail-behind)*255/trail;glow=glow*glow>>8;
                    ink=blend(ink,glass,glow*(12+r2*20/(R*R))>>8);
                }
                if(behind<3 && r2>30)ink=blend(ink,ramp[54],190-behind*50);       // The beam itself, a thin line.
                if(close) {
                    int r=ink>>11,g=(ink>>5)&63,b=ink&31;bool touched=false;
                    for(std::size_t i=0;i<close;++i) {
                        const Light& m=*near[i];const int mx=x-m.x,my=y-m.y;
                        if(mx>m.reach && mx>m.ring+2)continue;
                        if(-mx>m.reach && -mx>m.ring+2)continue;
                        const int d2=mx*mx+my*my;int add=0;
                        if(d2<m.reach2){const int w=(m.reach2-d2)*255/m.reach2;add=(w*w>>8)*m.strength>>8;}
                        if(m.ring && d2>=m.ring*m.ring-2*m.ring && d2<=m.ring*m.ring+2*m.ring)add=std::max<int>(add,m.ringStrength);
                        if(!add)continue;
                        r+=m.r*add>>8;g+=m.g*add>>8;b+=m.b*add>>8;touched=true;
                    }
                    if(touched)ink=static_cast<uint16_t>(std::min(r,31)<<11|std::min(g,63)<<5|std::min(b,31));
                }
                line[static_cast<std::size_t>(x-from)]=ink;
            }
            p.pixels(from,y,line.data(),to-from+1);
        }
    }
    // The mark itself, crisp over its glow: its shape, a bright heart when just swept, a frame if it is the one picked.
    void mark(skateboard::Painter& p,const Layout& l,const RadarDot& d,const skateboard::Theme& t,bool picked) const {
        using namespace skateboard;
        const Point q=at(l,d);const int s=t.textScale;
        const int half=size(d,s),box=half+3*s+2;
        if(p.kept({q.x-box-2,q.y-box-2,2*box+5,2*box+5}).h<=0)return;
        // The nearer the middle, the brighter: the scope has depth, and the far ones do not shout.
        const int behind=(v_.beam-d.turn)&1023,rest=d.alert?230:125+d.strength*110/100;
        const int lit=behind<flare?std::max(rest,255-behind*(255-rest)/flare):rest;
        const uint16_t own=kind(d,t),ink=blend(t.background,own,lit);
        if(d.placed)for(int step=2;step<14;++step)p.fill({l.middle.x+(q.x-l.middle.x)*step/14,l.middle.y+(q.y-l.middle.y)*step/14,2,2},blend(t.background,own,120));
        if(d.alert)shape(p,q,half+1,d.ble,t.bright);          // An alert has a bright edge: on a red theme its red is everyone's.
        shape(p,q,half,d.ble,ink);
        if(d.alert || (behind<flare/2 && half>s))shape(p,q,std::max(1,half-s),d.ble,blend(ink,t.bright,d.alert?120:150));
        if(picked)for(int corner=0;corner<4;++corner) {       // Four corners of a frame about it.
            const int sx=corner&1?1:-1,sy=corner&2?1:-1,arm=2*s+2;
            p.fill({sx>0?q.x+box-arm:q.x-box,q.y+sy*box-(sy>0?1:0),arm+(sx>0?1:0),2},t.bright);
            p.fill({q.x+sx*box-(sx>0?1:0),sy>0?q.y+box-arm:q.y-box,2,arm+(sy>0?1:0)},t.bright);
        }
    }
    // How large a mark is: an alert largest, the loud third larger than the rest.
    static int size(const RadarDot& d,int s) {return d.alert?2*s+1:d.strength>=66?s+1:s;}
    static uint16_t kind(const RadarDot& d,const skateboard::Theme& t) {
        if(d.alert)return skateboard::color(t,d.role);
        // Some themes give Wi-Fi and Bluetooth nearly one colour: there Bluetooth leans to the theme's bright.
        const auto apart=[](uint16_t a,uint16_t b){return std::abs((a>>11)-(b>>11))*2+std::abs(((a>>5)&63)-((b>>5)&63))+std::abs((a&31)-(b&31))*2;};
        const uint16_t own=!d.ble?t.accent:apart(t.accent,t.success)<24?skateboard::blend(t.success,t.bright,150):t.success;
        return d.named?own:skateboard::blend(t.background,own,190);
    }
    static void shape(skateboard::Painter& p,skateboard::Point q,int half,bool diamond,uint16_t ink) {
        if(!diamond){p.fill({q.x-half,q.y-half,2*half+1,2*half+1},ink);return;}
        const int reach=half+half/2;
        for(int row=-reach;row<=reach;++row){const int wide=reach-(row<0?-row:row);p.fill({q.x-wide,q.y+row,2*wide+1,1},ink);}
    }
    // atan(i/64) in 1024ths of a circle.
    static constexpr uint8_t quarter[65]={0,3,5,8,10,13,15,18,20,23,25,28,30,33,35,38,40,42,45,47,49,52,54,56,58,61,63,65,67,69,71,74,76,78,80,82,84,85,87,89,91,93,95,96,98,100,102,103,105,106,108,110,111,113,114,116,117,119,120,121,123,124,125,127,128};
    const RadarView& v_;
    mutable int scale_=2;                                 // The text size last painted with: hits() lays out as it did.
};
}
