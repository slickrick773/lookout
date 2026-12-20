#pragma once
#include <cstddef>
#include <cstdint>
#include "skateboard/core/remote_id.h"
#include <cstring>

// Wi-Fi broadcast Remote ID indicators. The caller supplies a management frame
// without its FCS. Recognize the vendor IE or NAN service descriptor in place;
// the evidence identifies an advertised service, not an aircraft or its position.
namespace skateboard::platform::esp32c5::remoteid {
// `messages` and `size`, where asked for: what it carries for core/remote_id.h, or null.
inline bool advertised(const uint8_t* frame, size_t length, const uint8_t** messages = nullptr, size_t* carried = nullptr) {
    if (messages) *messages = nullptr;
    if (!frame || length < 24) return false;
    if (frame[0] == 0x80) {
        constexpr uint8_t vendor[] = {0xFA, 0x0B, 0xBC, 0x0D};
        for (size_t at = 36; at + 2 <= length;) {
            const uint8_t type = frame[at], size = frame[at + 1];
            at += 2;
            if (size > length - at) return false;
            if (type == 221 && size >= sizeof vendor && !memcmp(frame + at, vendor, sizeof vendor)) {
                if (messages && carried && size > 5) { *messages = frame + at + 5; *carried = size - 5; }     // After a counter.
                return true;
            }
            at += size;
        }
    } else if (frame[0] == 0xD0) {
        constexpr uint8_t action[] = {0x04, 0x09, 0x50, 0x6F, 0x9A, 0x13};
        constexpr uint8_t service[] = {0x88, 0x69, 0x19, 0x9D, 0x92, 0x09};
        if (length < 30 || memcmp(frame + 24, action, sizeof action)) return false;
        for (size_t at = 30; at + 3 <= length;) {
            const uint8_t type = frame[at];
            const size_t size = frame[at + 1] | (size_t(frame[at + 2]) << 8);
            at += 3;
            if (size > length - at) return false;
            // NAN Service Descriptor: service ID, instance, requestor, control.
            if (type == 0x03 && size >= 9 && !memcmp(frame + at, service, sizeof service)) {
                // Control 0x10: nothing but the service's own information follows, its length, a counter, the messages.
                if (messages && carried && frame[at + 8] == 0x10 && size > 11 && size_t(frame[at + 9]) + 10 <= size && frame[at + 9] > 1) {
                    *messages = frame + at + 11; *carried = frame[at + 9] - 1;
                }
                return true;
            }
            at += size;
        }
    }
    return false;
}

// The same, told to whoever reads the messages.
inline bool heard(const uint8_t* frame, size_t length) {
    const uint8_t* messages = nullptr; size_t size = 0;
    if (!advertised(frame, length, &messages, &size)) return false;
    if (messages && core::remoteIdHeard()) core::remoteIdHeard()(frame + 10, messages, size);
    return true;
}

struct Observation { uint8_t address[6]; int8_t signal; uint8_t channel; };

// Only the serialized Wi-Fi callback writes. The scan owner reads/clears this
// buffer only after draining its admission gate.
struct Observations {
    static constexpr size_t capacity = 8;
    Observation rows[capacity]{};
    size_t count = 0;
    uint32_t over = 0;

    void add(const uint8_t address[6], int8_t signal, uint8_t channel) {
        size_t at = 0;
        while (at < count && memcmp(rows[at].address, address, 6)) ++at;
        if (at == capacity) { ++over; return; }
        if (at == count) {
            memcpy(rows[at].address, address, 6);
            ++count;
        }
        rows[at].signal = signal;
        rows[at].channel = channel;
    }
    void clear() { count = 0; over = 0; }
};
}
