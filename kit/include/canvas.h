// A whole picture in memory, for a host program that writes one out as a file.
// Screens do not use this: they draw through skateboard::Painter, a strip at a
// time.
#pragma once
#include <stdint.h>

namespace ui {

struct Canvas {
    static constexpr int MaxPixels = 160 * 120;

    uint16_t px[MaxPixels] = {};  // RGB565, row after row, w to a row
    int w = 160, h = 120;

    // False, and nothing changes, when a side is not positive or the picture
    // would not fit in px. The old picture is cleared otherwise.
    bool setSize(int width, int height) {
        if (width <= 0 || height <= 0 || width > MaxPixels / height) return false;
        w = width;
        h = height;
        for (uint16_t& pixel : px) pixel = 0;
        return true;
    }

    void clear(uint16_t color);
    void fill(int x, int y, int width, int height, uint16_t color);
    void rect(int x, int y, int width, int height, uint16_t color);  // one-pixel outline
    void textCenter(int middle, int top, const char* text, uint16_t color, int scale = 1);
};

}
