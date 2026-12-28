#include "../firmware/ws_c5_35/src/bench_fixture_ble.h"
#include "../firmware/ws_c5_35/src/watchlist_data.h"
#include "ble_watchlist.h"
#include <cassert>
#include <cstdio>
#include <string>

int main() {
    using namespace fixtureble;
    const Watchlist list{lookout::watchdata::entries,std::size(lookout::watchdata::entries),
                         lookout::bleWatchShippedEntries,lookout::bleWatchShipped};
    DeviceTracker tracker;tracker.watch(&list);
    DeviceKind::Sighting s[]={
        {{0xc2,0,0,0,0x20,2},"SYNTH FLIPPER",true,noCompany,-50,0x3082},
        {{0xc2,0,0,0,0x20,19},"Flipper SYNTH",true,noCompany,-53},
        {{0xc2,0,0,0,0x20,22},"SYNTH FLIPPER",true,noCompany,-48,0x3081},
        {{0xc2,0,0,0,0x20,23},"SYNTH FLIPPER",true,noCompany,-60,0x3083}};
    assert(sightings(s,4)==15 && tracker.pass(s,4,1000));
    auto table=tracker.store().acquire();
    auto full=classify(15,0,table.operator->(),list);
    const int makers=static_cast<int>(std::size(lookout::watchdata::entries));   // Bluetooth rules are numbered after the maker prefixes.
    const auto line=[&](uint16_t service,const char* name) {                       // Where the list has it, wherever that is.
        for(std::size_t i=0;i<lookout::bleWatchShipped;++i){const auto& e=lookout::bleWatchShippedEntries[i];
            if(e.service==service && !std::strcmp(e.nameStarts,name))return makers+static_cast<int>(i)+1;}
        return -1;
    };
    const int expected[]={line(0x3082,""),line(0,"Flipper"),line(0x3081,""),line(0x3083,"")};
    for(unsigned i=0;i<4;++i)assert(full.rule[i]==expected[i] && full.evidence[i]==2);
    assert(full.faults==0);
    assert(tracker.pass(s,1,1001)); // Same second, three old rows still present.
    auto next=tracker.store().acquire();
    auto current=classify(sightings(s,1),0,next.operator->(),list);
    assert(current.faults==0 && current.rule[0]==expected[0] && current.rule[1]==-1);
    DeviceTable missing=*next.operator->();missing.count=1;
    auto partial=classify(15,0,&missing,list);
    assert(partial.faults==8 && partial.rule[0]==expected[0] && partial.rule[1]==-1);
    assert(classify(1,2,nullptr,list).faults==10);
    assert(classify(0,3,nullptr,list).heard==0);
    s[0].randomAddress=false;assert(!sightings(s,1));
    s[0].randomAddress=true;s[0].address[3]=1;assert(!sightings(s,1));
    uint8_t trackerAddress[]={0xc2,0,0,0,0x20,28};
    assert(slot(trackerAddress,true)==7 && slot(trackerAddress,false)==-1);
#ifdef LOOKOUT_TRACKER_RECEIPTS
    DeviceKind::Sighting tag[]={
        {{0xc2,0,0,0,0x20,28},"SYNTH TRACKER 08C3",true,0x08C3,-55}};
    DeviceTracker tagTracker;tagTracker.watch(&list);
    assert(sightings(tag,1)==128 && tagTracker.pass(tag,1,1000));
    auto tagTable=tagTracker.store().acquire();
    auto receipt=classify(128,0,tagTable.operator->(),list);
    assert(receipt.faults==0 && receipt.rule[7]>0 && receipt.evidence[7]>=0);
    Run tagRun;std::string wire;
    auto append=[&](const char* format,auto... args){
        char line[192];std::snprintf(line,sizeof line,format,args...);wire+=line;
    };
    tagRun.command("ARM,1",0,append);tagRun.pass(1,receipt,append);
    assert(wire.find("BF1,P,1,1,0,128,")!=std::string::npos);
    return 0;
#endif
    Run run;std::string out;
    auto print=[&](const char* format,auto... args){
        char line[128];std::snprintf(line,sizeof line,format,args...);out+=line;
    };
    run.command("ARM,4294967296",9,print);run.command("ARM,0",9,print);
    run.pass(9,full,print);assert(out.empty());
    run.command("ARM,7",10,print);run.command("ARM,7",11,print);
    run.command("ARM,8",11,print);run.command("END,8",11,print);
    run.pass(11,full,print);run.pass(13,partial,print);
    run.command("END,7",13,print);run.pass(14,full,print);
    run.command("END,7",14,print);run.command("ARM,7",14,print);
    assert(out=="BF1,ARM,7,10\nBF1,ARM,7,10\n"
        "BF1,P,7,11,0,15,"+std::to_string(expected[0])+",2,"+std::to_string(expected[1])+",2,"+std::to_string(expected[2])+",2,"+std::to_string(expected[3])+",2\n"
        "BF1,P,7,13,24,15,"+std::to_string(expected[0])+",2,-1,-1,-1,-1,-1,-1\n"
        "BF1,END,7,10,13,24\nBF1,END,7,10,13,24\n");
    run.command("ARM,8",16,print);assert(run.active && run.base==16 && run.faults==0);
    run.command("SYNC",17,print);
    assert(!run.active && run.id==8 && out.find("BF1,SYNC,8\n")!=std::string::npos);
    run.command("ARM,9",18,print);
    run.command("END,8",18,print);
    assert(run.active && run.base==18 && run.id==9);
    run.pass(19,full,print);
    run.command("END,9",19,print);
    assert(!run.active && out.find("BF1,END,9,18,19,0\n")!=std::string::npos);
}
