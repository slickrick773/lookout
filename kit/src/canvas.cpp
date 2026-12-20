#include "canvas.h"
#include "font5x7.h"
#include "skateboard/core.h"

#include <algorithm>
#include <cstring>

namespace ui {

// The kit's own painter does the drawing and the clipping.
static skateboard::RasterPainter painter(Canvas& c) { return {c.px, c.w, 0, c.h}; }

void Canvas::clear(uint16_t color) { std::fill_n(px, w * h, color); }

void Canvas::fill(int x, int y, int width, int height, uint16_t color) {
    painter(*this).fill({x, y, width, height}, color);
}

void Canvas::rect(int x, int y, int width, int height, uint16_t color) {
    if (width <= 0 || height <= 0) return;
    auto p = painter(*this);
    p.fill({x, y, width, 1}, color);
    p.fill({x, y + height - 1, width, 1}, color);
    p.fill({x, y, 1, height}, color);
    p.fill({x + width - 1, y, 1, height}, color);
}

void Canvas::textCenter(int middle, int top, const char* text, uint16_t color, int scale) {
    if (!text || scale < 1) return;
    const int width = int(std::strlen(text)) * Font::ADV * scale;
    painter(*this).text({middle - width / 2, top, width, Font::H * scale}, text, color, scale);
}

}
