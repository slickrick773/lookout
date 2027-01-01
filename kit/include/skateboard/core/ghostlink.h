#pragma once
// Core: the wire protocol of a wardriving bridge to a phone over Bluetooth LE (the GhostLink
// framing and the WarDriveGo command set, as the WardriveESP 1.6 contract has them). A board
// that speaks it shows up in the phone application as a node and streams the networks it has
// already heard.
//
// Brought on November 13, 2026 from an earlier bridge by the same author, where it was
// written and proven against the application on this board. Changed only so
// that it knows no chip: the security of a network is a word, and the product's name and the
// board's name are handed in. It holds no radio code: a platform's bridge does the Bluetooth.
//
// Pure: the service's numbers, the 12-byte frame, the bounded reassembly of a command across
// writes, the command grammar, one network as a line, the queue of lines waiting to go, and
// the cutting of a line to the negotiated packet size.
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <algorithm>

namespace skateboard::core::ghostlink {

constexpr size_t MAX_LINE = 384, MAX_CMD = 192, HEADER = 12;

// A compatibility sentinel, not a release number: the phone application keys what it offers off
// the exact value, and this one makes it never offer a firmware update.
constexpr const char* FW_VERSION = "99.99.99";
// The capabilities line sent on connect. `board` is the name the phone shows for the board:
// letters, digits and underscores. `bluetooth`: the board has Bluetooth devices to send, and
// answers the phone's switch to them (BLUETOOTH below).
// `classic`: a radio that hears Bluetooth Classic works for the board now. The contract (1.6.8) calls such a
// radio the board's co-processor and its mode `btc`; an application that knows it then asks with `coproc`.
inline size_t capsLine(char* out, size_t cap, const char* board, bool bluetooth = false, bool classic = false) {
    const int k = snprintf(out, cap, "WD:CAPS fw=%s chip=esp32c5 bands=2g,5g ota=0 bt=%u gps=0 cap=0 usb=0 board_name=%s %slink=ble",
                           FW_VERSION, bluetooth ? 1u : 0u, board, classic ? "coproc=btc " : "");
    if (k < 0 || size_t(k) >= cap) { if (cap) out[0] = 0; return 0; }
    return size_t(k);
}

// GhostLink service + characteristics (WardriveESP v1.6 contract).
constexpr const char* WD_SERVICE = "47686F73-7445-5350-4272-696467655376";
constexpr const char* WD_RX      = "0147686F-7374-4553-5042-726964675852"; // phone -> board
constexpr const char* WD_TX      = "0247686F-7374-4553-5042-726964675854"; // board -> phone (notify)
constexpr const char* WD_CTRL    = "0347686F-7374-4553-5042-72694C525443"; // phone -> board

// The name the board advertises: the product's word and the last three bytes of its address,
// in the order the address is written (not the order the Bluetooth host keeps it in).
inline void formatDeviceName(char* out, size_t cap, const char* product, const uint8_t mac[6]) {
    snprintf(out, cap, "%s-%02X%02X%02X", product, mac[3], mac[4], mac[5]);
}

// One network, as the wire format needs it.
struct Ap {
    uint8_t  mac[6]{};
    char     ssid[33]{};
    int8_t   rssi = 0;
    uint8_t  channel = 0;
    const char* auth = "OPEN";       // OPEN, WEP, WPA, WPA2, WPA3, WPA2_WPA3 or UNKNOWN.
    bool     hidden = false;
    uint32_t at = 0; // ms timestamp (lastSeen)
};

// Fresh-AP eligibility: at least 3 s after connect, and keep six lines free for
// control traffic.
inline bool apReady(uint32_t now, uint32_t connectedAt, unsigned freeLines) {
    return uint32_t(now - connectedAt) >= 3000 && freeLines >= 6;
}
constexpr uint32_t AP_FRESH_MS = 60000;

inline uint32_t u32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

// GhostLink frame: 'G','B',ver=1,type,status,flags,id(LE32),len(LE16),payload.
inline size_t frame(uint8_t* out, size_t cap, uint8_t type, uint32_t id,
                    const char* text, size_t n, uint8_t status = 0) {
    if (cap < HEADER || n > cap - HEADER || n > 65535) return 0;
    out[0] = 'G'; out[1] = 'B'; out[2] = 1; out[3] = type; out[4] = status; out[5] = 0;
    for (int i = 0; i < 4; ++i) out[6 + i] = uint8_t(id >> (8 * i));
    out[10] = uint8_t(n); out[11] = uint8_t(n >> 8);
    if (n) memcpy(out + HEADER, text, n);
    return HEADER + n;
}

// Reassembles one bounded command across GATT writes. Raw (unframed) writes are
// taken as a complete command line.
struct Command {
    char text[MAX_CMD + 1]{};
    size_t used = 0;
    uint32_t id = 1, at = 0;
    bool partial = false, framed = false;
    void reset() { used = 0; partial = false; text[0] = 0; }
    int accept(const uint8_t* p, size_t n, uint32_t now) { // -1 reject, 0 pending, 1 ready
        if (!p || !n) return -1;
        if (partial && uint32_t(now - at) > 3000) reset();
        const bool gb = n >= 2 && p[0] == 'G' && p[1] == 'B';
        if (gb) {
            if (n < HEADER || p[2] != 1 || p[3] != 1 || p[4] != 0 || (p[5] & ~3) ||
                size_t(p[10] | uint16_t(p[11]) << 8) != n - HEADER) { reset(); return -1; }
            const uint32_t next = u32(p + 6);
            const bool first = p[5] & 1, more = p[5] & 2;
            if (first) { reset(); id = next; }
            else if (partial) { if (id != next) { reset(); return -1; } }
            else if (more) { reset(); return -1; }
            else { reset(); id = next; }
            framed = true; p += HEADER; n -= HEADER;
            if (n > MAX_CMD - used) { reset(); return -1; }
            for (size_t i = 0; i < n; ++i)
                if (p[i] < 32 && p[i] != '\r' && p[i] != '\n' && p[i] != '\t') { reset(); return -1; }
            memcpy(text + used, p, n); used += n; text[used] = 0; partial = more; at = now;
            return more ? 0 : 1;
        }
        reset(); framed = false; id = 1;
        if (n > MAX_CMD) return -1;
        for (size_t i = 0; i < n; ++i)
            if (p[i] < 32 && p[i] != '\r' && p[i] != '\n' && p[i] != '\t') return -1;
        memcpy(text, p, n); used = n; text[n] = 0; return 1;
    }
};

// BLUETOOTH is the phone's switch between what it is sent: `mode` says which way, or KEEP to
// be told the mode. START carries WIFI when the command named Wi-Fi, BT when it named
// Bluetooth, and KEEP for a start in whatever mode the board is in.
// COPROC is the phone asking for the second radio's results, Bluetooth Classic here. Asking for a mode counts as
// asking too; the mode is not the phone's to change, and the answer says which it is.
enum Action { INVALID, START, STOP, IDENTITY, UNSUPPORTED, BLUETOOTH, COPROC };
enum Mode { KEEP, WIFI, BT };
struct ChannelFilter {
    bool enabled = false;
    uint8_t bits[32]{};
    bool allows(uint8_t ch) const { return ch && (!enabled || (bits[ch / 8] & (1u << (ch % 8)))); }
};
struct Parsed { Action action = INVALID; char name[32]{}; ChannelFilter channels; Mode mode = KEEP; };

// WarDriveGo command grammar. Never executes a prefix or multiple commands in
// one write.
inline Parsed parse(const char* input) {
    Parsed r;
    char s[MAX_CMD + 1];
    size_t n = strlen(input);
    if (n > MAX_CMD) return r;
    while (n && (input[n - 1] == '\n' || input[n - 1] == '\r' || input[n - 1] == ' ' || input[n - 1] == '\t')) --n;
    while (n && (*input == ' ' || *input == '\t')) { ++input; --n; }
    memcpy(s, input, n); s[n] = 0;
    if (strchr(s, '\n') || strchr(s, '\r')) return r;
    if (!strcmp(s, "wdstream start -wifi")) { r.action = START; r.mode = WIFI; }
    else if (!strcmp(s, "wdstream start -bt")) { r.action = START; r.mode = BT; }
    else if (!strcmp(s, "wdstream start") || !strcmp(s, "start"))
        r.action = START;
    else if (!strcmp(s, "bt on")) { r.action = BLUETOOTH; r.mode = BT; }
    else if (!strcmp(s, "bt off")) { r.action = BLUETOOTH; r.mode = WIFI; }
    else if (!strcmp(s, "bt")) r.action = BLUETOOTH;
    else if (!strcmp(s, "coproc") || !strcmp(s, "coproc mode btc") || !strcmp(s, "coproc mode wifi") || !strcmp(s, "coproc mode off")) r.action = COPROC;
    else if (!strncmp(s, "wdstream start -wifi -ch ", sizeof("wdstream start -wifi -ch ") - 1)) {
        const char* p = s + sizeof("wdstream start -wifi -ch ") - 1;
        if (!*p) return r;
        while (*p) {
            unsigned ch = 0, digits = 0;
            while (*p >= '0' && *p <= '9') { if (++digits > 3) return r; ch = ch * 10 + unsigned(*p++ - '0'); }
            if (!digits || !ch || ch > 196) return r;
            r.channels.bits[ch / 8] |= uint8_t(1u << (ch % 8));
            if (!*p) break;
            if (*p++ != ',' || !*p) return r;
        }
        r.channels.enabled = true; r.action = START; r.mode = WIFI;
    } else if (!strncmp(s, "iam ", 4) && (s[4] == 'a' || s[4] == 'i') && s[5] == ' ' && s[6]) {
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s + 6); *p; ++p)
            if (*p < 32 || *p > 126) return r;
        r.action = IDENTITY;
    } else if (!strcmp(s, "stop") || !strcmp(s, "wdstream stop"))
        r.action = STOP;
    else
        r.action = UNSUPPORTED;
    return r;
}

// Poll for a newly completed scan on a short cadence. The real provider returns
// no rows until its staging snapshot is ready; dedup happens on the phone by BSSID.
inline bool restartRound(bool done, uint32_t now, uint32_t at) { return done && uint32_t(now - at) >= 5000; }

inline size_t apLine(char* out, size_t cap, const Ap& a) {
    char mac[18], hex[65];
    snprintf(mac, sizeof mac, "%02X:%02X:%02X:%02X:%02X:%02X",
             a.mac[0], a.mac[1], a.mac[2], a.mac[3], a.mac[4], a.mac[5]);
    size_t n = 0; const char* h = "0123456789abcdef";
    while (n < 32 && a.ssid[n]) { const uint8_t c = a.ssid[n]; hex[n * 2] = h[c >> 4]; hex[n * 2 + 1] = h[c & 15]; ++n; }
    hex[n * 2] = 0;
    const int k = snprintf(out, cap,
        "WD:AP ts=%lu bssid=%s ssid_hex=%s rssi=%d ch=%u auth=%s hidden=%u\n",
        (unsigned long)a.at, mac, hex, int(a.rssi), unsigned(a.channel),
        a.auth ? a.auth : "UNKNOWN", (a.hidden || !n) ? 1u : 0u);
    if (k < 0 || size_t(k) >= cap) { if (cap) out[0] = 0; return 0; }
    return size_t(k);
}

// One Bluetooth device, as the wire format needs it. The contract's boards send these while
// they scan Bluetooth in place of Wi-Fi; a product that hears both sends them among its networks.
struct Bt {
    uint8_t  mac[6]{};               // As the address is written, most significant byte first.
    bool     random = false;
    int8_t   rssi = 0;
    char     name[32]{};             // Empty when it advertised none.
    bool     hasCompany = false;
    uint16_t company = 0;            // The maker number in its advertisement.
    bool     connectable = false;
    uint32_t at = 0;                 // ms timestamp (last heard)
    // Heard by Bluetooth Classic alone. It goes only to an application that asked (COPROC): one that does not know
    // the word would keep it as low energy.
    bool     classic = false;
    uint32_t deviceClass = 0x1F00;   // What it says it is; 0x1F00 is the standard's own "no kind given".
};

inline size_t btLine(char* out, size_t cap, const Bt& b) {
    char hex[2 * sizeof b.name + 1], mfg[5] = "";
    size_t n = 0; const char* h = "0123456789abcdef";
    while (n < sizeof b.name && b.name[n]) { const uint8_t c = b.name[n]; hex[n * 2] = h[c >> 4]; hex[n * 2 + 1] = h[c & 15]; ++n; }
    hex[n * 2] = 0;
    if (b.hasCompany && !b.classic) snprintf(mfg, sizeof mfg, "%04X", unsigned(b.company));
    char kind[40] = "";
    if (b.classic) snprintf(kind, sizeof kind, " kind=classic cod=%06lx src=coproc", (unsigned long)(b.deviceClass & 0xFFFFFF));
    const int k = snprintf(out, cap,
        "WD:BT ts=%lu mac=%02X:%02X:%02X:%02X:%02X:%02X type=%s rssi=%d name_hex=%s mfg=%s conn=%u%s\n",
        (unsigned long)b.at, b.mac[0], b.mac[1], b.mac[2], b.mac[3], b.mac[4], b.mac[5],
        b.random && !b.classic ? "random" : "public", int(b.rssi), hex, mfg, b.connectable && !b.classic ? 1u : 0u, kind);
    if (k < 0 || size_t(k) >= cap) { if (cap) out[0] = 0; return 0; }
    return size_t(k);
}

// A line in `oneIn` goes to a Bluetooth device while networks are flowing; `sinceLast` counts
// the lines sent since the last one that did.
inline bool btTurn(unsigned sinceLast, unsigned oneIn) { return oneIn && sinceLast + 1 >= oneIn; }

// Whether a pass to the phone waits for memory. A notification's buffers come from the same
// internal memory the radios ask for their own, and a line not yet sent is kept and loses
// nothing by waiting; so below the product's reserve the pass is left for the next. A reserve
// of nought never waits.
inline bool waitsForMemory(uint32_t freeBytes, uint32_t reserveBytes) { return reserveBytes && freeBytes < reserveBytes; }

// What follows the capabilities when a stream begins, and a switch of mode: the contract's
// lines for each mode.
inline const char* modeLine(bool bluetooth) { return bluetooth ? "WD:MODE mode=bt\n" : "WD:MODE mode=wifi\n"; }
inline const char* beginLine(bool bluetooth) {
    return bluetooth ? "WD:BEGIN type=bt interval=0 channel=auto\n" : "WD:BEGIN type=wifi interval=0 channel=auto\n";
}
// With only Bluetooth going to the phone, the count the contract gives after each window of
// 10 s: devices sent in it, windows so far, and devices the bridge itself let go of.
constexpr uint32_t BT_WINDOW_MS = 10000;
inline size_t btStatusLine(char* out, size_t cap, uint32_t devices, uint32_t windows, uint32_t dropped) {
    const int k = snprintf(out, cap, "WD:STATUS bt=%lu scans=%lu dropped=%lu\n",
                           (unsigned long)devices, (unsigned long)windows, (unsigned long)dropped);
    if (k < 0 || size_t(k) >= cap) { if (cap) out[0] = 0; return 0; }
    return size_t(k);
}

// The second radio's state, to an application that asked: on asking, and every COPROC_MS while it stays. `n`
// devices since the last such line, `total` since it asked. `heard`: that radio works for the board now.
constexpr uint32_t COPROC_MS = 15000;
inline size_t coprocLine(char* out, size_t cap, bool heard, uint32_t n, uint32_t total) {
    const int k = snprintf(out, cap, "WD:COPROC mode=btc state=%s n=%lu total=%lu dropped=0 fw=%s\n", heard ? "scan" : "idle",
                           (unsigned long)n, (unsigned long)total, FW_VERSION);
    if (k < 0 || size_t(k) >= cap) { if (cap) out[0] = 0; return 0; }
    return size_t(k);
}

struct Line { char text[MAX_LINE]{}; uint16_t len = 0, offset = 0; uint8_t type = 3, status = 0; uint32_t id = 1; };
struct Outbox {
    static constexpr unsigned CAP = 12;
    Line lines[CAP];
    unsigned head = 0, count = 0;
    uint32_t dropped = 0;
    void clear() { head = count = 0; }
    bool put(const char* text, uint32_t id = 1, uint8_t type = 3, uint8_t status = 0) {
        const size_t n = strlen(text);
        if (count == CAP || n >= MAX_LINE) { ++dropped; return false; }
        Line& l = lines[(head + count) % CAP];
        memcpy(l.text, text, n + 1); l.len = n; l.offset = 0; l.id = id; l.type = type; l.status = status; ++count;
        return true;
    }
    Line* front() { return count ? &lines[head] : nullptr; }
    void pop() { if (count) { head = (head + 1) % CAP; --count; } }
    unsigned free() const { return CAP - count; }
};

// Notifications obey the negotiated ATT MTU, including the GhostLink header.
inline size_t packet(const Line& l, unsigned mtu, uint8_t* out, size_t cap, size_t& consumed) {
    consumed = 0;
    const size_t att = mtu > 3 ? std::min<size_t>(mtu - 3, cap) : 0;
    if (att <= HEADER || l.offset > l.len) return 0;
    consumed = std::min<size_t>(l.len - l.offset, att - HEADER);
    return frame(out, cap, l.type, l.id, l.text + l.offset, consumed, l.status);
}

// On a control change, finish only a line already partly transmitted; never
// splice a new message into an incomplete record at the receiver.
inline void discardUnsent(Outbox& q) {
    if (q.count && q.front()->offset) q.count = 1;
    else q.clear();
}

} // namespace skateboard::core::ghostlink
