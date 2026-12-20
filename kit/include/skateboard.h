#pragma once
#include <stdint.h>
#include "canvas.h"
#include "skateboard/core.h"

namespace skateboard {
struct Model { const char* title; const char* value; const char* action; };
struct Layout { Rect header, body, value, footer, button; };
Layout layout(int width, int height);
bool contains(Rect rect, int x, int y);
void render(ui::Canvas& canvas, const Model& model, const Theme& theme);
bool press(int x, int y, int width, int height);
}
