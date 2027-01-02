// The ESP32-S31-Zero as a radio node for Bluetooth, and for Bluetooth alone: low energy and Classic. It sweeps no
// Wi-Fi. It says Hello on the meeting channel, takes the word of the board that manages it, listens in passes of
// three seconds, and at a visit between two passes hands over what is due. The frames are Skateboard's
// (core/node_link.h).
//
// Low energy: each advertisement is read field by field into Core's own record, and which devices are due is
// src/ble_relay.h's, as on a C5 node. It asks or only listens as its board says (PASSIVE SCAN).
//
// Classic: a Classic device says nothing unasked, so there is no listening for one. Told to (SKIMMER SEARCH on the
// board that manages it), every third pass is an inquiry of five seconds with the low energy scan at half its time
// beside it. An inquiry transmits, to everyone, with nothing of this board's in it. What answers is handed over: the
// address, the class, the level, and a name if the answer carried one. Every
// device that answered without its whole name is then asked for it, one after another (src/classic_names.h): a short
// contact with that device and nothing more; none is paired or connected with for anything else. Espressif's host
// would ask by itself after an inquiry that ran its length, for as long as it took, so the inquiry is begun for ten
// seconds and always called off at five, and a cancelled one asks nobody (bta_dm_act.c, bta_dm_search_cancel,
// ESP-IDF 6.1): who is asked, how often and for how long is this program's. This board answers no inquiry and takes no connection. With no
// board to work for it never inquires. While its board has FIND open on a Classic device every pass is an inquiry,
// ended once that device has answered, and no names are asked (src/classic_seek.h).
//
// Its owner's key is given by cable, as a C5 node's is (src/pairing.h, tools/pair.py): with one it says and takes
// nothing unlocked. And it takes a new image of itself by radio (docs/NODE_UPDATES.md); node_update_s31.h is this
// chip's part. The cable carries counts only, never a name or an address.
#include <cstdio>
#include <cstring>
#include <atomic>
#include <algorithm>
#include <new>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_wifi.h"
#include "esp32-s31/node_radio.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include "esp_system.h"
#include "soc/soc_caps.h"
#include "nvs_flash.h"
#include "freertos/semphr.h"
#include <unistd.h>
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_gap_ble_api.h"
#include "skateboard/core/node_link.h"
#include "skateboard/core/sightings.h"
#include "skateboard/core/ble_heard.h"
#include "skateboard/core/classic_heard.h"
#include "skateboard/core/remote_id.h"
#include "ble_relay.h"
#include "card_put.h"
#include "classic_names.h"
#include "classic_seek.h"
#include "drone_relay.h"
#include "node_update_key.h"
#include "node_update_s31.h"
#include "node_kept_handheld.h"
#include "node_board_choice.h"
#include "pairing_run.h"
#include "driver/temperature_sensor.h"

namespace nodelink = skateboard::core::nodelink;

static constexpr uint8_t network = 0;                  // Open: any Lookout handheld takes it.
// Which board this is: 1 and 2 are the C5 nodes (the XIAO, the T-Dongle); 3 is the ESP32-S31-Zero. A node takes
// only an image made for its own board.
#define S31_NODE_BOARD 3
#ifndef S31_NODE_BUILD
#define S31_NODE_BUILD 3114                            // 3114: while its board has FIND on a Classic device it inquires in every pass, each until that device answers (src/classic_seek.h). 3113: a frame in the clear is refused by the name in it too, and a fetch has a limit in all. 3112: it hands on what a drone says of itself by Bluetooth (src/drone_relay.h). 3108: Bluetooth only, Classic too, and it can be paired. Not a C5 node's number: no C5 image is ever newer.
#endif
#define S31_TEXT_OF(x) #x
#define S31_TEXT(x) S31_TEXT_OF(x)
// What tools/node_image.py reads out of a built image, so that what it signs is what the image is.
extern const char nodeImageMark[];
const char nodeImageMark[] = "LOOKOUT-NODE-IMAGE build=" S31_TEXT(S31_NODE_BUILD) " board=" S31_TEXT(S31_NODE_BOARD);
// Whose program this is, for which board and from which commit: what the installer page and web/flasher/assemble.py look for.
extern const char imageMark[];
const char imageMark[] = "LOOKOUT-IMAGE kind=s31zero build=" LOOKOUT_BUILD;
static constexpr uint16_t nodeBuild = S31_NODE_BUILD;
static uint8_t nodeId[3];

static uint32_t ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }
static void rest(uint32_t milliseconds) { vTaskDelay(pdMS_TO_TICKS(milliseconds ? milliseconds : 1)); }

// --- The link: ESP-NOW, Skateboard's for this chip (platform/esp32-s31/node_radio.h).
using Radio = skateboard::platform::esp32s31::NodeRadio;
static std::atomic<uint32_t> assignsHeard{0};
static portMUX_TYPE guard = portMUX_INITIALIZER_UNLOCKED;
static nodelink::Plan asked; static uint8_t askedFrom[6]; static bool askedNew = false;
// A board's standing, as last said to this node: weighed at the end of a visit, before any Assign (from build 3107).
// A standing said: one place for this node's own board's and one for any other's, so that neither puts the other
// out within a visit. Whose board it is the loop says at the start of each visit (ownBoard).
static uint8_t standingSaid[2] = {0, 0}, standingFrom[2][6]; static std::atomic<bool> standingNew[2] = {{false}, {false}}; static std::atomic<uint32_t> standingsHeard{0};
static uint8_t ownBoard[6]; static std::atomic<bool> ownBoardHeld{false}; static std::atomic<uint32_t> assignsElse{0};
static lookout::classicseek::Seek seek;             // FIND's device, as its board last said (src/classic_seek.h). Under `guard`.
static bool seeks(uint32_t now) { portENTER_CRITICAL(&guard); const bool on = seek.on(now); portEXIT_CRITICAL(&guard); return on; }
static nodelink::Offer offered; static uint8_t offeredFrom[6]; static bool offeredNew = false;   // An image on offer, acted on in the loop.

// The owner's key, given by cable, as on a C5 node. The loop alone has this.
namespace paired {
static void say(const char *line) { printf("\n%s\n", line); fflush(stdout); }
static lookout::pairing::Run<Radio> run(lookout::pairing::Kind::Node, say);
// With no driver installed ESP-IDF 6.1's read of this port never waits and gives a byte at a time; told not to block it
// gives nothing at all (usb_serial_jtag_vfs.c).
static void cable() {
    static char text[lookout::pairing::wordMost]; static lookout::cardput::Lines lines(text, sizeof text);
    uint8_t in[64];
    for (int turn = 0; turn < 1024; ++turn) {
        const ssize_t got = ::read(STDIN_FILENO, in, sizeof in);
        if (got <= 0) break;
        for (ssize_t i = 0; i < got; ++i) {
            if (lines.byte(in[i]) != lookout::cardput::Lines::Got::Line) continue;
            if (run.heard(lines.text(), lines.size())) run.step(ms());
            lookout::pairing::wipe(text, sizeof text);
        }
    }
    lookout::pairing::wipe(in, sizeof in);
}
}
// A wait in which the cable is heard.
static void wait(uint32_t milliseconds) {
    const uint32_t from = ms();
    do { paired::cable(); const uint32_t gone = ms() - from; if (gone >= milliseconds) return; rest(std::min<uint32_t>(40, milliseconds - gone)); } while (true);
}

static void received(const uint8_t *frame, size_t length, int8_t, const uint8_t from[6]) {
    nodelink::Header header;
    if (!nodelink::read(frame, length, network, header)) return;
    if (header.kind != nodelink::Assign && header.kind != nodelink::Update && header.kind != nodelink::Standing && header.kind != nodelink::Lend) return;
    const bool mine = !memcmp(header.node, nodeId, 3), everyone = header.node[0] == 0xFF && header.node[1] == 0xFF && header.node[2] == 0xFF;
    if (header.kind == nodelink::Standing) {                  // A board's standing: the loop weighs it against the board this node has.
        nodelink::StandingNow now;
        if ((!mine && !everyone) || !nodelink::readStanding(frame, length, now)) return;
        const int which = ownBoardHeld.load() && !memcmp(from, ownBoard, 6) ? 0 : 1;
        portENTER_CRITICAL(&guard); standingSaid[which] = now.standing; memcpy(standingFrom[which], from, 6); standingNew[which] = true; portEXIT_CRITICAL(&guard);
        standingsHeard.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (header.kind == nodelink::Update) {                    // An image on offer: to this node by name, never to all.
        nodelink::Offer offer;
        if (!mine || !nodelink::readUpdate(frame, length, offer)) return;
        portENTER_CRITICAL(&guard); offered = offer; memcpy(offeredFrom, from, 6); offeredNew = true; portEXIT_CRITICAL(&guard);
        return;
    }
    if (header.kind == nodelink::Lend) {                      // Which Classic device its own board is finding: to this node by name, from no other board.
        nodelink::LendAsk ask;
        if (!mine || !ownBoardHeld.load() || memcmp(from, ownBoard, 6) || !nodelink::readLend(frame, length, ask)) return;
        portENTER_CRITICAL(&guard); seek.asked(ask, ms()); portEXIT_CRITICAL(&guard);
        return;
    }
    nodelink::Plan read;
    if ((!mine && !everyone) || !nodelink::readAssign(frame, length, read) || (!read.count && !read.bluetooth)) return;
    // With a board of its own, another board's plan is not kept: it would take the place of its own board's.
    if (ownBoardHeld.load() && memcmp(from, ownBoard, 6)) { assignsElse.fetch_add(1, std::memory_order_relaxed); return; }
    portENTER_CRITICAL(&guard); asked = read; memcpy(askedFrom, from, 6); askedNew = true; portEXIT_CRITICAL(&guard);
    assignsHeard.fetch_add(1, std::memory_order_relaxed);
}
namespace core = skateboard::core;
// --- Bluetooth.
namespace blue {
using Sighting = core::DeviceKind::Sighting;
constexpr size_t passMost = 256, queueMost = 256;
static Sighting *heard = nullptr; static char (*names)[core::bleNameMost + 1] = nullptr; static bool *fromData = nullptr;
static size_t kept = 0;
static core::BleHeard *queue = nullptr, *sending = nullptr; static size_t queued = 0;
static SemaphoreHandle_t lock = nullptr;
static lookout::BleRelay relay;
static std::atomic<bool> role{false};
static bool made = false, scanning = false;
static uint32_t passes = 0, reports = 0, over = 0, queueOver = 0, dueTotal = 0, sent = 0, lastKept = 0, scanRefused = 0;

static uint16_t baseService(const uint8_t *uuid) {
    static constexpr uint8_t base[12] = {0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10, 0x00, 0x00};
    if (memcmp(uuid, base, sizeof base) || uuid[14] || uuid[15]) return 0;
    return static_cast<uint16_t>(uuid[12] | uuid[13] << 8);
}
static void field(Sighting &h, size_t at, uint8_t type, const uint8_t *data, size_t size) {
    if ((type == 0x09 || (type == 0x08 && !names[at][0])) && size) {
        size_t n = 0; for (; n < size && n < sizeof names[at] - 1; ++n) names[at][n] = static_cast<char>(data[n]);
        names[at][n] = 0; h.shortenedName = type == 0x08;
    } else if (type == 0xFF && size >= 2) {
        h.company = static_cast<uint16_t>(data[0] | data[1] << 8);
        h.makerData = core::bleMakerData(h.company, data + 2, size - 2);
    } else if (type == 0x16 && size >= 2) {
        const uint16_t uuid = static_cast<uint16_t>(data[0] | data[1] << 8);
        core::bleService(h, fromData[at], uuid, true);
        if (size >= 3) core::bleServiceData(h, uuid, data[2]);
        if (uuid == 0xFFFA) core::remoteIdFromService(h.address, data + 2, size - 2);        // What a drone says of itself: to drones::relay.
    } else if ((type == 0x02 || type == 0x03) && size >= 2 && size % 2 == 0) {
        for (size_t n = 0; n < size; n += 2) core::bleService(h, fromData[at], static_cast<uint16_t>(data[n] | data[n + 1] << 8), false);
    } else if ((type == 0x06 || type == 0x07) && size >= 16 && size % 16 == 0) {
        for (size_t n = 0; n < size; n += 16) core::bleService(h, fromData[at], baseService(data + n), false);
    } else if (type == 0x21 && size >= 16) {
        core::bleService(h, fromData[at], baseService(data), true);
    }
}
static void fields(Sighting &h, size_t at, const uint8_t *data, size_t length) {   // A run of fields: a length, a type, then the field.
    for (size_t i = 0; i + 1 < length;) {
        const uint8_t n = data[i];
        if (!n || i + 1 + n > length) break;
        field(h, at, data[i + 1], data + i + 2, n - 1);
        i += 1 + n;
    }
}
// What the host has said it did, for the loop to wait on.
static std::atomic<bool> scanOn{false}, paramsSet{false}, inquiring{false};
static void onLe(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *p) {
    if (event == ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT) { paramsSet = p->scan_param_cmpl.status == ESP_BT_STATUS_SUCCESS; return; }
    if (event == ESP_GAP_BLE_SCAN_START_COMPLETE_EVT) { scanOn = p->scan_start_cmpl.status == ESP_BT_STATUS_SUCCESS; return; }
    if (event == ESP_GAP_BLE_SCAN_STOP_COMPLETE_EVT) { scanOn = false; return; }
    if (event != ESP_GAP_BLE_SCAN_RESULT_EVT || p->scan_rst.search_evt != ESP_GAP_SEARCH_INQ_RES_EVT || !role) return;
    const auto &d = p->scan_rst;
    const int8_t signal = static_cast<int8_t>(d.rssi < -127 ? -127 : d.rssi > 127 ? 127 : d.rssi);
    xSemaphoreTake(lock, portMAX_DELAY);
    ++reports;
    size_t at = 0; const size_t count = kept;
    while (at < count && memcmp(heard[at].address, d.bda, 6)) ++at;
    if (at == count) {
        if (count >= passMost) { ++over; xSemaphoreGive(lock); return; }
        Sighting &fresh = heard[at];
        fresh = Sighting{};
        memcpy(fresh.address, d.bda, 6); names[at][0] = 0; fresh.name = names[at];
        fresh.randomAddress = d.ble_addr_type == BLE_ADDR_TYPE_RANDOM || d.ble_addr_type == BLE_ADDR_TYPE_RPA_RANDOM;
        fresh.company = core::noCompany; fresh.makerData = 0xFFFF; fresh.service = 0; fromData[at] = false;
        fresh.signal = signal;
        ++kept;
    }
    Sighting &h = heard[at];
    if (core::bleSignalAvailable(signal)) h.signal = signal;
    if (d.ble_evt_type == ESP_BLE_EVT_CONN_ADV || d.ble_evt_type == ESP_BLE_EVT_CONN_DIR_ADV) h.connectable = true;
    const size_t said = std::min<size_t>(d.adv_data_len, sizeof d.ble_adv), answered = std::min<size_t>(d.scan_rsp_len, sizeof d.ble_adv - said);
    fields(h, at, d.ble_adv, said); fields(h, at, d.ble_adv + said, answered);   // The host puts a scan response after its advertisement.
    xSemaphoreGive(lock);
}
// Classic devices that answered since the last visit that handed them over, each once.
constexpr size_t classicMost = 64;
static core::ClassicHeard *classic = nullptr; static size_t classicKept = 0;
static uint32_t inquiries = 0, inquiryRefused = 0, inquiryStuck = 0, answers = 0, classicOver = 0, classicSent = 0;
static lookout::ClassicNames whoSaid;                             // Under `lock`, as the table is.
static std::atomic<bool> asking{false}; static uint8_t askedOf[6]{};
static uint32_t namesAsked = 0, namesSaid = 0, namesRefused = 0, namesLate = 0, askLongest = 0, noAddress = 0;
static void onClassic(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *p) {
    if (event == ESP_BT_GAP_READ_REMOTE_NAME_EVT) {
        const auto &r = p->read_rmt_name;
        const size_t length = strnlen(reinterpret_cast<const char *>(r.rmt_name), sizeof r.rmt_name);
        xSemaphoreTake(lock, portMAX_DELAY);
        // Whoever it is of: the address in the answer is the host's, and the one asked is the one it was put to.
        if (r.stat == ESP_BT_STATUS_SUCCESS && length) {
            ++namesSaid; whoSaid.said(askedOf, reinterpret_cast<const char *>(r.rmt_name), length);
            if (const auto *e = whoSaid.known(askedOf)) for (size_t i = 0; i < classicKept; ++i) if (!memcmp(classic[i].address, askedOf, 6)) {
                memcpy(classic[i].name, e->name, sizeof classic[i].name); classic[i].shortenedName = e->cut;
            }
        }
        xSemaphoreGive(lock);
        asking = false; return;
    }
    if (event == ESP_BT_GAP_DISC_STATE_CHANGED_EVT) { inquiring = p->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STARTED; return; }
    if (event != ESP_BT_GAP_DISC_RES_EVT || !role) return;
    core::ClassicHeard d; memcpy(d.address, p->disc_res.bda, 6);
    for (int i = 0; i < p->disc_res.num_prop; ++i) {
        const esp_bt_gap_dev_prop_t &q = p->disc_res.prop[i];
        if (!q.val || q.len <= 0) continue;
        if (q.type == ESP_BT_GAP_DEV_PROP_RSSI) { d.signal = *static_cast<const int8_t *>(q.val); d.signalKnown = core::bleSignalAvailable(d.signal); if (!d.signalKnown) d.signal = 0; }
        else if (q.type == ESP_BT_GAP_DEV_PROP_COD && q.len >= 4) { uint32_t kind; memcpy(&kind, q.val, 4); d.deviceClass = kind & 0xFFFFFF; d.classKnown = true; }
        else if (q.type == ESP_BT_GAP_DEV_PROP_BDNAME) d.named(static_cast<const char *>(q.val), q.len, false);
        else if (q.type == ESP_BT_GAP_DEV_PROP_EIR && !d.name[0]) {
            uint8_t length = 0; auto *eir = static_cast<uint8_t *>(q.val);
            if (const uint8_t *whole = esp_bt_gap_resolve_eir_data(eir, ESP_BT_EIR_TYPE_CMPL_LOCAL_NAME, &length)) d.named(reinterpret_cast<const char *>(whole), length, false);
            else if (const uint8_t *part = esp_bt_gap_resolve_eir_data(eir, ESP_BT_EIR_TYPE_SHORT_LOCAL_NAME, &length)) d.named(reinterpret_cast<const char *>(part), length, true);
        }
    }
    // The chip now and then gives an answer with nothing in it, its address all noughts. It is no device: counted, and
    // neither handed over nor asked for a name.
    static const uint8_t none[6]{};
    if (!memcmp(d.address, none, 6)) { ++noAddress; return; }
    portENTER_CRITICAL(&guard); seek.answered(d.address); portEXIT_CRITICAL(&guard);
    xSemaphoreTake(lock, portMAX_DELAY);
    ++answers;
    whoSaid.answered(d, ms());
    size_t at = 0; while (at < classicKept && memcmp(classic[at].address, d.address, 6)) ++at;
    if (at == classicKept) { if (classicKept == classicMost) ++classicOver; else classic[classicKept++] = d; }
    else { if (!d.name[0]) { memcpy(d.name, classic[at].name, sizeof d.name); d.shortenedName = classic[at].shortenedName; } classic[at] = d; }
    xSemaphoreGive(lock);
}
// Its place in the queue, or the next free one; queueMost with none.
static size_t placeOf(const uint8_t address[6]) { size_t at = 0; while (at < queued && memcmp(queue[at].address, address, 6)) ++at; return at; }
// Heard again before the visit, or, `older`, back from a visit that did not take it: one row that knows all of it.
static void put(const core::BleHeard &d, bool older = false) {
    const size_t at = placeOf(d.address);
    if (at == queueMost) { ++queueOver; return; }
    if (at == queued) { ++queued; queue[at] = d; }
    else queue[at] = older ? core::bleJoined(queue[at], d) : core::bleJoined(d, queue[at]);
}
// A pass is over: what it heard that is due waits for the visit, and the next pass starts empty.
static void endPass() {
    const uint32_t now = ms(); uint32_t due = 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    for (size_t i = 0; role && i < kept; ++i) {
        if (placeOf(heard[i].address) == queueMost) { ++queueOver; continue; }   // Before the relay is asked: what has no place was not handed over, and is due at the next pass.
        if (!relay.due(heard[i].address, heard[i].signal, lookout::BleRelay::evidence(heard[i]), now)) continue;
        put(core::BleHeard::from(heard[i], fromData[i])); ++due;
    }
    lastKept = kept; kept = 0;
    xSemaphoreGive(lock);
    ++passes; dueTotal += due;
}
static bool until(const std::atomic<bool> &what, bool is, uint32_t most) { for (uint32_t from = ms(); what != is;) { if (ms() - from >= most) return false; rest(5); } return true; }
// Listening all of the time, as a C5 node does, or half of it beside an inquiry. Held for a visit and started again after it.
static bool scan(bool on, bool active, bool half = false) {
    if (!on) { if (scanOn) { esp_ble_gap_stop_scanning(); until(scanOn, false, 500); } scanning = false; return !scanOn; }
    if (scanning && scanOn) return true;
    static esp_ble_scan_params_t p{};
    p.scan_type = active ? BLE_SCAN_TYPE_ACTIVE : BLE_SCAN_TYPE_PASSIVE; p.own_addr_type = BLE_ADDR_TYPE_PUBLIC;
    p.scan_filter_policy = BLE_SCAN_FILTER_ALLOW_ALL; p.scan_interval = half ? 0x00A0 : 0x0100; p.scan_window = half ? 0x0050 : 0x0100;
    p.scan_duplicate = BLE_SCAN_DUPLICATE_DISABLE;
    paramsSet = false;
    scanning = esp_ble_gap_set_scan_params(&p) == ESP_OK && until(paramsSet, true, 500) && esp_ble_gap_start_scanning(0) == ESP_OK && until(scanOn, true, 500);
    if (!scanning) ++scanRefused;
    return scanning;
}
// Five seconds of an inquiry begun for ten, and called off: see the top of this file. An inquiry that will not end
// holds the node to this pass and no longer.
static constexpr uint32_t askMs = 2560;
static void inquire(bool seeking) {
    if (inquiring || esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 8, 0) != ESP_OK) { ++inquiryRefused; wait(3000); return; }
    ++inquiries;
    portENTER_CRITICAL(&guard); seek.begins(); portEXIT_CRITICAL(&guard);
    xSemaphoreTake(lock, portMAX_DELAY); whoSaid.clear(); xSemaphoreGive(lock);
    for (const uint32_t from = ms();;) {                      // Five seconds, or until the one being found has answered.
        portENTER_CRITICAL(&guard); const bool enough = seek.enough(ms() - from); portEXIT_CRITICAL(&guard);
        if (enough) break;
        wait(40);
    }
    esp_bt_gap_cancel_discovery();
    if (!until(inquiring, false, 1500)) { ++inquiryStuck; return; }
    if (seeking) return;                                      // Names can wait until FIND is closed: each would hold the next reading up.
    // Then the names, one at a time. None is begun after three seconds, and a device that has gone is given up by the
    // radio after askMs, so a node is never silent for the fifteen seconds a board counts it gone at.
    for (const uint32_t from = ms(); role && ms() - from < 3000;) {
        if (asking && !until(asking, false, askMs)) { ++namesLate; return; }      // The last one's answer never came: no second beside it.
        xSemaphoreTake(lock, portMAX_DELAY); const bool one = whoSaid.next(askedOf); xSemaphoreGive(lock);
        if (!one) return;
        asking = true; const uint32_t began = ms();
        if (esp_bt_gap_read_remote_name(askedOf) != ESP_OK) { asking = false; ++namesRefused; continue; }
        ++namesAsked;
        while (asking && ms() - began < askMs + 500) wait(20);
        askLongest = std::max(askLongest, ms() - began);
        if (asking) { ++namesLate; return; }
    }
}
// Once, at the start. The tables are in external memory, and the host's own memory where it will go.
static bool begin() {
    heard = static_cast<Sighting *>(heap_caps_calloc(passMost, sizeof *heard, MALLOC_CAP_SPIRAM));
    names = static_cast<char (*)[core::bleNameMost + 1]>(heap_caps_calloc(passMost, sizeof *names, MALLOC_CAP_SPIRAM));
    fromData = static_cast<bool *>(heap_caps_calloc(passMost, sizeof *fromData, MALLOC_CAP_SPIRAM));
    queue = static_cast<core::BleHeard *>(heap_caps_calloc(queueMost, sizeof *queue, MALLOC_CAP_SPIRAM));
    sending = static_cast<core::BleHeard *>(heap_caps_calloc(queueMost, sizeof *sending, MALLOC_CAP_SPIRAM));
    classic = static_cast<core::ClassicHeard *>(heap_caps_calloc(classicMost, sizeof *classic, MALLOC_CAP_SPIRAM));
    auto *seen = static_cast<lookout::BleRelay::Entry *>(heap_caps_calloc(lookout::BleRelay::room, sizeof(lookout::BleRelay::Entry), MALLOC_CAP_SPIRAM));
    lock = xSemaphoreCreateMutex();
    if (!heard || !names || !fromData || !queue || !sending || !classic || !seen || !lock) return false;
    auto *said = static_cast<lookout::ClassicNames::Entry *>(heap_caps_calloc(lookout::ClassicNames::room, sizeof(lookout::ClassicNames::Entry), MALLOC_CAP_SPIRAM));
    if (!said) return false;
    relay.begin(seen); whoSaid.begin(said);
    // Espressif's own list of settings, written for C: the few it leaves out are nought there and here.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
    esp_bt_controller_config_t controller = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
#pragma GCC diagnostic pop
    esp_bluedroid_config_t host = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
    if (esp_bt_controller_init(&controller) != ESP_OK || esp_bt_controller_enable(ESP_BT_MODE_BTDM) != ESP_OK ||
        esp_bluedroid_init_with_cfg(&host) != ESP_OK || esp_bluedroid_enable() != ESP_OK) return false;
    // Neither found nor connected to: if that could not be said, the radio is not used.
    if (esp_bt_gap_register_callback(onClassic) != ESP_OK || esp_ble_gap_register_callback(onLe) != ESP_OK ||
        esp_bt_gap_set_scan_mode(ESP_BT_NON_CONNECTABLE, ESP_BT_NON_DISCOVERABLE) != ESP_OK) return false;
    if (esp_bt_gap_set_page_timeout(askMs * 8 / 5) != ESP_OK) return false;       // In slots of 0.625 ms: how long a device that has gone is called for.
    role = made = true;
    return true;
}
} // namespace blue

static uint8_t handheld[6]; static bool haveHandheld = false; static uint8_t unanswered = 0, silentVisits = 0;   // silentVisits: in a row whose Hello was not acknowledged.
// The board this node works for, kept through a restart that is not a loss of power (src/node_kept_handheld.h), as a
// C5 node keeps it from build 23: after an update it goes back to the board that gave it, whoever else answers first.
RTC_NOINIT_ATTR static lookout::nodekept::Kept keptHandheld; static bool startedWithHandheld = false;
// Which board it is to be, where more than one is in reach: by their standing (src/node_board_choice.h).
static lookout::nodeboard::Choice choice; static uint32_t looksSent = 0, assignsNotMine = 0, boardsMoved = 0;
// How warm the chip is, by its own sensor, as a C5 node says it from build 21: read at a visit and told the board
// about every ten seconds. With no sensor, or one that will not say, nothing is sent.
namespace chip {
static constexpr uint32_t everyMs = 10000;
static temperature_sensor_handle_t sensor = nullptr;
static bool told = false; static uint32_t toldAt = 0, said = 0, unread = 0; static int8_t last = 0;
static void begin() {
    temperature_sensor_config_t config{};
    config.range_min = -10; config.range_max = 80; config.clk_src = TEMPERATURE_SENSOR_CLK_SRC_DEFAULT;
    if (temperature_sensor_install(&config, &sensor) != ESP_OK) { sensor = nullptr; return; }
    if (temperature_sensor_enable(sensor) != ESP_OK) { temperature_sensor_uninstall(sensor); sensor = nullptr; }
}
static bool due(uint32_t now) { return sensor && (!told || now - toldAt >= everyMs); }
static bool read(nodelink::ChipNow& out) {
    float celsius = 0;
    if (!sensor || temperature_sensor_get_celsius(sensor, &celsius) != ESP_OK || !(celsius > -200 && celsius < 200)) { ++unread; return false; }
    out.marks = nodelink::HasTemperature; out.celsius = last = nodelink::wholeCelsius(celsius);
    return true;
}
}
static uint32_t delivered = 0, notDelivered = 0, retries = 0, hellosAcked = 0, hellosToAll = 0, radioSaid = 0;
// What it does with its radio, which is what a board deals by: no Wi-Fi is said, as it sweeps none.
static constexpr uint8_t radioHas = nodelink::BluetoothLe | nodelink::BluetoothClassic;
static bool asksActive = false, asksInquire = false;      // Its board's word, and neither without one.
static uint32_t passesDone = 0;

// --- A new image of this firmware, offered by the handheld: the C5 node's steps (firmware/xiao_c5_node), on
// this chip's own driver.
static constexpr uint32_t trialMs = 180000;
namespace update {
// Kept through a restart: that a new image was started, and which build it was to be.
RTC_NOINIT_ATTR static uint32_t trialMark;
RTC_NOINIT_ATTR static uint16_t trialBuild;
static constexpr uint32_t trialSet = 0x54524C31u;
static bool onTrial = false;
static nodelink::UpdateState toSay; static bool haveToSay = false;       // One thing to tell the handheld, kept until it is acknowledged.
static volatile uint32_t received = 0;
static uint32_t offers = 0, refusedOffers = 0, fetches = 0, said = 0;
static bool tell() {
    uint8_t frame[nodelink::updatedSize];
    if (!haveHandheld || !nodelink::writeUpdated(frame, sizeof frame, network, nodeId, toSay)) return false;
    for (int attempt = 0; attempt < 6; ++attempt) { if (Radio::deliver(handheld, frame, sizeof frame)) { ++said; return true; } rest(10); }
    return false;
}
static void say(uint8_t step, uint16_t build, uint32_t got = 0) {
    toSay.board = S31_NODE_BOARD; toSay.step = step; toSay.build = build; toSay.received = got;
    haveToSay = !tell();
}
// At start: is this image on trial, and did one that was started not keep?
static void begin() {
    onTrial = s31update::onTrial();
    const bool marked = trialMark == trialSet;
    printf("S31UPDATE,start,build=%u,board=%u,place=%u,trial=%d,marked=%d,room=%u\n", nodeBuild, S31_NODE_BOARD, s31update::place(), onTrial, marked,
           static_cast<unsigned>(s31update::room()));
    if (!marked || onTrial) return;
    // A new image was started and this is not it on trial: it is the one before, back again.
    toSay.board = S31_NODE_BOARD; toSay.step = trialBuild == nodeBuild ? nodelink::Kept : nodelink::WentBack; toSay.build = nodeBuild; toSay.received = 0; haveToSay = true;
    printf("S31UPDATE,after_trial,to_say=%u\n", toSay.step);
    trialMark = 0;
}
// The handheld has just acknowledged a hello: an image on trial is kept, and what there is to say is said.
static void handheldAnswered() {
    if (onTrial) {
        const bool kept = s31update::keep();
        static bool told = false;
        if (kept || !told) printf("S31UPDATE,kept=%d,after_ms=%lu\n", kept, static_cast<unsigned long>(ms()));
        told = true;
        if (kept) { onTrial = false; trialMark = 0; toSay.board = S31_NODE_BOARD; toSay.step = nodelink::Kept; toSay.build = nodeBuild; toSay.received = 0; haveToSay = true; }
    }
    if (haveToSay && tell()) haveToSay = false;
}
// In the loop, after each visit: an image on trial too long is given up; an offer is weighed and, if good, taken.
static void step() {
    if (onTrial && ms() >= trialMs) {
        printf("S31UPDATE,going_back=1\n");
        rest(100);
        s31update::goBack();                                             // Restarts into the image before this one.
        esp_restart();                                                   // It would not: a restart while on trial has the bootloader go back instead.
    }
    if (!offeredNew) return;
    nodelink::Offer offer; uint8_t from[6];
    portENTER_CRITICAL(&guard); offer = offered; memcpy(from, offeredFrom, 6); offeredNew = false; portEXIT_CRITICAL(&guard);
    if (onTrial || !haveHandheld || memcmp(from, handheld, 6)) return;   // Only from the handheld this node works for, and not while on trial.
    ++offers;
    const uint32_t began = ms();
    uint8_t why = 0;
    if (offer.board != S31_NODE_BOARD) why = nodelink::WrongBoard;
    else if (offer.build <= nodeBuild) why = nodelink::NotNewer;
    else if (offer.size > s31update::room()) why = nodelink::TooLarge;
    else if (!s31update::signedBy(offer, lookout::nodeUpdateKey)) why = nodelink::BadSignature;
    printf("S31UPDATE,offer,board=%u,build=%u,bytes=%lu,refused=%u,weighed_ms=%lu,stack_left=%u\n", offer.board, offer.build, static_cast<unsigned long>(offer.size), why,
           static_cast<unsigned long>(ms() - began), static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    if (why) { ++refusedOffers; say(why, offer.build); return; }
    say(nodelink::Taken, offer.build);
    ++fetches;
    const uint32_t fetchFrom = ms();
    const nodelink::UpdateStep result = s31update::fetch(offer, nodelink::reportChannel, received);
    printf("S31UPDATE,fetch,step=%u,received=%lu,ms=%lu,heap=%u,heap_low=%u,stack_left=%u\n", static_cast<unsigned>(result), static_cast<unsigned long>(received),
           static_cast<unsigned long>(ms() - fetchFrom), static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
           static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)), static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    say(result, offer.build, received);
    if (result == nodelink::Fetched) {
        trialMark = trialSet; trialBuild = offer.build;
        printf("S31UPDATE,restarting=1\n");
        rest(200);
        esp_restart();
    }
}
} // namespace update

static bool toHandheld(const uint8_t *frame, size_t length, uint32_t until) {
    for (int attempt = 0; attempt < 6 && static_cast<int32_t>(until - ms()) > 0; ++attempt) {
        if (Radio::deliver(handheld, frame, length)) { ++delivered; return true; }
        ++retries; rest(10);
    }
    ++notDelivered;
    return false;
}
// This node has a board, or another one: frames go to it by address from here on.
static void boardIs(const uint8_t from[6]) {
    if (haveHandheld) Radio::forget(handheld);
    memcpy(handheld, from, 6); haveHandheld = Radio::peer(handheld); unanswered = 0; silentVisits = 0;
    paired::run.worksFor(haveHandheld ? handheld : nullptr);
    if (haveHandheld) lookout::nodekept::keep(keptHandheld, handheld); else { lookout::nodekept::forget(keptHandheld); choice.lost(); }
    chip::told = false;                               // Another board has not been told how warm the chip is.
    printf("S31NODE,handheld_known=%d,standing=%u\n", haveHandheld, choice.standing());
}
// What a drone says of itself, put in by the host's task and handed to the board at the next visit (src/drone_relay.h).
namespace drones {
static lookout::DroneRelay *relay = nullptr;          // In external memory. Without it there is none of this, and the rest goes on.
static void begin() {
    if (void *room = heap_caps_malloc(sizeof(lookout::DroneRelay), MALLOC_CAP_SPIRAM)) relay = new (room) lookout::DroneRelay;
    if (relay) skateboard::core::remoteIdHeard() = [](const uint8_t address[6], const uint8_t *messages, size_t size) { relay->heard(address, messages, size, ms()); };
}
static void line() {                                  // Counts only.
    if (relay) printf("S31NODE,drones,messages=%lu,handed=%lu,lost=%lu,old=%lu,missed=%lu\n", (unsigned long)relay->messages(), (unsigned long)relay->handed(),
                      (unsigned long)relay->lost(), (unsigned long)relay->old(), (unsigned long)relay->missed());
}
}
static void visit() {
    portENTER_CRITICAL(&guard); memcpy(ownBoard, handheld, 6); ownBoardHeld = haveHandheld; portEXIT_CRITICAL(&guard);   // Whose frames this visit's are weighed by.
    assignsNotMine += assignsElse.exchange(0);
    esp_wifi_set_channel(nodelink::reportChannel, WIFI_SECOND_CHAN_NONE);
    rest(4);
    const uint32_t until = ms() + 700;
    uint8_t frame[nodelink::maxFrame];
    nodelink::Status status;
    status.build = nodeBuild; status.channels = 0; status.sweeps = passesDone; status.sent = 0; status.refused = notDelivered;
    status.reset = static_cast<uint8_t>(esp_reset_reason()); status.starts = 1; status.upSeconds = ms() / 1000;
    const size_t hello = nodelink::writeHello(frame, sizeof frame, network, nodeId, status);
    bool heard = false;
    if (haveHandheld) {
        for (int attempt = 0; attempt < 6 && !heard; ++attempt) { heard = Radio::deliver(handheld, frame, hello); if (!heard) { ++retries; rest(10); } }
        silentVisits = heard ? 0 : static_cast<uint8_t>(silentVisits < 255 ? silentVisits + 1 : 255);
        // With the key, and its board not heard since this node was switched on: that board takes the Hello and nothing
        // after it (core/node_lock.h). What is held stays held until it has answered, by the next visit.
        if (heard && !paired::run.met(handheld)) heard = false;
        if (heard) { ++hellosAcked; update::handheldAnswered(); }
        if (unanswered < 255) ++unanswered;
        if (unanswered >= 15) {                       // Acknowledged or not, a handheld that no longer answers is not one's handheld.
            printf("S31NODE,handheld_lost,unanswered=%u\n", unanswered);
            Radio::forget(handheld); haveHandheld = false; unanswered = 0; heard = false; asksActive = asksInquire = false; choice.lost(); ownBoardHeld = false;
            paired::run.worksFor(nullptr);
            lookout::nodekept::forget(keptHandheld);  // Let go: the next to answer has this node, after a restart too.
        }
    }
    if (!haveHandheld && drones::relay) drones::relay->clear();   // Nobody to hand it to, and the next board is not given old news.
    // To anyone, while it has no board. With one, a visit it misses is not a reason to ask everyone: another
    // board would count this node as its own and deal it a share.
    if (!heard && !haveHandheld) { Radio::send(frame, hello); ++hellosToAll; }
    if (heard) {
        nodelink::RadioHas has; has.board = S31_NODE_BOARD; has.marks = radioHas;
        if (const size_t size = nodelink::writeRadio(frame, sizeof frame, network, nodeId, has)) radioSaid += toHandheld(frame, size, until);
        nodelink::Diagnostics more;                   // For the NODES page: once a visit, and not asked again if it does not arrive.
        more.dwellMs = 0; more.active = asksActive; more.held = static_cast<uint16_t>(blue::queued); more.heldMost = blue::queueMost;
        more.dropped = blue::over + blue::queueOver; more.delivered = delivered; more.retries = retries;
        if (const size_t size = nodelink::writeDetail(frame, sizeof frame, network, nodeId, more)) Radio::deliver(handheld, frame, size);
    }
    if (heard && chip::due(ms())) {                   // How warm the chip is, when that is due; due again at the next visit if it did not arrive.
        nodelink::ChipNow warm;
        if (chip::read(warm)) {
            const size_t size = nodelink::writeChip(frame, sizeof frame, network, nodeId, warm);
            if (size && toHandheld(frame, size, until)) { chip::told = true; chip::toldAt = ms(); ++chip::said; }
        }
    }
    if (heard && drones::relay) drones::relay->visit(frame, sizeof frame, network, nodeId, ms(), [until](const uint8_t *out, size_t length) { return toHandheld(out, length, until); });
    // Classic devices first: few, and what the alert waits on. What is not acknowledged waits for the next visit.
    static core::ClassicHeard answered[blue::classicMost];
    if (blue::role) {
        xSemaphoreTake(blue::lock, portMAX_DELAY);
        const size_t count = blue::classicKept; std::copy(blue::classic, blue::classic + count, answered);
        if (heard || !haveHandheld) blue::classicKept = 0;
        xSemaphoreGive(blue::lock);
        size_t next = 0;
        while (heard && next < count) {
            const size_t first = next;
            nodelink::ClassicWriter writer(frame, sizeof frame);
            if (!writer.begin(network, nodeId)) break;
            while (next < count && writer.add(answered[next])) ++next;
            if (!writer.count()) break;
            if (!toHandheld(frame, writer.size(), until)) { next = first; break; }
            blue::classicSent += writer.count();
        }
        if (heard && next < count) {                  // The scan is held and no inquiry runs: nothing has come in between.
            xSemaphoreTake(blue::lock, portMAX_DELAY);
            for (; next < count && blue::classicKept < blue::classicMost; ++next) blue::classic[blue::classicKept++] = answered[next];
            xSemaphoreGive(blue::lock);
        }
    }
    // The low energy devices waiting. What is not acknowledged goes back to wait, behind anything
    // heard since, and so does all of it at a visit the handheld missed, three in a row at most as on a C5 node:
    // nothing old is handed over later as if just heard. With no handheld it is let go.
    if (blue::role) {
        xSemaphoreTake(blue::lock, portMAX_DELAY);
        const size_t count = blue::queued;
        std::copy(blue::queue, blue::queue + count, blue::sending); blue::queued = 0;
        xSemaphoreGive(blue::lock);
        size_t next = 0;
        while (heard && next < count) {
            const size_t first = next;
            nodelink::BluetoothWriter writer(frame, sizeof frame);
            if (!writer.begin(network, nodeId)) break;
            while (next < count && writer.add(blue::sending[next])) ++next;
            if (!writer.count()) break;
            if (!toHandheld(frame, writer.size(), until)) { next = first; break; }
            blue::sent += writer.count();
        }
        if ((heard || (haveHandheld && silentVisits < 3)) && next < count) {
            xSemaphoreTake(blue::lock, portMAX_DELAY);
            if (blue::role) for (; next < count; ++next) blue::put(blue::sending[next], true);
            xSemaphoreGive(blue::lock);
        }
    }
    // Every so many visits, a look: one frame to everyone, saying the standing this node holds its board to have.
    // A board that stands higher answers with its own, and so does this node's own board if the node has it wrong.
    // After a look the node waits sixty milliseconds whatever else has come: its own board's Assign is in long
    // before, and the answer to the look is not.
    bool looked = false;
    if (choice.looks()) {
        uint8_t look[nodelink::lookingSize]; nodelink::LookingNow looking; looking.standing = choice.standing();
        if (nodelink::writeLooking(look, sizeof look, network, nodeId, looking) && Radio::send(look, sizeof look)) { ++looksSent; looked = true; }
    }
    const uint32_t waitFrom = ms();
    while (ms() - waitFrom < 80 && (!askedNew || (looked && ms() - waitFrom < 60))) rest(2);
    using Did = lookout::nodeboard::Choice::Did;
    for (int which = 0; which < 2; ++which) if (standingNew[which]) {   // Its own board's word first, then another's.
        uint8_t standing, from[6];
        portENTER_CRITICAL(&guard); standing = standingSaid[which]; memcpy(from, standingFrom[which], 6); standingNew[which] = false; portEXIT_CRITICAL(&guard);
        const bool own = haveHandheld && !memcmp(from, handheld, 6);
        const Did did = choice.said(from, standing);
        if (did == Did::Took || did == Did::Moved) { if (did == Did::Moved) ++boardsMoved; boardIs(from); }
        else if (did == Did::LetGo) {                 // Its own board manages nothing now: let go at once.
            printf("S31NODE,handheld_off\n");
            Radio::forget(handheld); haveHandheld = false; unanswered = 0; asksActive = asksInquire = false;
            paired::run.worksFor(nullptr);
            lookout::nodekept::forget(keptHandheld);
        } else if (own) unanswered = 0;               // Its own board has spoken.
    }
    if (!askedNew) return;
    nodelink::Plan next; uint8_t from[6];
    portENTER_CRITICAL(&guard); next = asked; memcpy(from, askedFrom, 6); askedNew = false; portEXIT_CRITICAL(&guard);
    Did did = Did::Nothing;
    if (!choice.assigned(from, &did)) { ++assignsNotMine; return; }   // A board that is not this node's own: its plan is not for this node.
    unanswered = 0;
    if (did == Did::Took || !haveHandheld) boardIs(from);
    // Whatever it is dealt it listens for Bluetooth. A board that has not yet read what this radio has deals it Wi-Fi
    // channels at its first Hello; its Hellos say no channels, and the next asking is for Bluetooth.
    asksActive = next.active; asksInquire = next.bluetooth && next.inquire;
}

extern "C" void app_main(void) {
    rest(1500);
    printf("%s\nS31-ZERO-NODE-IMAGE kind=node says_build=%u radio=%u\n", imageMark, nodeBuild, radioHas);
    printf("%s\n", nodeImageMark);
    esp_err_t store = nvs_flash_init();
    if (store == ESP_ERR_NVS_NO_FREE_PAGES || store == ESP_ERR_NVS_NEW_VERSION_FOUND) { nvs_flash_erase(); store = nvs_flash_init(); }
    const bool up = Radio::wifi();
    uint8_t mac[6]{}; Radio::address(mac); memcpy(nodeId, mac + 3, 3);
    paired::run.start();                                          // Before the link: a node with a key says nothing without it.
    const bool link = up && Radio::begin(received);
    // The board it worked for before this start, if this was not a loss of power: it is still that board's.
    if (link && lookout::nodekept::held(keptHandheld, handheld)) startedWithHandheld = haveHandheld = Radio::peer(handheld);
    if (haveHandheld) { choice.kept(handheld); paired::run.worksFor(handheld); } else lookout::nodekept::forget(keptHandheld);
    chip::begin();
    drones::begin();                                              // Before the radio can hear one.
    const bool bluetooth = blue::begin();
    printf("S31NODE,start,store=%d,wifi=%d,link=%d,bluetooth=%d,meeting_channel=%u,heap=%u,psram_free=%u,reset=%d,kept_handheld=%d,chip_sensor=%d\n", store == ESP_OK, up, link, bluetooth,
           nodelink::reportChannel, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (int)esp_reset_reason(), startedWithHandheld, chip::sensor != nullptr);
    update::begin();
    for (uint32_t round = 1;; ++round) {
        const bool seeking = bluetooth && haveHandheld && asksInquire && seeks(ms()), calls = seeking || (bluetooth && haveHandheld && asksInquire && round % 3 == 0);
        if (bluetooth) blue::scan(true, asksActive, calls);
        if (calls) blue::inquire(seeking); else wait(3000);              // One pass.
        if (bluetooth) { blue::endPass(); if (blue::scanning || calls) ++passesDone; }   // A pass in which nothing listened is not told as one.
        blue::scan(false, false);                                 // Held for the visit, as a C5 node from build 10.
        visit();
        update::step();                                           // With the scan still held: nothing else on the radio while it fetches.
        printf("S31NODE,round=%lu,handheld=%d,assigns=%lu,active=%d,inquires=%d,passes=%lu,reports=%lu,devices_in_pass=%lu,due=%lu,waiting=%u,devices_sent=%lu,pass_over=%lu,queue_over=%lu,scan_refused=%lu,"
               "delivered=%lu,retries=%lu,not_delivered=%lu,hello_acked=%lu,hello_to_all=%lu,frames_in=%lu,heap=%u,heap_low=%u,psram_free=%u,stack_left=%u\n",
               (unsigned long)round, haveHandheld, (unsigned long)assignsHeard.load(), asksActive, asksInquire, (unsigned long)blue::passes, (unsigned long)blue::reports, (unsigned long)blue::lastKept,
               (unsigned long)blue::dueTotal, (unsigned)blue::queued, (unsigned long)blue::sent, (unsigned long)blue::over, (unsigned long)blue::queueOver, (unsigned long)blue::scanRefused,
               (unsigned long)delivered, (unsigned long)retries, (unsigned long)notDelivered, (unsigned long)hellosAcked, (unsigned long)hellosToAll, (unsigned long)Radio::framesReceived(),
               (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
               (unsigned)uxTaskGetStackHighWaterMark(nullptr));
        printf("S31NODE,classic,inquiries=%lu,refused=%lu,stuck=%lu,answers=%lu,waiting=%u,sent=%lu,over=%lu,names_asked=%lu,names_said=%lu,names_refused=%lu,names_late=%lu,ask_longest_ms=%lu,no_address=%lu,seeking=%d,seek_answers=%lu\n", (unsigned long)blue::inquiries, (unsigned long)blue::inquiryRefused,
               (unsigned long)blue::inquiryStuck, (unsigned long)blue::answers, (unsigned)blue::classicKept, (unsigned long)blue::classicSent, (unsigned long)blue::classicOver, (unsigned long)blue::namesAsked, (unsigned long)blue::namesSaid,
               (unsigned long)blue::namesRefused, (unsigned long)blue::namesLate, (unsigned long)blue::askLongest, (unsigned long)blue::noAddress, seeking, (unsigned long)seek.answers());
        drones::line();
        { char pair[decltype(paired::run)::lineRoom]; paired::run.line(pair, sizeof pair); printf("NODE_PAIR,%s\n", pair); }
        printf("S31NODE,chip,sensor=%d,celsius=%d,said=%lu,unread=%lu,standing=%u,standings=%lu,looks=%lu,moved=%lu,not_mine=%lu\n", chip::sensor != nullptr, int(chip::last), (unsigned long)chip::said,
               (unsigned long)chip::unread, choice.has() ? choice.standing() : 0xFFu, (unsigned long)standingsHeard.load(), (unsigned long)looksSent, (unsigned long)boardsMoved, (unsigned long)assignsNotMine);
    }
}
