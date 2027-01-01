#pragma once
#include "skateboard/core.h"
namespace skateboard::graphics {
// A glass that is scanned lying on its side, held upright: its left edge is the picture's top. Where a place on the
// glass is on the picture, for a touch; what is drawn is turned the same way (EspLcdFrameDisplay::upright).
constexpr Point uprightPoint(Point glass,int glassHeight) {return {glassHeight-1-glass.y,glass.x};}
}
