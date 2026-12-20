#pragma once
#include <cstddef>
#include <cstdint>
// Short tones for a small speaker: what to play, and the samples for it.
//
// Pure: no clock, no driver, no floating point and no table. A product hands a
// pattern and a volume to a ToneGenerator and takes 16-bit stereo frames from
// it; a platform's output (for example platform/esp32-c5/tone_out.h) writes
// those to the speaker.
namespace skateboard::core {

struct ToneStep {
    uint16_t hz;   // 0 is silence
    uint16_t ms;
};
struct TonePattern {
    const ToneStep* steps = nullptr;
    uint8_t count = 0;
};

// Four patterns that sound different from one another, so the ear can tell
// which it was without the screen.
inline constexpr ToneStep alertSteps[] = {{1760, 90}, {0, 60}, {1760, 90}, {0, 60}, {2349, 180}};
inline constexpr ToneStep warnSteps[] = {{1319, 110}, {0, 70}, {1319, 110}};
inline constexpr ToneStep noticeSteps[] = {{1319, 90}};
inline constexpr ToneStep clickSteps[] = {{2000, 10}};
inline constexpr TonePattern alertTone{alertSteps, 5};
inline constexpr TonePattern warnTone{warnSteps, 3};
inline constexpr TonePattern noticeTone{noticeSteps, 1};
inline constexpr TonePattern clickTone{clickSteps, 1};

// A hunt: one short beep after another, closer together and higher as a level from 0 to 100
// rises, the way a counter clicks faster near its source. The gap between beeps runs from
// 1.2 s at nothing to 0.12 s at full; the pitch from 700 Hz to 2700 Hz.
constexpr uint16_t huntGapMs(int level) { return static_cast<uint16_t>(1200 - 1080 * (level < 0 ? 0 : level > 100 ? 100 : level) / 100); }
constexpr uint16_t huntHz(int level) { return static_cast<uint16_t>(700 + 20 * (level < 0 ? 0 : level > 100 ? 100 : level)); }
constexpr uint16_t huntBeepMs = 35;

// The length of a pattern in milliseconds.
constexpr uint32_t toneLengthMs(TonePattern p) {
    uint32_t ms = 0;
    for (uint8_t i = 0; i < p.count; ++i) ms += p.steps[i].ms;
    return ms;
}

class ToneGenerator {
public:
    // peak: the largest sample value at volume 100. The caller knows what its
    // amplifier takes without clipping.
    explicit ToneGenerator(uint32_t sampleRate, int16_t peak = 6000) : rate_(sampleRate ? sampleRate : 1), peak_(peak) {}

    // volume: 0 to 100. The loudness follows its square, so each step of ten
    // is heard as a step. A pattern started while another plays replaces it.
    void start(TonePattern pattern, uint8_t volume) {
        const uint32_t v = volume > 100 ? 100 : volume;
        pattern_ = pattern;
        amplitude_ = static_cast<int32_t>(peak_) * static_cast<int32_t>(v * v) / 10000;
        step_ = 0; at_ = 0; phase_ = 0;
        if (!pattern.steps || !pattern.count || !amplitude_) pattern_ = {};
    }
    void stop() { pattern_ = {}; }
    bool playing() const { return step_ < pattern_.count; }

    // Fills up to `frames` stereo frames (left, right, the same) and says how
    // many it wrote; fewer than asked for, or none, once the pattern has ended.
    std::size_t fill(int16_t* stereo, std::size_t frames) {
        std::size_t n = 0;
        while (n < frames && playing()) {
            const ToneStep s = pattern_.steps[step_];
            const uint32_t length = static_cast<uint32_t>(s.ms) * rate_ / 1000;
            if (at_ >= length) { ++step_; at_ = 0; phase_ = 0; continue; }
            int32_t sample = 0;
            if (s.hz) {
                // A parabola through the sine's zeroes and peaks: close enough for a beep,
                // and whole-number arithmetic. Phase runs 0..65535 a cycle.
                const int32_t x = static_cast<int32_t>(phase_ >> 16) - 32768;           // -32768..32767
                const int32_t ax = x < 0 ? -x : x;
                const int32_t wave = static_cast<int32_t>((static_cast<int64_t>(x) * (32768 - ax)) >> 13);   // about -32768..32767
                // Ramp in and out over 4 ms so a step does not start or end with a click.
                const uint32_t ramp = rate_ / 250 ? rate_ / 250 : 1, left = length - at_;
                const uint32_t edge = at_ < left ? at_ : left;
                const int32_t gain = edge >= ramp ? amplitude_ : static_cast<int32_t>(static_cast<int64_t>(amplitude_) * edge / ramp);
                sample = wave * gain / 32768;
                phase_ += static_cast<uint32_t>((static_cast<uint64_t>(s.hz) << 32) / rate_);
            }
            stereo[2 * n] = stereo[2 * n + 1] = static_cast<int16_t>(sample);
            ++n; ++at_;
        }
        return n;
    }

private:
    uint32_t rate_;
    int16_t peak_;
    TonePattern pattern_{};
    int32_t amplitude_ = 0;
    uint8_t step_ = 0;
    uint32_t at_ = 0, phase_ = 0;
};

} // namespace skateboard::core
