#pragma once
// The ESP32-S31 under ESP-IDF 6.1: a node taking a new image of its own firmware, as a handheld offers it
// (Skateboard's core/node_link.h, Update; docs/NODE_UPDATES.md). It does what Skateboard's
// platform/esp32-c5/node_update.h does for a C5 node, and is written again here for two reasons that are this
// chip's toolchain and not this chip: that file is for the Arduino framework, and this ESP-IDF's crypto library
// (Mbed TLS 4) has no mbedtls_ecdsa_* or mbedtls_sha256_* to call, only the PSA interface.
//
// The same rules: the image running is never written; one is fetched into the flash's other place and made the
// one to start from only when all of it is there, of the size and the SHA-256 the offer named. It then starts
// on trial (the bootloader built with rollback): kept by keep(), given up by goBack() or by any restart first.
//
// The signature is ECDSA on P-256 over the SHA-256 of core's signedBytes(), r then s; the key is the public
// half, 65 bytes (04, X, Y).
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "lwip/sockets.h"
#include "psa/crypto.h"
#include "skateboard/core/node_link.h"

namespace s31update {
namespace nodelink = skateboard::core::nodelink;
using Offer = nodelink::Offer;
using Step = nodelink::UpdateStep;

// True if the offer's signature is this key's over what the offer says the image is.
inline bool signedBy(const Offer &offer, const uint8_t key[65]) {
    uint8_t message[nodelink::signedSize];
    nodelink::signedBytes(offer, message);
    if (psa_crypto_init() != PSA_SUCCESS) return false;
    psa_key_attributes_t how = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&how, PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&how, 256);
    psa_set_key_usage_flags(&how, PSA_KEY_USAGE_VERIFY_MESSAGE);
    psa_set_key_algorithm(&how, PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    psa_key_id_t held = 0;
    if (psa_import_key(&how, key, 65, &held) != PSA_SUCCESS) return false;
    const bool good = psa_verify_message(held, PSA_ALG_ECDSA(PSA_ALG_SHA_256), message, sizeof message, offer.signature, 64) == PSA_SUCCESS;
    psa_destroy_key(held);
    return good;
}
// How large an image the place for the next one takes, or 0 if this flash has none.
inline uint32_t room() {
    const esp_partition_t *next = esp_ota_get_next_update_partition(nullptr);
    return next ? next->size : 0;
}
// True while the running image is on trial: started once, and not yet kept.
inline bool onTrial() {
    esp_ota_img_states_t state;
    const esp_partition_t *running = esp_ota_get_running_partition();
    return running && esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY;
}
// Which of the flash's places is running: 0 or 1, or 255 for neither.
inline unsigned place() {
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (!running || running->subtype < ESP_PARTITION_SUBTYPE_APP_OTA_MIN) return 255;
    return static_cast<unsigned>(running->subtype - ESP_PARTITION_SUBTYPE_APP_OTA_MIN);
}
inline bool keep() { return esp_ota_mark_app_valid_cancel_rollback() == ESP_OK; }
inline void goBack() { esp_ota_mark_app_invalid_rollback_and_reboot(); }

namespace detail {
inline std::atomic<bool> addressed{false};
inline std::atomic<uint32_t> gateway{0};
inline void onAddress(void *, esp_event_base_t, int32_t, void *data) {
    gateway.store(static_cast<ip_event_got_ip_t *>(data)->ip_info.gw.addr);
    addressed.store(true);
}
inline std::atomic<bool> joining{false};
inline void onParted(void *, esp_event_base_t, int32_t, void *) { if (joining.load()) esp_wifi_connect(); }   // Asked again until it joins or the wait is over.
inline bool sendAll(int socket, const char *text, size_t length) {
    while (length) {
        const int n = ::send(socket, text, length, 0);
        if (n <= 0) return false;
        text += n; length -= static_cast<size_t>(n);
    }
    return true;
}
// The answer's opening lines, a byte at a time up to the empty line: true for a 200.
inline uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }
// The longest the whole of a fetch takes, as on a C5 node (kit/platform/esp32-c5/node_update.h).
constexpr uint32_t mostMs = 180000;
inline bool answered(int socket, uint32_t began) {
    char head[16]{}; size_t got = 0; uint32_t tail = 0;
    for (size_t n = 0; n < 1024; ++n) {
        char c;
        if (nowMs() - began > mostMs || ::recv(socket, &c, 1, 0) != 1) return false;
        if (got < sizeof head - 1) head[got++] = c;
        tail = tail << 8 | static_cast<uint8_t>(c);
        if (tail == 0x0D0A0D0Au) return !strncmp(head, "HTTP/1.", 7) && !strncmp(head + 8, " 200", 4);
    }
    return false;
}
inline Step take(const Offer &offer, const esp_partition_t *place, volatile uint32_t &received) {
    using namespace nodelink;
    const uint32_t began = nowMs();
    const int socket = ::socket(AF_INET, SOCK_STREAM, 0);
    if (socket < 0) return NotFetched;
    const timeval wait{10, 0};
    setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait); setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    sockaddr_in to{};
    to.sin_family = AF_INET; to.sin_port = htons(offer.port); to.sin_addr.s_addr = gateway.load();
    static constexpr char request[] = "GET /image HTTP/1.0\r\n\r\n";
    static constexpr size_t pieceBytes = 4096;
    auto *piece = static_cast<uint8_t *>(malloc(pieceBytes));
    Step step = NotFetched;
    esp_ota_handle_t writing = 0; bool begun = false;
    if (piece && ::connect(socket, reinterpret_cast<const sockaddr *>(&to), sizeof to) == 0 && sendAll(socket, request, sizeof request - 1) && answered(socket, began)) {
        // The place is erased as it is written, so nothing waits on a long erase before the first byte.
        begun = esp_ota_begin(place, OTA_WITH_SEQUENTIAL_WRITES, &writing) == ESP_OK;
        step = begun ? NotFetched : NotWritten;
        psa_hash_operation_t hash = PSA_HASH_OPERATION_INIT;
        bool hashing = psa_crypto_init() == PSA_SUCCESS && psa_hash_setup(&hash, PSA_ALG_SHA_256) == PSA_SUCCESS;
        uint32_t got = 0; bool wrote = begun && hashing;
        while (wrote && got < offer.size && nowMs() - began <= mostMs) {
            const int n = ::recv(socket, piece, std::min<uint32_t>(pieceBytes, offer.size - got), 0);
            if (n <= 0) break;
            if (psa_hash_update(&hash, piece, static_cast<size_t>(n)) != PSA_SUCCESS) { wrote = false; break; }
            if (esp_ota_write(writing, piece, static_cast<size_t>(n)) != ESP_OK) { wrote = false; step = NotWritten; break; }
            got += static_cast<uint32_t>(n); received = got;
        }
        uint8_t digest[32]{}; size_t digestSize = 0;
        const bool hashed = hashing && wrote && psa_hash_finish(&hash, digest, sizeof digest, &digestSize) == PSA_SUCCESS && digestSize == 32;
        if (hashing && !hashed) psa_hash_abort(&hash);
        if (wrote && got == offer.size) {
            // All of it, and no more: a server with more to say is not serving this image.
            uint8_t more;
            const timeval brief{0, 200000};
            setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &brief, sizeof brief);
            const bool over = ::recv(socket, &more, 1, 0) == 1;
            if (over || !hashed || memcmp(digest, offer.sha256, 32)) step = NotTheSame;
            else {
                // The chip's own check of the image as written, then the word that it starts next.
                begun = false;
                step = esp_ota_end(writing) == ESP_OK && esp_ota_set_boot_partition(place) == ESP_OK ? Fetched : NotWritten;
            }
        }
    }
    if (begun) esp_ota_abort(writing);
    free(piece);
    ::close(socket);
    return step;
}
} // namespace detail

// Join the network the offer names, fetch the image from the port on its gateway into the place for the next
// image, and make that the one to start from. Fetched: restart to run it. Anything else: nothing has changed
// about what starts. Either way the network is left and the radio is back on `channel`. Wi-Fi must be started
// in station mode with its settings kept in memory only, and no scan running. It waits.
inline Step fetch(const Offer &offer, uint8_t channel, volatile uint32_t &received, uint32_t joinMs = 20000) {
    received = 0;
    const esp_partition_t *next = esp_ota_get_next_update_partition(nullptr);
    if (!next || offer.size > next->size) return nodelink::TooLarge;
    esp_wifi_set_storage(WIFI_STORAGE_RAM);                                                           // Its passphrase is never written to the flash.
    static bool listening = false;
    if (!listening) listening = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, detail::onAddress, nullptr) == ESP_OK &&
                                esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, detail::onParted, nullptr) == ESP_OK;
    detail::addressed.store(false); detail::gateway.store(0);
    wifi_config_t join{};
    memcpy(join.sta.ssid, offer.network, std::min(strnlen(offer.network, sizeof offer.network), sizeof join.sta.ssid));           // A name of 32 fills it, with no end mark.
    memcpy(join.sta.password, offer.passphrase, std::min(strnlen(offer.passphrase, sizeof offer.passphrase), sizeof join.sta.password - 1));
    join.sta.channel = channel;
    join.sta.threshold.authmode = offer.passphrase[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    Step step = nodelink::NotJoined;
    if (listening && esp_wifi_set_config(WIFI_IF_STA, &join) == ESP_OK) {
        detail::joining.store(true);
        if (esp_wifi_connect() == ESP_OK) {
            for (uint32_t waited = 0; !detail::addressed.load() && waited < joinMs; waited += 50) vTaskDelay(pdMS_TO_TICKS(50));
            if (detail::addressed.load()) step = detail::take(offer, next, received);
        }
        detail::joining.store(false);
    }
    esp_wifi_disconnect();
    wifi_config_t none{};
    esp_wifi_set_config(WIFI_IF_STA, &none);                                                          // And not kept in memory after it either.
    vTaskDelay(pdMS_TO_TICKS(200));
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
    return step;
}
} // namespace s31update
