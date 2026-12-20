// Small block letters, 5 dots wide and 7 tall, for printable ASCII (32..126).
// The tails of g, j, p, q and y use the bottom two lines, so those letters
// have a short body.
#pragma once
#include <stdint.h>

namespace Font {

constexpr int W = 5;        // dots across one letter
constexpr int H = 7;        // dots down one letter
constexpr int ADV = W + 1;  // from one letter to the next, with a dot between

// One line of dots, line 0 at the top. Bit 4 is the left-most dot. A character
// with no drawing, or a line outside the letter, has no dots.
uint8_t row(char letter, int line);

// How wide `text` is when each dot is `scale` pixels across, without the empty
// dot after its last letter.
int width(const char* text, int scale = 1);

} // namespace Font
