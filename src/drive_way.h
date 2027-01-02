#pragma once
// The way driven, drawn by the board in a room a page gives it: DRIVE's body. A board with map squares draws
// it over a map (manager_way.h); one without gives none, and the page is as it was.
#include "skateboard/presentation.h"
#include "skateboard/runtime.h"
#include <algorithm>
#include <array>
#include <cstring>
namespace lookout {
class DroneFacts;
// A button or a chip laid over the way: tall enough for a caption over a figure in the page's text, and wide
// enough for its word.
inline int overHigh(int scale) {return std::max(skateboard::buttonHeight,7*(scale>=3?2:1)+7*scale+13);}
// Its colours: the page's own dark fill, with its words in the title's colour so they are told from the map.
inline skateboard::Theme overTheme(skateboard::Theme t) {t.bright=t.accentHigh;return t;}
// The column down the way's left side, the way's own button at its head: wide enough for a figure of seven.
// Its figures are a size over the page's text where the page is large, and each tile is as high as its two lines.
inline int overFigure(int scale) {return scale>=3?scale+1:scale;}
inline int overTile(int scale) {return 4+7*(scale>=3?2:1)+3+7*overFigure(scale)+5;}
inline int overColumn(int scale) {return std::max(skateboard::buttonWidths[0],7*6*overFigure(scale)+12);}
// How far under the room's head what is laid over it begins: a notice across the page's head (the kit's
// bannerBounds, two thirds of the header, whose height is where the room begins) then covers none of it.
inline int overDrop(skateboard::Rect room) {return room.y*2/3;}
inline int overWide(const char* label,int scale) {return std::max(skateboard::buttonWidths[0],static_cast<int>(std::strlen(label))*6*scale+16);}
// DRIVE's map page on a handheld, while the card has a map (DriveApp::choice). The map has the page but for a strip of its
// own ground with what is pressed for the recording, so that no button of it is told from the map by its edge alone: one
// row along the foot upright, down the right on its side.
//   on the map:   the four counts at the head's left, right under where a notice comes; closer, wider and the way back
//                 (OverHand) at its right. The way's own scale and credit have the middle of its foot.
//   on the strip: what the recording is doing and the scan's plan, in small; POI or SEND, and the recording's button, alike.
// The large page on its side has the whole map, and everything where it has always been (DriveApp's Dashboard) but for the
// left side: there is no FOLLOW, the counts are in its place, and the three that move the map are in one row under them.
// The channels have no button here: NEARBY has a page of them. The middle of the map is where the person is and stays
// clear, and no two of these touch. None of it moves with the words.
struct OverSmall {
    skateboard::Rect map,panel,counts,in,out,back,status,files,plan,second,button;
    int pressScale=1,statusLines=1;
    bool wide=false;
};
inline int overFoot(int scale) {return 14*std::max(1,scale-1)+20;}         // The most the way's scale takes, with both lines under it (manager_map.h).
inline int overHandWide(int scale) {return scale>=3?72:44;}              // WHOLE in small letters, clear of its edge.
inline int overHandApart(int scale) {return scale>=3?24:18;}             // Between the two that zoom and the one that goes back: another kind of button.
inline OverSmall overSmall(skateboard::Rect room,int scale) {
    using skateboard::Rect;
    const bool upright=room.h>room.w,large=scale>=3;
    const int gap=large?8:6,small=skateboard::captionScale(scale),line=7*small,drop=overDrop(room),tall=large?48:32;
    OverSmall o;
    if(!upright && room.w>=720) {
        o.wide=true;o.map=room;o.panel={room.x+room.w,room.y,0,room.h};
        o.counts={room.x+6,room.y+drop+6,overColumn(scale),4*overTile(scale)+3*4};
        const int y=o.counts.y+o.counts.h+8,h=overHigh(scale);
        o.out={room.x+6,y,44,h};o.in={o.out.x+50,y,44,h};o.back={room.x+6+overColumn(3)-72,y,72,h};
        return o;
    }
    const int strip=upright?tall+2*gap:large?164:90;
    o.map=upright?Rect{room.x,room.y,room.w,room.h-strip}:Rect{room.x,room.y,room.w-strip,room.h};
    o.panel=upright?Rect{room.x,room.y+o.map.h,room.w,strip}:Rect{room.x+o.map.w,room.y,strip,room.h};
    const int top=o.map.y+drop+gap,foot=o.map.y+o.map.h-overFoot(scale);
    o.counts={o.map.x+gap,top,overColumn(scale),4*overTile(scale)+3*4};
    const int wide=overHandWide(scale),high=std::min(large?50:34,(foot-top-gap-overHandApart(scale))/3),x=o.map.x+o.map.w-gap-wide;
    o.in={x,top,wide,high};o.out={x,top+high+gap,wide,high};o.back={x,o.out.y+high+overHandApart(scale),wide,high};
    const Rect& c=o.panel;
    if(upright) {
        // The longest word it can say has 17 letters, with a mark before it (drive_app.h); the two buttons share the rest.
        const int words=17*6*small+line+4,each=(c.w-4*gap-words)/2,y=c.y+gap,lead=(tall-2*line)/3;
        o.status={c.x+gap,y+lead,words,line};o.plan={c.x+gap,y+2*lead+line,12*6*small,line};
        o.second={c.x+2*gap+words,y,each,tall};o.button={o.second.x+each+gap,y,each,tall};
        // A finished drive's word opens its files: the strip's whole height beside the buttons, as the line alone is too low for a finger.
        o.files={c.x,c.y,o.second.x-gap/2-c.x,c.h};
    } else {
        o.statusLines=2;
        const int across=c.w-2*gap,at=c.x+gap,head=c.y+drop+gap,y=head+2*line+2+gap,last=c.y+c.h-gap-line,each=std::min(tall,(last-gap-y-gap)/2);
        o.status={at,head,across,2*line+2};o.plan={at,last,across,line};
        o.button={at,y,across,each};o.second={at,y+each+gap,across,each};
        o.files={c.x,c.y,c.w,y-gap/2-c.y};
    }
    // The words of one size: the text's own, or the largest under it that START fits at.
    for(o.pressScale=scale;o.pressScale>1 && 5*6*o.pressScale>o.button.w-8;)--o.pressScale;
    return o;
}
// Where a finger is taken for one of them: more than is drawn, out to the map's edge or half way to the next, so that a
// small button is no harder to press. No two of these overlap, nor one and the line that opens the files.
inline skateboard::Rect overTouch(const OverSmall& o,skateboard::Rect r) {
    const int half=(o.in.y+o.in.h<o.out.y?o.out.y-o.in.y-o.in.h:6)/2;
    if(o.wide || r.x!=o.in.x || r.y>o.back.y || r.w!=o.in.w)return {r.x-half,r.y-half,r.w+2*half,r.h+2*half};
    const int x=r.x-8;return {x,r.y-half,o.map.x+o.map.w-x,r.h+2*half};
}
// A button that is told from a map at a glance: a bright edge round the page's darkest, or filled with one colour.
enum class Press : uint8_t {Plain,Stop,Start,Lit,Off};
inline void overPress(skateboard::Painter& p,skateboard::Rect r,const char* word,const skateboard::Theme& t,int scale,Press look=Press::Plain) {
    const bool open=look==Press::Plain || look==Press::Off;const int edge=1+std::max(1,scale);
    const uint16_t fill=open?t.background:look==Press::Stop?t.danger:look==Press::Start?t.success:t.accent,ink=look==Press::Off?t.disabled:open?t.bright:t.background;
    p.fill(r,t.background);p.fill({r.x+1,r.y+1,r.w-2,r.h-2},look==Press::Off?t.border:open?t.bright:fill);
    if(open)p.fill({r.x+edge,r.y+edge,r.w-2*edge,r.h-2*edge},fill);
    if(!word)return;
    while(scale>1 && static_cast<int>(std::strlen(word))*6*scale>r.w-8)--scale;      // WHOLE, on a button ME is drawn for.
    p.text({r.x+2,r.y,r.w-4,r.h},word,ink,scale);
}
// Closer or wider: the sign drawn, larger than the text has it.
inline void overSign(skateboard::Painter& p,skateboard::Rect r,bool plus,bool there,const skateboard::Theme& t,int scale) {
    overPress(p,r,nullptr,t,scale,there?Press::Plain:Press::Off);
    const uint16_t ink=there?t.bright:t.disabled;const int s=std::max(2,scale),l=7*s,w=s+1,x=r.x+r.w/2,y=r.y+r.h/2;
    p.fill({x-l/2,y-w/2,l,w},ink);if(plus)p.fill({x-w/2,y-l/2,w,l},ink);
}
// The parts of the map none of that covers, for the whole way to be fitted into: the start's ring and the newest place
// are then never under a button. One between the two sides, and one under them both.
struct OverClear {std::array<skateboard::Rect,2> part;std::size_t count;};
inline OverClear overClear(skateboard::Rect room,int scale) {
    constexpr int gap=4;
    const auto o=overSmall(room,scale);
    if(o.wide)return {{},0};                                   // All of it, as ever.
    const int left=o.counts.x+o.counts.w+gap,right=o.in.x-gap,foot=o.map.y+o.map.h-overFoot(scale)-gap,top=o.counts.y,under=std::max(o.counts.y+o.counts.h,o.back.y+o.back.h)+gap;
    const auto box=[](int x,int y,int toX,int toY) {return skateboard::Rect{x,y,std::max(0,toX-x),std::max(0,toY-y)};};
    return {{box(left,top,right,foot),box(o.map.x+gap,under,o.map.x+o.map.w-gap,foot)},2};
}
// The button at the head's left of a room with a map in it: DRIVE's FOLLOW, and CLOSER on a saved drive's.
inline skateboard::Rect overButton(skateboard::Rect room,int scale) {return {room.x+6,room.y+overDrop(room)+6,overColumn(scale),overHigh(scale)};}
// The map by hand, on a page that lays these three over it: closer, wider, and the one that goes between where the
// person is and the whole drive. The page draws them (overSmall); the way says what each is now, and does it.
struct OverHand {bool in=false,out=false;const char* back=nullptr;bool away=false;};   // `away`: the map is not where it opens, and `back` goes there.
enum : skateboard::Action {OverBack=0xFFFFFFA1u,OverIn,OverOut};   // Numbers no page of LookoutApp's uses.
struct DriveWay {
    virtual void hands(bool) {}                                 // The page lays the three over it, and drags it.
    virtual OverHand hand() const {return {};}
    virtual void grab() {}                                      // A finger begins to drag it: pan() is from how it is now.
    virtual bool more() const {return false;}                   // While it does: more of the map has come than is drawn.
    virtual void pan(int /*dx*/,int /*dy*/) {}                  // So far from there, in pixels. Placed at once.
    virtual void room(skateboard::Rect room,int textScale)=0;  // Where to draw, in the page's own measure. Asked often: nothing is done for the same room again.
    virtual void clear(const skateboard::Rect*,std::size_t) {}  // The parts of it the page leaves clear, on a small screen. None: all of it is to be used.
    virtual void rest() {}                                      // Another page has what it draws from: it draws nothing until moved() is asked again.
    virtual void drones(const DroneFacts*) {}                   // What drones say of themselves, to be drawn over it. Null: none are wanted.
    virtual bool moved(uint32_t nowMs)=0;                       // True once when what it draws has changed.
    virtual void paint(skateboard::Painter& p,const skateboard::Theme& t) const=0;
    virtual void addHits(skateboard::HitList& hits) const=0;    // Its own buttons, if it has any.
    virtual bool act(skateboard::Action action)=0;              // True if the action was one of them.
protected:
    ~DriveWay()=default;
};
}
