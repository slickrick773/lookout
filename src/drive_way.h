#pragma once
// The way driven, drawn by the board in a room a page gives it: DRIVE's body. A board with map squares draws
// it over a map (manager_way.h); one without gives none, and the page is as it was.
#include "skateboard/presentation.h"
#include "skateboard/runtime.h"
#include <algorithm>
#include <array>
#include <cstring>
namespace lookout {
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
// What is laid over the way on a handheld's screen, where the way is a page the person can leave for the channels
// (DriveApp::choice). The middle of the room is where the person is and stays clear, and no two of these touch:
//   on its side: FOLLOW and CHANNELS at the head's left, POI at its right with the plan under it; the counts down
//                the left; at the foot's right the recording's button, with what it is doing over it. The way's
//                own scale and credit have the middle of the foot, between the counts and the button.
//   upright:     CHANNELS under POI, there being no room beside FOLLOW; the counts at the foot's left and the
//                recording's button at its right, all of it over the scale and credit, which take most of the width.
// FOLLOW is the way's own and is not placed here: overColumn wide, at the head's left.
// What stands at the right, one over another, is of one width (overRight), as the counts at the left are; its words
// are in the middle of it. Only a word of the recording's too long for that is given a wider box.
struct OverSmall {skateboard::Rect channels,second,plan,counts,status,button;int statusScale=1;bool statusMark=true;};
inline int overRight(const char* second,int scale) {return std::max({overWide("CHANNELS",scale),overWide("START",scale),overWide(second,scale)});}
inline int overFoot(int scale) {return 14*std::max(1,scale-1)+20;}         // The most the way's scale takes, with both lines under it (manager_map.h).
// `second`: the word of the button at the head's right. `letters`: how many the recording's word has; `opens`: a tap on it does something.
inline OverSmall overSmall(skateboard::Rect room,int scale,const char* second,int letters,bool opens,bool button) {
    constexpr int edge=6,gap=4;
    const bool upright=room.h>room.w;
    const int high=overHigh(scale),column=overColumn(scale),right=room.x+room.w-edge,top=room.y+overDrop(room)+edge;
    const int foot=room.y+room.h-(upright?overFoot(scale)+gap:edge);
    OverSmall o;
    const int wide=overRight(second,scale),other=overWide("CHANNELS",scale);
    o.second={right-wide,top,wide,high};
    o.channels=upright?skateboard::Rect{right-other,top+high+gap,other,high}:skateboard::Rect{room.x+edge+column+gap,top,other,high};
    const int small=skateboard::captionScale(scale),planWide=std::max(wide,(5+7)*6*small+8*small);
    o.plan={right-planWide,(upright?o.channels.y:top)+high+gap,planWide,7*small+8};
    const int counts=4*overTile(scale)+3*gap;
    o.counts={room.x+edge,foot-counts,column,counts};
    o.button={right-wide,foot-high,wide,high};
    // The recording's word may reach left as far as the counts, or on its side to just past the middle, under where
    // the person is. One too long for that is written a size down, never cut.
    const int left=upright?room.x+edge+column+gap:room.x+room.w/2+32;
    // Before it a small square in its colour, but for a word that only fits the others' width without: RECORDING.
    const auto bare=[&](int at) {return (letters*6+2)*at;};
    const auto across=[&](int at) {return bare(at)<=wide && (letters*6+8)*at>wide?bare(at):(letters*6+8)*at;};
    o.statusScale=scale;while(o.statusScale>1 && across(o.statusScale)>right-left)--o.statusScale;
    o.statusMark=across(o.statusScale)>bare(o.statusScale);
    const int statusWide=std::max(across(o.statusScale),std::min(wide,right-left)),statusHigh=opens?high:7*scale+10;
    o.status={right-statusWide,(button?o.button.y-gap:foot)-statusHigh,statusWide,statusHigh};
    return o;
}
// The parts of the room none of that covers, for the whole way to be fitted into: the start's ring and the newest place
// are then never under a button. One that is wide, one that is large, and upright a tall one between the two sides.
// `most`: the most letters the recording's word may have there. A shorter one can be the wider, being written larger.
struct OverClear {std::array<skateboard::Rect,3> part;std::size_t count;};
inline OverClear overClear(skateboard::Rect room,int scale,const char* second,int most,bool opens) {
    constexpr int gap=4;
    auto o=overSmall(room,scale,second,most,opens,true);
    for(int letters=1;letters<most;++letters)if(const auto s=overSmall(room,scale,second,letters,opens,true).status;s.x<o.status.x)o.status=s;
    const bool upright=room.h>room.w;
    const int left=o.counts.x+o.counts.w+gap,right=std::min(o.status.x,o.button.x)-gap,end=room.x+room.w-gap,foot=room.y+room.h-overFoot(scale)-gap;
    const int under=o.plan.y+o.plan.h+gap,high=overHigh(scale)+gap;
    const auto box=[](int x,int y,int toX,int toY) {return skateboard::Rect{x,y,std::max(0,toX-x),std::max(0,toY-y)};};
    if(!upright) {
        const int head=o.second.y+high;
        return {{box(left,head,right,foot),box(left,head,std::min({o.plan.x,o.button.x,o.second.x})-gap,o.status.y-gap),{}},2};
    }
    return {{box(left,under,end,o.status.y-gap),box(room.x+gap,under,end,o.counts.y-gap),box(left,o.second.y+high,std::min(right,o.channels.x-gap),foot)},3};
}
// The button at the head's left of a room with a map in it: DRIVE's FOLLOW, and CLOSER on a saved drive's.
inline skateboard::Rect overButton(skateboard::Rect room,int scale) {return {room.x+6,room.y+overDrop(room)+6,overColumn(scale),overHigh(scale)};}
struct DriveWay {
    virtual void room(skateboard::Rect room,int textScale)=0;  // Where to draw, in the page's own measure. Asked often: nothing is done for the same room again.
    virtual void clear(const skateboard::Rect*,std::size_t) {}  // The parts of it the page leaves clear, on a small screen. None: all of it is to be used.
    virtual void rest() {}                                      // Another page has what it draws from: it draws nothing until moved() is asked again.
    virtual bool moved(uint32_t nowMs)=0;                       // True once when what it draws has changed.
    virtual void paint(skateboard::Painter& p,const skateboard::Theme& t) const=0;
    virtual void addHits(skateboard::HitList& hits) const=0;    // Its own buttons, if it has any.
    virtual bool act(skateboard::Action action)=0;              // True if the action was one of them.
protected:
    ~DriveWay()=default;
};
}
