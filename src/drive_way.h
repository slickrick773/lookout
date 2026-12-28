#pragma once
// The way driven, drawn by the board in a room a page gives it: DRIVE's body. A board with map squares draws
// it over a map (manager_way.h); one without gives none, and the page is as it was.
#include "skateboard/runtime.h"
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
struct DriveWay {
    virtual void room(skateboard::Rect room,int textScale)=0;  // Where to draw, in the page's own measure. Asked often: nothing is done for the same room again.
    virtual bool moved(uint32_t nowMs)=0;                       // True once when what it draws has changed.
    virtual void paint(skateboard::Painter& p,const skateboard::Theme& t) const=0;
    virtual void addHits(skateboard::HitList& hits) const=0;    // Its own buttons, if it has any.
    virtual bool act(skateboard::Action action)=0;              // True if the action was one of them.
protected:
    ~DriveWay()=default;
};
}
