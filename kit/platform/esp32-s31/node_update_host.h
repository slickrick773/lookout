#pragma once
// Platform, ESP32-S31 under ESP-IDF: the side of a node update that gives the image (core/node_link.h,
// Update; platform/esp32-c5/node_update.h is the node's side, and platform/esp32-c5/node_update_host.h this
// same side on a C5 under Arduino). It is an access point raised beside the station on the node link's
// meeting channel, so that the link goes on working while a node is joined, and it serves an image to one
// node at a time on a port of its own address (image_serve.h).
//
// The station is node_radio.h's, already up: begin() adds the access point to it and end() takes it away
// again, leaving the station on the channel it is given, so a board can do this for a while and go back to
// what it was doing without starting again. The link's peers are the station's and are not touched.
//
// It knows nothing of what the image is or where it is kept. The network's name and passphrase are the
// product's to make, new for each run; they are handed to a driver that keeps what it is told in memory
// (node_radio.h starts it so) and are written nowhere.
//
// begin() and end() are for one task, and never while another is inside serve(). serve() waits.
//
// signedBy() is the check a node makes of an offer (platform/esp32-c5/node_update.h, signedBy), for a board
// that will not offer what a node would refuse: ECDSA on the P-256 curve over the SHA-256 of core's
// signedBytes(), the key 65 bytes (04, X, Y), the signature r then s.
#include "image_serve.h"
#include "skateboard/core/node_link.h"
#include <cstring>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <esp_wifi_default.h>
#include <psa/crypto.h>
namespace skateboard::platform::esp32s31 {
class NodeUpdateHost {
public:
    using Read=ImageServe::Read;
    using Served=ImageServe::Served;
    using Offer=core::nodelink::Offer;

    // True if the offer's signature is this key's over what the offer says the image is.
    static bool signedBy(const Offer& offer,const uint8_t key[65]) {
        uint8_t message[core::nodelink::signedSize];
        core::nodelink::signedBytes(offer,message);
        if(psa_crypto_init()!=PSA_SUCCESS)return false;
        psa_key_attributes_t how=PSA_KEY_ATTRIBUTES_INIT;
        psa_set_key_type(&how,PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1));
        psa_set_key_bits(&how,256);
        psa_set_key_usage_flags(&how,PSA_KEY_USAGE_VERIFY_MESSAGE);
        psa_set_key_algorithm(&how,PSA_ALG_ECDSA(PSA_ALG_SHA_256));
        psa_key_id_t held=0;
        if(psa_import_key(&how,key,65,&held)!=PSA_SUCCESS)return false;      // Not a point on the curve is refused here.
        const bool good=psa_verify_message(held,PSA_ALG_ECDSA(PSA_ALG_SHA_256),message,sizeof message,offer.signature,sizeof offer.signature)==PSA_SUCCESS;
        psa_destroy_key(held);
        return good;
    }

    // The access point and the listening port. False if either would not start, and then nothing is left
    // raised. No passphrase is an open network; otherwise 8 to 63 letters.
    static bool begin(const char* network,const char* passphrase,uint8_t channel,uint16_t port) {
        State& s=state();
        end(channel);
        const size_t name=network?strnlen(network,33):0,pass=passphrase?strnlen(passphrase,64):0;
        if(!name || name>32 || (pass && pass<8) || pass>63)return false;
        if(esp_wifi_set_storage(WIFI_STORAGE_RAM)!=ESP_OK)return false;      // The passphrase stays in memory.
        if(!s.netif)s.netif=esp_netif_create_default_wifi_ap();              // Once: it gives a joined node its address.
        if(!s.netif)return false;
        bool listening=false;
        esp_wifi_get_promiscuous(&listening);
        wifi_config_t c{};
        std::memcpy(c.ap.ssid,network,name);c.ap.ssid_len=static_cast<uint8_t>(name);
        std::memcpy(c.ap.password,passphrase,pass);
        c.ap.channel=channel;c.ap.authmode=pass?WIFI_AUTH_WPA2_PSK:WIFI_AUTH_OPEN;c.ap.pairwise_cipher=WIFI_CIPHER_TYPE_CCMP;
        c.ap.max_connection=2;c.ap.beacon_interval=100;c.ap.dtim_period=1;
        // The interface first, as the driver wants it, then what it is to be: for the moment between the two it
        // stands with the driver's own settings, and nothing is listening on it yet.
        if(esp_wifi_set_mode(WIFI_MODE_APSTA)!=ESP_OK)return false;
        s.raised=true;
        const bool set=esp_wifi_set_config(WIFI_IF_AP,&c)==ESP_OK;
        std::memset(&c,0,sizeof c);
        if(!set){end(channel);return false;}
        esp_wifi_set_ps(WIFI_PS_NONE);
        if(listening)esp_wifi_set_promiscuous(true);                         // A board that overhears goes on overhearing.
        s.listener=ImageServe::listenOn(port);
        if(s.listener<0){end(channel);return false;}
        return true;
    }
    // The access point taken away and the station left on `channel`. True if the radio took both, or
    // nothing was raised.
    static bool end(uint8_t channel) {
        State& s=state();
        ImageServe::stopListening(s.listener);s.listener=-1;
        if(!s.raised)return true;
        s.raised=false;
        bool listening=false;
        esp_wifi_get_promiscuous(&listening);
        const bool back=esp_wifi_set_mode(WIFI_MODE_STA)==ESP_OK;
        const bool there=esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE)==ESP_OK;
        esp_wifi_set_ps(WIFI_PS_NONE);
        if(listening)esp_wifi_set_promiscuous(true);
        return back && there;
    }
    static bool up() {return state().listener>=0;}
    // How many have joined the access point now.
    static unsigned joined() {
        wifi_sta_list_t list{};
        return state().raised && esp_wifi_ap_get_sta_list(&list)==ESP_OK && list.num>0?static_cast<unsigned>(list.num):0;
    }
    // As ImageServe::serve, on this board's port.
    static Served serve(uint32_t size,Read read,void* context,uint8_t* buffer,size_t bufferBytes,std::atomic<uint32_t>& sent,uint32_t waitMs,const std::atomic<bool>* stop=nullptr) {
        return ImageServe::serve(state().listener,size,read,context,buffer,bufferBytes,sent,waitMs,stop);
    }

private:
    struct State {int listener=-1;bool raised=false;esp_netif_t* netif=nullptr;};
    static State& state() {static State s;return s;}
};
} // namespace skateboard::platform::esp32s31
