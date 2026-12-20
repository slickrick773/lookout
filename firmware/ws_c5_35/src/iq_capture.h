#pragma once
// The C5's radio as a plain receiver: bursts of raw samples at a chosen frequency. Receive only,
// and the sender is switched off while it is tuned here. Wi-Fi is already up when this is used
// (Lookout's scans started it); spectrum_live.h borrows the radio between their turns.
//
// None of this is documented by Espressif. That it can be done on a C5, and the facts used here
// (the calls and their order, the fixed place the samples land, the layout of a sample, the
// filter's settings), come from 0ct0's SGT. WARHOG (github.com/0ct0sec/SGTWARHOG, MIT), whose
// filter figures come from ESPARGOS's esp-sdr notes. The code is Lookout's own.
//
// It holds for one version of Espressif's radio library: spectrum_radio.py stops the build if
// the library is any other.
//
// While a burst is taken (about 0.1 ms) the radio shuts everything else out of the memory from
// 0x40820000 to 0x40840000. take() must therefore be called with interrupts off, from a task
// whose stack lies outside that block.
#include <cstddef>
#include <cstdint>

namespace iq {
unsigned gainMost();                            // The highest gain step at this frequency.
void tune(unsigned mhz,unsigned gain);          // Then let it settle before take().
// `count` samples into the fixed place. False: some never arrived, and none is to be used.
bool take(std::size_t count);
// The last burst taken, copied out of the fixed place.
void keep(uint32_t* to,std::size_t count);
// One sample's two parts, each -512 to 511; a higher radio frequency turns the positive way.
// They come exchanged in the word, which undoes the mirror in the mixer.
inline void sample(uint32_t word,int& re,int& im) {
    re=static_cast<int32_t>(word<<12)>>22;im=static_cast<int32_t>(word<<22)>>22;
}
// Give the receiver's gain back to the radio library, before the radio goes back to a channel.
void release();
}
