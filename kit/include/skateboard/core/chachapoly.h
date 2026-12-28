#pragma once
// ChaCha20-Poly1305 (RFC 8439): bytes locked with a key, and a check of sixteen bytes over them and over
// some that go in the clear beside them. One call locks, one opens. No allocation, no clock, no hardware:
// the same on every chip and at the desk.
//
// Derived from Mbed TLS 3.6.7 (library/chacha20.c, poly1305.c and chachapoly.c),
// Copyright The Mbed TLS Contributors, SPDX-License-Identifier: Apache-2.0 OR GPL-2.0-or-later, used here
// under Apache 2.0. Changed: put in one header under this project's names, so that it does not meet the
// Mbed TLS a chip's own libraries carry; whole messages only, with no contexts or states; and a message is
// checked before any of it is opened, where the original opened first and wiped after.
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace skateboard::core::chachapoly {
constexpr std::size_t keySize = 32, nonceSize = 12, tagSize = 16;

namespace detail {
inline uint32_t get(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
inline void put(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (8 * i)); }
inline uint32_t turn(uint32_t v, int by) { return v << by | v >> (32 - by); }
// Cleared so that the compiler does not leave it out for being the last use.
inline void wipe(void* p, std::size_t n) { volatile uint8_t* b = static_cast<volatile uint8_t*>(p); while (n--) *b++ = 0; }
inline void quarter(uint32_t* s, int a, int b, int c, int d) {
    s[a] += s[b]; s[d] = turn(s[d] ^ s[a], 16);
    s[c] += s[d]; s[b] = turn(s[b] ^ s[c], 12);
    s[a] += s[b]; s[d] = turn(s[d] ^ s[a], 8);
    s[c] += s[d]; s[b] = turn(s[b] ^ s[c], 7);
}
struct Poly {
    uint32_t r[4], s[4], acc[5];
    explicit Poly(const uint8_t key[32]) {
        r[0] = get(key) & 0x0FFFFFFFu; r[1] = get(key + 4) & 0x0FFFFFFCu; r[2] = get(key + 8) & 0x0FFFFFFCu; r[3] = get(key + 12) & 0x0FFFFFFCu;
        for (int i = 0; i < 4; ++i) s[i] = get(key + 16 + 4 * i);
        for (uint32_t& a : acc) a = 0;
    }
    ~Poly() { wipe(this, sizeof *this); }
    void block(const uint8_t* in) {
        const uint32_t rs1 = r[1] + (r[1] >> 2), rs2 = r[2] + (r[2] >> 2), rs3 = r[3] + (r[3] >> 2);
        uint64_t d0 = uint64_t(get(in)) + acc[0], d1 = uint64_t(get(in + 4)) + acc[1] + (d0 >> 32);
        uint64_t d2 = uint64_t(get(in + 8)) + acc[2] + (d1 >> 32), d3 = uint64_t(get(in + 12)) + acc[3] + (d2 >> 32);
        const uint32_t a0 = uint32_t(d0), a1 = uint32_t(d1), a2 = uint32_t(d2), a3 = uint32_t(d3);
        uint32_t a4 = acc[4] + uint32_t(d3 >> 32) + 1;                         // Every block here is whole: padded with noughts, its length said at the end.
        const auto by = [](uint32_t a, uint32_t b) { return uint64_t(a) * b; };
        d0 = by(a0, r[0]) + by(a1, rs3) + by(a2, rs2) + by(a3, rs1);
        d1 = by(a0, r[1]) + by(a1, r[0]) + by(a2, rs3) + by(a3, rs2) + by(a4, rs1);
        d2 = by(a0, r[2]) + by(a1, r[1]) + by(a2, r[0]) + by(a3, rs3) + by(a4, rs2);
        d3 = by(a0, r[3]) + by(a1, r[2]) + by(a2, r[1]) + by(a3, r[0]) + by(a4, rs3);
        a4 *= r[0];
        d1 += d0 >> 32; d2 += d1 >> 32; d3 += d2 >> 32;
        a4 += uint32_t(d3 >> 32);
        uint64_t d = uint64_t(uint32_t(d0)) + (a4 >> 2) + (a4 & 0xFFFFFFFCu);
        a4 &= 3;
        acc[0] = uint32_t(d); d = uint64_t(uint32_t(d1)) + (d >> 32);
        acc[1] = uint32_t(d); d = uint64_t(uint32_t(d2)) + (d >> 32);
        acc[2] = uint32_t(d); d = uint64_t(uint32_t(d3)) + (d >> 32);
        acc[3] = uint32_t(d); acc[4] = uint32_t(uint64_t(a4) + (d >> 32));
    }
    void padded(const uint8_t* in, std::size_t n) {
        for (; n >= 16; n -= 16, in += 16) block(in);
        if (n) { uint8_t last[16]{}; std::memcpy(last, in, n); block(last); }
    }
    void finish(uint8_t tag[16]) {
        uint32_t g[4]; uint64_t d = 5;
        for (int i = 0; i < 4; ++i) { d += acc[i]; g[i] = uint32_t(d); d >>= 32; }
        const uint32_t over = uint32_t(0) - ((acc[4] + uint32_t(d)) >> 2);     // All ones if the sum is past the prime.
        d = 0;
        for (int i = 0; i < 4; ++i) { d += uint64_t((acc[i] & ~over) | (g[i] & over)) + s[i]; put(tag + 4 * i, uint32_t(d)); d >>= 32; }
    }
};
}   // namespace detail

// One block of the key's stream: 64 bytes that tell nothing of the key. Also how one key gives others.
inline void block(const uint8_t key[keySize], const uint8_t nonce[nonceSize], uint32_t counter, uint8_t out[64]) {
    uint32_t first[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574}, now[16];
    for (int i = 0; i < 8; ++i) first[4 + i] = detail::get(key + 4 * i);
    first[12] = counter;
    for (int i = 0; i < 3; ++i) first[13 + i] = detail::get(nonce + 4 * i);
    std::memcpy(now, first, sizeof now);
    for (int i = 0; i < 10; ++i) {
        detail::quarter(now, 0, 4, 8, 12); detail::quarter(now, 1, 5, 9, 13); detail::quarter(now, 2, 6, 10, 14); detail::quarter(now, 3, 7, 11, 15);
        detail::quarter(now, 0, 5, 10, 15); detail::quarter(now, 1, 6, 11, 12); detail::quarter(now, 2, 7, 8, 13); detail::quarter(now, 3, 4, 9, 14);
    }
    for (int i = 0; i < 16; ++i) detail::put(out + 4 * i, now[i] + first[i]);
    detail::wipe(now, sizeof now); detail::wipe(first, sizeof first);
}
namespace detail {
inline void stream(const uint8_t* key, const uint8_t* nonce, const uint8_t* in, std::size_t n, uint8_t* out) {
    uint8_t mask[64];
    for (uint32_t counter = 1; n; ++counter) {
        block(key, nonce, counter, mask);
        const std::size_t now = n < 64 ? n : 64;
        for (std::size_t i = 0; i < now; ++i) out[i] = uint8_t(in[i] ^ mask[i]);
        in += now; out += now; n -= now;
    }
    wipe(mask, sizeof mask);
}
inline void check(const uint8_t* key, const uint8_t* nonce, const uint8_t* beside, std::size_t besideSize, const uint8_t* locked, std::size_t n, uint8_t* tag) {
    uint8_t once[64];
    block(key, nonce, 0, once);
    Poly poly(once);
    wipe(once, sizeof once);
    poly.padded(beside, besideSize);
    poly.padded(locked, n);
    uint8_t sizes[16]{};
    put(sizes, uint32_t(besideSize)); put(sizes + 8, uint32_t(n));             // Frames: neither is ever past four bytes' count.
    poly.block(sizes);
    poly.finish(tag);
}
}   // namespace detail

// `n` bytes locked into `out` (which may be `in`), and the check over them and over `beside`. The same key must
// never lock two things with the same nonce: what is under both could then be worked out.
inline void seal(const uint8_t key[keySize], const uint8_t nonce[nonceSize], const uint8_t* beside, std::size_t besideSize, const uint8_t* in, std::size_t n, uint8_t* out, uint8_t tag[tagSize]) {
    detail::stream(key, nonce, in, n, out);
    detail::check(key, nonce, beside, besideSize, out, n, tag);
}
// True and opened into `out` only if every byte, and those beside it, are as they were locked. Otherwise `out` is not touched.
inline bool open(const uint8_t key[keySize], const uint8_t nonce[nonceSize], const uint8_t* beside, std::size_t besideSize, const uint8_t* in, std::size_t n, const uint8_t tag[tagSize], uint8_t* out) {
    uint8_t is[tagSize];
    detail::check(key, nonce, beside, besideSize, in, n, is);
    uint8_t wrong = 0;                                                          // Every byte looked at whatever the first says, so the time taken tells nothing.
    for (std::size_t i = 0; i < tagSize; ++i) wrong = uint8_t(wrong | (is[i] ^ tag[i]));
    if (wrong) return false;
    detail::stream(key, nonce, in, n, out);
    return true;
}
}   // namespace skateboard::core::chachapoly
