// Bench only. Persist boundaries outside radio callbacks. No per-record flash writes.
#pragma once
#include "bench_return.h"
#include <Preferences.h>
namespace returnio {
static Preferences prefs;
static benchreturn::Capture capture;
static bool ok=false;
#ifdef LOOKOUT_PRODUCTIVE_BENCH
static bool adaptive=true;
#endif
static void save() {
    ok=ok && prefs.putBytes("record",&capture.record,sizeof capture.record)==sizeof capture.record;
}
static void start() {
#ifdef LOOKOUT_NODE_VISIT_BENCH
    ok=prefs.begin("visitbench2",false);
#else
    ok=prefs.begin("returnbench",false);
#endif
    if(ok && prefs.isKey("record"))
        ok=prefs.getBytesLength("record")==sizeof capture.record &&
            prefs.getBytes("record",&capture.record,sizeof capture.record)==sizeof capture.record &&
            capture.record.state<=benchreturn::Interrupted;
    if(ok && capture.boot(millis()))save();
}
static void tick() {
    if(ok && capture.finish(millis()))save();
}
static void poll() {
    tick();
    static char line[20];static size_t used=0;
    for(unsigned budget=0;budget<64 && Serial.available();++budget) {
        const int c=Serial.read();
        if(c=='\r')continue;
        if(c!='\n') {
            if(c<32 || c>126)used=sizeof line;
            else if(used<sizeof line)line[used++]=char(c);
            continue;
        }
        bool accepted=false;
        if(used<sizeof line) {
            line[used]=0;
#ifdef LOOKOUT_NODE_VISIT_BENCH
#ifdef LOOKOUT_PRODUCTIVE_BENCH
            if(!strcmp(line,"MODE,0") || !strcmp(line,"MODE,1")) {
                adaptive=line[5]=='1';Serial.printf("MODE,%u\n",unsigned(adaptive));
                used=0;continue;
            }
#endif
            unsigned channel=0;char extra=0;
            if(sscanf(line,"GAP,%u%c",&channel,&extra)==1 && channel<166 && ok) {
                const auto& r=capture.record;
                const auto& t=r.timing[channel];
                Serial.printf("GAP,%lu,%lu,%u,%lu,%lu\n",(unsigned long)r.run,(unsigned long)r.state,
                              channel,(unsigned long)t.count,(unsigned long)t.longest);
                used=0;continue;
            }
#endif
            if(!strcmp(line,"READ"))accepted=ok;
            else if(!strncmp(line,"ARM,",4) || !strncmp(line,"START,",6) || !strncmp(line,"FREEZE,",7)) {
                uint32_t id=0;
                for(const char* p=strchr(line,',')+1;*p;++p) {
                    if(*p<'0' || *p>'9' || id>(UINT32_MAX-unsigned(*p-'0'))/10){id=0;break;}
                    id=id*10+unsigned(*p-'0');
                }
                if(ok && id) {
                    bool changed=false;
                    if(line[0]=='A')changed=capture.arm(id);
                    else if(line[0]=='S')changed=capture.startLive(id,millis());
                    else changed=capture.freeze(id);
                    if(changed){save();accepted=ok;}
                    else accepted=id==capture.record.run &&
                        ((line[0]=='S' && capture.record.state==benchreturn::Running) ||
                         (line[0]=='F' && capture.record.state==benchreturn::Frozen));
                }
            }
        }
        used=0;
        const auto& r=capture.record;
        Serial.printf("NR1,%u,%lu,%lu,%lu,%lu,%lu,%lu\n",unsigned(accepted),(unsigned long)r.run,
            (unsigned long)r.state,(unsigned long)r.masks[0],(unsigned long)r.masks[1],
            (unsigned long)r.visits[0],(unsigned long)r.visits[1]);
    }
}
}
