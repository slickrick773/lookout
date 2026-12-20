// Bench only (env node_154_bench): the node's 802.15.4 radio listening, channels 11 to 26 in
// turn, half a second each. Every ten seconds, counts only: frames on each channel, networks
// (PANs) heard and what each looks like, devices heard. No address leaves the board.
#ifdef LOOKOUT_NODE_154_BENCH
#include <Arduino.h>
#include "esp32-c5/ieee802154_listen.h"
namespace c5=skateboard::platform::esp32c5;namespace z=skateboard::core::ieee802154;
static uint32_t frames[27],kinds[5],families[3],secured=0,unread=0;
static uint16_t pans[64];static uint8_t panFamily[64];static size_t panCount=0;
static uint64_t devices[256];static size_t deviceCount=0;
static void note(const c5::Ieee802154Listen::Heard& h) {
    if(h.channel>=11 && h.channel<=26)++frames[h.channel];
    z::Frame f;
    if(!z::read(h.psdu,h.length<c5::Ieee802154Listen::kept?h.length:c5::Ieee802154Listen::kept,f)){++unread;return;}
    ++kinds[size_t(f.kind)<5?size_t(f.kind):4];++families[size_t(f.family)];secured+=f.secured;
    if(f.hasPan && f.panId!=0xFFFF) {
        size_t i=0;while(i<panCount && pans[i]!=f.panId)++i;
        if(i==panCount && panCount<64){pans[panCount]=f.panId;panFamily[panCount]=0;++panCount;}
        if(i<panCount && f.family!=z::Family::Unknown)panFamily[i]=uint8_t(f.family);
    }
    if(f.source.known()) {
        uint64_t key=uint64_t(f.source.mode)<<56;for(int i=0;i<(f.source.mode==3?8:2);++i)key^=uint64_t(f.source.bytes[i])<<(8*i);
        if(f.source.mode==2)key^=uint64_t(f.panId)<<16;
        size_t i=0;while(i<deviceCount && devices[i]!=key)++i;
        if(i==deviceCount && deviceCount<256)devices[deviceCount++]=key;
    }
}
void setup() {
    Serial.begin(115200);delay(300);
    const bool up=c5::Ieee802154Listen::begin();
    Serial.printf("Z154,start,up=%d\n",up);
}
void loop() {
    static uint8_t ch=11;static uint32_t told=0;
    c5::Ieee802154Listen::channel(ch);
    const uint32_t began=millis();
    while(millis()-began<500){c5::Ieee802154Listen::take(note);delay(5);}
    ch=ch==26?11:uint8_t(ch+1);
    if(millis()-told>=10000) {
        told=millis();
        unsigned zig=0,thr=0;for(size_t i=0;i<panCount;++i){zig+=panFamily[i]==1;thr+=panFamily[i]==2;}
        Serial.printf("Z154,frames=");for(int c=11;c<=26;++c)Serial.printf("%s%lu",c==11?"":"/",static_cast<unsigned long>(frames[c]));
        Serial.printf(",beacon=%lu,data=%lu,ack=%lu,command=%lu,secured=%lu,unread=%lu,zigbee_frames=%lu,thread_frames=%lu,pans=%u,zigbee_pans=%u,thread_pans=%u,devices=%u,lost=%lu\n",
                      static_cast<unsigned long>(kinds[0]),static_cast<unsigned long>(kinds[1]),static_cast<unsigned long>(kinds[2]),static_cast<unsigned long>(kinds[3]),
                      static_cast<unsigned long>(secured),static_cast<unsigned long>(unread),static_cast<unsigned long>(families[1]),static_cast<unsigned long>(families[2]),
                      unsigned(panCount),zig,thr,unsigned(deviceCount),static_cast<unsigned long>(c5::Ieee802154Listen::lost()));
    }
}
#endif
