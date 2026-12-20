#include "../firmware/ws_c5_35/src/battery_delivery.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
using namespace batterybench;
// Exercise the firmware command/checkpoint path with an in-memory NVS blob.
static std::vector<uint8_t> blob;
struct Preferences {
    bool begin(const char*,bool){return true;}
    bool isKey(const char*){return !blob.empty();}
    size_t getBytesLength(const char*){return blob.size();}
    size_t getBytes(const char*,void* dst,size_t n){memcpy(dst,blob.data(),n);return n;}
    size_t putBytes(const char*,const void* src,size_t n){
        auto* bytes=static_cast<const uint8_t*>(src);blob.assign(bytes,bytes+n);return n;
    }
};
static uint32_t now;
static uint32_t millis(){return now;}
static bool on=true;
static int guard;
static void portENTER_CRITICAL(int*){}
static void portEXIT_CRITICAL(int*){}
static struct {
    std::string response;
    int available(){return 0;}
    int read(){return -1;}
    template<class... Args> void printf(const char* format,Args... args){
        char buf[160];std::snprintf(buf,sizeof buf,format,args...);response=buf;
    }
} Serial;
#include "../firmware/ws_c5_35/src/battery_delivery_io.h"
static void command(std::string line){batteryCommand(line.data());}
int main() {
    batteryBegin();command("ARM,1,0B0C0D");assert(Serial.response=="HD1,1,1,1,0,0,0,0,0,1\n");
    batteryBegin();on=false;command("START,1");assert(batteryCapture.r.status==Armed);
    on=true;now=UINT32_MAX-1000;command("START,1");
    const uint8_t correct[]={11,12,13},other[]={21,22,23};
    uint8_t address[]={2,0,0,0x41,0,19};
    batteryCapture.observe(other,6,address,true,now);assert(!batteryCapture.r.reports);
    now+=2000;batteryCapture.observe(correct,6,address,true,now);
    address[3]=0x42;address[5]=0;batteryCapture.observe(correct,9,address,false,now);
    now+=4000;batteryCapture.observe(correct,9,address,true,now);pollBattery();command("READ");
    assert(Serial.response=="HD1,1,1,2,524288,1,2,2000,6000,1\n");
    const auto checkpoint=blob;
    now+=duration;batteryCapture.observe(correct,9,address,true,now);pollBattery();
    batteryBegin();command("READ");assert(Serial.response=="HD1,1,1,3,524288,1,2,2000,6000,1\n");
    blob=checkpoint;batteryBegin();command("READ");
    assert(Serial.response=="HD1,1,1,4,524288,1,2,2000,6000,1\n");
    command("ARM,2,0b0c0d");command("START,2");now+=duration;pollBattery();batteryBegin();command("READ");
    assert(Serial.response=="HD1,1,2,5,0,0,0,0,0,1\n");
    command("ARM,3,0b0c0d");command("START,3");
    address[4]=1;batteryCapture.observe(correct,9,address,true,now);
    command("END,3");batteryBegin();command("READ");assert(Serial.response=="HD1,1,3,3,0,0,1,0,0,1\n");
    command("ARM,2,0b0c0d");assert(Serial.response[4]=='0');
}
