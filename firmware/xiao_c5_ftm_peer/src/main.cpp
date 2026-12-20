// Bench fixture: an access point that says it answers Wi-Fi ranging (FTM), or with
// LOOKOUT_FTM_PEER_RESPONDER=0 one that does not. Nothing is meant to join it: the
// passphrase is drawn at start and never shown. Serial carries counts only.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_random.h>

#ifndef LOOKOUT_BUILD
#define LOOKOUT_BUILD "DEV"
#endif
#ifndef LOOKOUT_FTM_PEER_RESPONDER
#define LOOKOUT_FTM_PEER_RESPONDER 1
#endif
#ifndef LOOKOUT_FTM_PEER_CHANNEL
#define LOOKOUT_FTM_PEER_CHANNEL 6
#endif

static const char* const name=LOOKOUT_FTM_PEER_RESPONDER?"BENCH-FTM-ON":"BENCH-FTM-OFF";
static bool up=false;

void setup() {
    Serial.begin(115200);
    Serial.setTxTimeoutMs(0);
    char passphrase[17];
    for(size_t i=0;i<sizeof passphrase-1;++i)passphrase[i]="0123456789abcdef"[esp_random()&15];
    passphrase[sizeof passphrase-1]=0;
    WiFi.mode(WIFI_AP);
    up=WiFi.softAP(name,passphrase,LOOKOUT_FTM_PEER_CHANNEL,0,1,LOOKOUT_FTM_PEER_RESPONDER!=0);
}

void loop() {
    static uint32_t told=0;
    if(millis()-told>=10000 || !told) {
        told=millis()|1;
        Serial.printf("FTMPEER,build=%s,up=%d,channel=%d,responder=%d,stations=%d\n",LOOKOUT_BUILD,up,LOOKOUT_FTM_PEER_CHANNEL,
                      LOOKOUT_FTM_PEER_RESPONDER,WiFi.softAPgetStationNum());
    }
    delay(50);
}
