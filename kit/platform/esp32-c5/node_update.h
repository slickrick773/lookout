#pragma once
// Platform, ESP32-C5 under the Arduino framework: a radio node taking a new image of its own
// firmware, as a handheld offers it (core/node_link.h, Update). The frames only say what the
// image is and where; this checks the offer, fetches the image and makes it the one that starts.
//
// The chip's flash has two places for an image. The one running is never written: an image
// is fetched into the other, and only when all of it is there, of the size and the SHA-256
// the offer named, is that other place made the one to start from. Anything short of that
// (no network, a connection cut, power lost half way) leaves the running image the one that
// starts.
//
// A new image starts on trial. The bootloader starts it once; if it restarts before keep()
// is called, for any reason, the bootloader goes back to the image before it. The product
// calls keep() when the new image has shown it works (a node: when its handheld has
// acknowledged it), or goBack() when it has not in good time. For that the product defines
//
//     extern "C" bool verifyRollbackLater() { return true; }
//
// since the framework otherwise keeps every image the moment it starts.
//
// The signature is ECDSA on the P-256 curve over the SHA-256 of core's signedBytes(): the
// product holds the public half of the key (65 bytes: 04, X, Y) and hands it to signedBy().
//
// Wi-Fi must be started (station mode). fetch() waits: call it from a task that may, never
// from the node link's receiver.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_wifi.h>
#include <lwip/sockets.h>
#include <mbedtls/ecdsa.h>
#include <mbedtls/sha256.h>
#include "skateboard/core/node_link.h"
#include "wifi_ram.h"
namespace skateboard::platform::esp32c5 {
class NodeUpdate {
public:
    using Offer=core::nodelink::Offer;
    using Step=core::nodelink::UpdateStep;

    // True if the offer's signature is this key's over what the offer says the image is.
    static bool signedBy(const Offer& offer,const uint8_t key[65]) {
        uint8_t message[core::nodelink::signedSize],digest[32];
        core::nodelink::signedBytes(offer,message);
        if(mbedtls_sha256(message,sizeof message,digest,0))return false;
        mbedtls_ecp_group group;mbedtls_ecp_point point;mbedtls_mpi r,s;
        mbedtls_ecp_group_init(&group);mbedtls_ecp_point_init(&point);mbedtls_mpi_init(&r);mbedtls_mpi_init(&s);
        const bool good=!mbedtls_ecp_group_load(&group,MBEDTLS_ECP_DP_SECP256R1) &&
                        !mbedtls_ecp_point_read_binary(&group,&point,key,65) &&
                        !mbedtls_ecp_check_pubkey(&group,&point) &&
                        !mbedtls_mpi_read_binary(&r,offer.signature,32) && !mbedtls_mpi_read_binary(&s,offer.signature+32,32) &&
                        !mbedtls_ecdsa_verify(&group,digest,sizeof digest,&point,&r,&s);
        mbedtls_mpi_free(&s);mbedtls_mpi_free(&r);mbedtls_ecp_point_free(&point);mbedtls_ecp_group_free(&group);
        return good;
    }
    // How large an image the place for the next one takes, or 0 if this chip's flash has none.
    static uint32_t room() {
        const esp_partition_t* next=esp_ota_get_next_update_partition(nullptr);
        return next?next->size:0;
    }
    // True while the running image is on trial: started once, and not yet kept.
    static bool onTrial() {
        esp_ota_img_states_t state;
        const esp_partition_t* running=esp_ota_get_running_partition();
        return running && esp_ota_get_state_partition(running,&state)==ESP_OK && state==ESP_OTA_IMG_PENDING_VERIFY;
    }
    // The running image is the one that starts from now on. False if the flash would not say so.
    static bool keep() {return esp_ota_mark_app_valid_cancel_rollback()==ESP_OK;}
    // Give the running image up and restart into the one before it. Returns only if it could not.
    static void goBack() {esp_ota_mark_app_invalid_rollback_and_reboot();}

    // Join the network the offer names, fetch the image from the port on its gateway into the
    // place for the next image, and make that the one to start from. Fetched: restart to run
    // it. Anything else: nothing has changed about what starts. Either way the network is left
    // and the radio is back on `channel`. `received` counts the image's bytes as they arrive.
    static Step fetch(const Offer& offer,uint8_t channel,volatile uint32_t& received,uint32_t joinMs=20000) {
        received=0;
        const esp_partition_t* place=esp_ota_get_next_update_partition(nullptr);
        if(!place || offer.size>place->size)return core::nodelink::TooLarge;
        if(!wifiInMemory())return core::nodelink::NotJoined;      // Its passphrase is not handed to a driver that would write it to the flash.
        bool listening=false;
        esp_wifi_get_promiscuous(&listening);
        if(listening)esp_wifi_set_promiscuous(false);
        esp_wifi_scan_stop();
        WiFi.setAutoReconnect(true);
        WiFi.begin(offer.network,offer.passphrase[0]?offer.passphrase:nullptr,channel);
        const uint32_t asked=millis();
        while(WiFi.status()!=WL_CONNECTED && millis()-asked<joinMs)delay(50);
        Step step=core::nodelink::NotJoined;
        if(WiFi.status()==WL_CONNECTED)step=take(offer,place,received);
        WiFi.setAutoReconnect(false);
        WiFi.disconnect(false,true);
        delay(200);
        esp_wifi_set_ps(WIFI_PS_NONE);
        esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE);
        if(listening)esp_wifi_set_promiscuous(true);
        return step;
    }

private:
    static bool sendAll(int socket,const char* text,size_t length) {
        while(length) {
            const int n=::send(socket,text,length,0);
            if(n<=0)return false;
            text+=n;length-=static_cast<size_t>(n);
        }
        return true;
    }
    // The answer's opening lines, a byte at a time up to the empty line: true for a 200.
    static bool answered(int socket,uint32_t began) {
        char head[16]{};size_t got=0;uint32_t tail=0;
        for(size_t n=0;n<1024;++n) {
            char c;
            if(millis()-began>mostMs || ::recv(socket,&c,1,0)!=1)return false;
            if(got<sizeof head-1)head[got++]=c;
            tail=tail<<8|static_cast<uint8_t>(c);
            if(tail==0x0D0A0D0Au)return !strncmp(head,"HTTP/1.",7) && !strncmp(head+8," 200",4);
        }
        return false;
    }
    // The longest the whole of a fetch takes. Each read has a wait of its own, and somebody who sends a little now and then
    // would keep a node from its work for as long as they liked.
    static constexpr uint32_t mostMs=180000;
    static Step take(const Offer& offer,const esp_partition_t* place,volatile uint32_t& received) {
        using namespace core::nodelink;
        const uint32_t began=millis();
        const int socket=::socket(AF_INET,SOCK_STREAM,0);
        if(socket<0)return NotFetched;
        const timeval wait{10,0};
        setsockopt(socket,SOL_SOCKET,SO_SNDTIMEO,&wait,sizeof wait);setsockopt(socket,SOL_SOCKET,SO_RCVTIMEO,&wait,sizeof wait);
        sockaddr_in to{};
        to.sin_family=AF_INET;to.sin_port=htons(offer.port);to.sin_addr.s_addr=static_cast<uint32_t>(WiFi.gatewayIP());
        static constexpr char request[]="GET /image HTTP/1.0\r\n\r\n";
        static constexpr size_t pieceBytes=4096;
        auto* piece=static_cast<uint8_t*>(malloc(pieceBytes));
        Step step=NotFetched;
        esp_ota_handle_t writing=0;bool begun=false;
        if(piece && ::connect(socket,reinterpret_cast<const sockaddr*>(&to),sizeof to)==0 && sendAll(socket,request,sizeof request-1) && answered(socket,began)) {
            // The place is erased as it is written, so nothing waits on a long erase before the first byte.
            begun=esp_ota_begin(place,OTA_WITH_SEQUENTIAL_WRITES,&writing)==ESP_OK;
            step=begun?NotFetched:NotWritten;
            mbedtls_sha256_context hash;mbedtls_sha256_init(&hash);mbedtls_sha256_starts(&hash,0);
            uint32_t got=0;bool wrote=begun;
            while(wrote && got<offer.size && millis()-began<=mostMs) {
                const int n=::recv(socket,piece,std::min<uint32_t>(pieceBytes,offer.size-got),0);
                if(n<=0)break;
                mbedtls_sha256_update(&hash,piece,static_cast<size_t>(n));
                if(esp_ota_write(writing,piece,static_cast<size_t>(n))!=ESP_OK){wrote=false;step=NotWritten;break;}
                got+=static_cast<uint32_t>(n);received=got;
            }
            uint8_t digest[32]{};
            mbedtls_sha256_finish(&hash,digest);mbedtls_sha256_free(&hash);
            if(wrote && got==offer.size) {
                // All of it, and no more: a server with more to say is not serving this image.
                uint8_t more;
                const timeval brief{0,200000};
                setsockopt(socket,SOL_SOCKET,SO_RCVTIMEO,&brief,sizeof brief);
                const bool over=::recv(socket,&more,1,0)==1;
                if(over || memcmp(digest,offer.sha256,32))step=NotTheSame;
                else {
                    // The chip's own check of the image as written, then the word that it starts next.
                    begun=false;
                    step=esp_ota_end(writing)==ESP_OK && esp_ota_set_boot_partition(place)==ESP_OK?Fetched:NotWritten;
                }
            }
        }
        if(begun)esp_ota_abort(writing);
        free(piece);
        ::close(socket);
        return step;
    }
};
} // namespace skateboard::platform::esp32c5
