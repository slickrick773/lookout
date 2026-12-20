#include "skateboard.h"

namespace skateboard {
Layout layout(int width, int height) {
    const int margin = width / 20;
    const int header_h = height / 5;
    const int footer_h = height / 4;
    return {{0, 0, width, header_h},
            {margin, header_h + margin, width - 2 * margin, height - header_h - footer_h - 2 * margin},
            {margin * 2, header_h + margin * 2, width - 4 * margin, height - header_h - footer_h - 4 * margin},
            {0, height - footer_h, width, footer_h},
            {width / 4, height - footer_h + 3, width / 2, footer_h - 6}};
}
void render(ui::Canvas& canvas, const Model& model, const Theme& theme) {
    const auto g = layout(canvas.w, canvas.h);
    canvas.clear(theme.background);
    canvas.fill(g.header.x, g.header.y, g.header.w, g.header.h, theme.panel);
    canvas.fill(g.body.x, g.body.y, g.body.w, g.body.h, theme.panel);
    canvas.rect(g.body.x, g.body.y, g.body.w, g.body.h, theme.border);
    canvas.fill(g.button.x, g.button.y, g.button.w, g.button.h, theme.accent);
    canvas.textCenter(canvas.w / 2, g.header.y + 8, model.title, theme.text);
    canvas.textCenter(canvas.w / 2, g.value.y + g.value.h / 2 - 4, model.value, theme.text, 2);
    canvas.textCenter(canvas.w / 2, g.button.y + 5, model.action, theme.background);
}
bool press(int x, int y, int width, int height) {
    return contains(layout(width, height).button, x, y);
}
}
