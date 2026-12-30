#pragma once
// The short names Arduino.h makes macros of, for a desk test of what the handheld draws and reads with. There a helper
// called `word`, kept in a variable, was passed by: word(4) was Arduino's own and gave 4 back. The board's build said nothing
// of it; the desk's stops at a helper that is never used. Include this first: what comes after it is compiled as it is on the board.
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>
inline uint16_t makeWord(uint16_t w) {return w;}
inline uint16_t makeWord(uint8_t high,uint8_t low) {return static_cast<uint16_t>(high<<8|low);}
#define word(...) makeWord(__VA_ARGS__)
#define bit(b) (1UL<<(b))
#define sq(x) ((x)*(x))
#define radians(deg) ((deg)*0.017453292519943295)
#define degrees(rad) ((rad)*57.29577951308232)
#define constrain(amt,low,high) ((amt)<(low)?(low):((amt)>(high)?(high):(amt)))
#define lowByte(w) ((uint8_t)((w)&0xff))
#define highByte(w) ((uint8_t)((w)>>8))
#define bitRead(value,bit) (((value)>>(bit))&0x01)
#define bitSet(value,bit) ((value)|=(1UL<<(bit)))
#define bitClear(value,bit) ((value)&=~(1UL<<(bit)))
