"""Registry-prefix regression: synthetic host suffixes, never field captures."""
from pathlib import Path
import importlib.util
import io
import contextlib
import os
import subprocess
import tempfile
import sys
sys.dont_write_bytecode=True

root=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('watchgen',root/'tools/watchlist_from_csv.py')
gen=importlib.util.module_from_spec(spec)
spec.loader.exec_module(gen)
with tempfile.TemporaryDirectory(prefix='lookout-watchlist-test-') as temp:
    temp=Path(temp)
    base=temp/'base.csv'
    base.write_text('oui,vendor,category,confidence,notes\n02:00:00,TEST MAKER,dashcam,medium,synthetic\n')
    plain=io.StringIO()
    with contextlib.redirect_stdout(plain):gen.main(base)
    assert 'entries[1]' in plain.getvalue() and '--supplement' not in plain.getvalue()
    raised=io.StringIO()
    with contextlib.redirect_stdout(raised):gen.main(base,raised=['TEST MAKER'])
    assert 'watchAlert' in raised.getvalue()
    out=io.StringIO()
    with contextlib.redirect_stdout(out):
        gen.main(base,supplements=[root/'data/watchlist_supplement.csv'])
    assert 'entries[183]' in out.getvalue() and '0xC0,0xD3,0x91,0xE0' in out.getvalue()
    # A drop row takes a prefix out wherever it came from, and only that prefix.
    less=temp/'less.csv'
    less.write_text('oui,vendor,category,confidence,notes\n02:00:00,TEST MAKER,dashcam,drop,synthetic\n02:00:01,TEST MAKER,dashcam,high,synthetic\n')
    gone=io.StringIO()
    with contextlib.redirect_stdout(gone):gen.main(base,supplements=[less])
    assert 'entries[1]' in gone.getvalue() and '0x02,0x00,0x01' in gone.getvalue() and '0x02,0x00,0x00' not in gone.getvalue()
    # The cameras, read back from the shipped header: fixed cameras mark and log,
    # dash and action cameras alert, and every one is in the cameras family.
    import re
    shipped=(root/'firmware/ws_c5_35/src/watchlist_data.h').read_text()
    lines=re.findall(r'\{\{[^}]*\},"([^"]*)",(\d+),skateboard::core::(\w+)\},\s*// ([a-z-]+)',shipped)
    families=[int(x) for x in re.search(r'families\[\d+\]=\{([^}]*)\}',shipped).group(1).split(',')]
    assert len(lines)==len(families)==267
    # What each maker makes, for the alert's row: one for every entry, by the category beside it.
    said=[int(x) for x in re.search(r'kinds\[\d+\]=\{([^}]*)\}',shipped).group(1).split(',')]
    words=re.search(r'words\[kindCount\]=\{([^}]*)\}',(root/'src/alert_family.h').read_text()).group(1).replace('"','').split(',')
    wanted={'alpr':'PLATE READER','bodycam':'BODY CAM','ip-camera':'CAMERA','dashcam':'DASH CAM','action-cam':'ACTION CAM','drone':'DRONE',
            'vehicle':'VEHICLE','radio':'RADIO','radar':'RADAR','lightbar':'LIGHTBAR','sensor':'SENSOR','train':'TRAIN GEAR','medical':'MEDICAL GEAR'}
    assert len(said)==267 and all(words[kind]==wanted[category] for (_,_,_,category),kind in zip(lines,said))
    assert all(family==6 for (_,_,_,category),family in zip(lines,families) if category in('radio','radar','lightbar','sensor'))
    kinds={}
    for (label,bits,tier,category),family in zip(lines,families):
        kinds.setdefault(category,[]).append((label,tier))
        if category in('ip-camera','dashcam','action-cam'):assert family==1,label
    assert all(tier=='watchCorroborate' for _,tier in kinds['ip-camera']) and len(kinds['ip-camera'])==71
    assert all(tier=='watchAlert' for _,tier in kinds['action-cam']) and len(kinds['action-cam'])==11
    assert all(tier=='watchAlert' for label,tier in kinds['dashcam'] if label!='LYTX') and len(kinds['dashcam'])==15
    labels=[label for label,_,_,_ in lines]
    # More of L-3 and DJI, Osmo's cameras and Nexar's alert, Autel and Parrot mark the
    # row; the block no registry file holds is gone. Peplink and Inseego mark the row,
    # as Cradlepoint and AirLink do.
    assert labels.count('L3 MOBILEVIS')==3 and labels.count('DJI')==14 and labels.count('PARROT')==5 and labels.count('PEPLINK')==6
    assert labels.count('INSEEGO')==5 and labels.count('AUTEL')==1 and labels.count('GENETEC')==4 and '0xA4,0x14,0xF2' not in shipped
    for label,tier,family in(('DJI OSMO','watchAlert',1),('NEXAR','watchAlert',1),('PEPLINK','watchCorroborate',4),('INSEEGO','watchCorroborate',4),
                             ('CRADLEPOINT','watchCorroborate',4),('AIRLINK','watchCorroborate',4),
                             ('AUTEL','watchCorroborate',3),('PARROT','watchCorroborate',3)):
        assert all(t==tier and f==family for (l,_,t,_),f in zip(lines,families) if l==label),label
    assert labels.count('TATTILE')==48 and labels.count('YUNEEC')==1 and labels.count('MOTIVE')==1
    for label,category,family in(('TATTILE','alpr',1),('YUNEEC','drone',3)):
        assert all(t=='watchAlert' and c==category and f==family for (l,_,t,c),f in zip(lines,families) if l==label),label
    assert labels.count('HIKVISION')==1 and 'DAHUA' not in labels and 'EZVIZ' not in labels   # Too many blocks for the list.
    for broad in('TP-LINK','AMAZON','GOOGLE','ANKER','UBIQUITI','GARMIN','NEST'):assert broad not in labels
    cpp=temp/'check.cpp'
    cpp.write_text(r'''
#include "firmware/ws_c5_35/src/watchlist_data.h"
#include "src/ble_watchlist.h"
#include "src/name_watchlist.h"
#include "src/alert_timing_fixture.h"
#include <cassert>
#include <tuple>
#include <cstring>
int main(){
    using namespace skateboard::core;
    const auto& entries=lookout::watchdata::entries;
    const Watchlist list{entries,sizeof entries/sizeof entries[0]};
    const Watchlist ble{nullptr,0,lookout::bleWatchShippedEntries,lookout::bleWatchShipped};
    for(uint16_t service:{uint16_t(0xFE33),uint16_t(0xFE65)}){
        const auto w=ble.matchBle(noCompany,"",service);
        assert(w && !std::strcmp(ble.label(w),"TRACKER") && ble.tier(w)==watchCorroborate);
        assert(ble.alertAfterMinutes(w)==LOOKOUT_TRACKER_MINUTES);
    }
    for(uint8_t first:{uint8_t(0x40),uint8_t(0x41)}){   // Find Hub: the service with what its data begins with, never the service alone.
        const auto w=ble.matchBle(noCompany,"",0xFEAA,bleDataBegins(first));
        assert(w && !std::strcmp(ble.label(w),"FIND HUB TAG") && ble.tier(w)==watchCorroborate && ble.alertAfterMinutes(w)==LOOKOUT_TRACKER_MINUTES);
    }
    assert(!ble.matchBle(noCompany,"",0xFEAA) && !ble.matchBle(noCompany,"",0xFEAA,bleDataBegins(0x00)));
    for(const uint16_t service:{uint16_t(0xFC70),uint16_t(0xFC6D)}){         // Motive by Bluetooth, beside its address block: one label, so one group.
        const auto w=ble.matchBle(noCompany,"",service);
        assert(w && !std::strcmp(ble.label(w),"MOTIVE") && ble.tier(w)==watchAlert && !ble.alertAfterMinutes(w));
    }
    assert(!std::strcmp(ble.label(ble.matchBle(0x036E,"")),"MOTIVE") && !ble.matchBle(0x036D,"") && !ble.matchBle(noCompany,"",0xFC71) && !ble.matchBle(noCompany,"",0xFC6E));
    const auto chipolo=ble.matchBle(0x08C3,"");
    assert(chipolo && ble.alertAfterMinutes(chipolo)==LOOKOUT_TRACKER_MINUTES);
    for(uint16_t service:{uint16_t(0x3081),uint16_t(0x3082),uint16_t(0x3083)}){
        const auto w=ble.matchBle(noCompany,"",service);
        assert(w && !std::strcmp(ble.label(w),"FLIPPER") && ble.tier(w)==watchAlert);
    }
    const auto namedFlipper=ble.matchBle(noCompany,"Flipper TEST");
    assert(namedFlipper && ble.tier(namedFlipper)==watchAlert);
    assert(!ble.matchBle(noCompany,"NotFlipper"));
    const Watchlist names{nullptr,0,nullptr,0,lookout::nameWatchShippedEntries,lookout::nameWatchShipped};
    const auto pineapple=names.matchName("Pineapple_TEST");
    assert(pineapple && !std::strcmp(names.label(pineapple),"PINEAPPLE") && names.tier(pineapple)==watchAlert);
    assert(!names.matchName("NotPineapple_TEST"));
    assert(!ble.matchBle(noCompany,"",0xFEAA)); // Ordinary Eddystone is not proof of a tracker.
    assert(ble.tier(ble.matchBle(0x0E29,""))==watchAlert && ble.tier(ble.matchBle(noCompany,"",0x3080))==watchAlert && !ble.matchBle(0x0FBA,"") && !ble.matchBle(noCompany,"",0x3084));
    assert(ble.tier(ble.matchBle(noCompany,"BodyWorn TEST"))==watchWarn);
    assert(ble.tier(ble.matchBle(noCompany,"Pigvision TEST"))==watchWarn && ble.tier(ble.matchBle(0x0FB2,""))==watchWarn);
    for(uint16_t service:{0x3100,0x3200,0x3300,0x3400,0x3500})assert(ble.tier(ble.matchBle(noCompany,"",service))==watchCorroborate);   // Marked only.
    assert(ble.tier(ble.matchBle(noCompany,"Flock TEST"))==watchAlert);
    assert(!ble.matchBle(noCompany,"NotFlock"));
    // Flock's battery pack (made-up serial numbers): the pack's own name HIGH; a name that only begins
    // Penguin, or its maker's number, MED; a dated serial number alone marks the row.
    for(const char* name:{"Penguin","Penguin-0000000000","FS Ext Battery"}){
        const uint8_t tier=name[0]=='F'?watchAlert:watchWarn;
        const auto w=ble.matchBle(noCompany,name);
        assert(w && !std::strcmp(ble.label(w),"FLOCK BATTERY") && ble.tier(w)==tier);
        assert(ble.tier(ble.matchBle(0x09C8,name))==tier);
    }
    const auto xuntong=ble.matchBle(0x09C8,"");
    assert(xuntong && !std::strcmp(ble.label(xuntong),"FLOCK BATTERY") && ble.tier(xuntong)==watchWarn);
    const auto dated=ble.matchBle(noCompany,"6031500001");
    assert(dated && !std::strcmp(ble.label(dated),"FLOCK BATTERY") && ble.tier(dated)==watchCorroborate && ble.tier(ble.matchBle(0x09C8,"6031500001"))==watchWarn);
    assert(!ble.matchBle(noCompany,"6131500001") && !ble.matchBle(noCompany,"603150000"));
    assert(ble.tier(ble.matchBle(0x009E,"Penguin"))==watchWarn);       // As one was heard: told, as a medium alert.
    assert(!ble.matchBle(noCompany,"My Penguin") && !ble.matchBle(0x09C9,""));
    // The list's size: Skateboard numbers a match in two bytes. The firmware keeps one spare
    // prefix and one spare Bluetooth entry for the bench.
    assert(list.count+1+lookout::bleWatchShipped+1+lookout::nameWatchShipped<=Watchlist::most);
    // Cameras by maker, with invented host suffixes: a dash camera and an action camera alert, a
    // fixed camera marks the row, and the block next door is nobody's.
    auto maker=[&](std::initializer_list<uint8_t> prefix,const char* label,uint8_t tier){
        uint8_t a[6]={0,0,0,0,0,1};unsigned n=0;for(uint8_t b:prefix)a[n++]=b;
        const auto w=list.match(a);
        return w && !std::strcmp(list.label(w),label) && list.tier(w)==tier && lookout::watchdata::families[w-1]==1;
    };
    assert(maker({0x00,0x25,0x42},"BLACKVUE",watchAlert) && maker({0xB8,0x59,0xC8},"70MAI",watchAlert));
    assert(maker({0xD4,0xD9,0x19},"GOPRO",watchAlert) && maker({0xF0,0x55,0x82},"INSTA360",watchAlert));
    assert(maker({0x64,0x9A,0x63},"RING",watchCorroborate) && maker({0xFC,0x9C,0x98},"ARLO",watchCorroborate));
    assert(maker({0xA0,0xFF,0x0C},"HIKVISION",watchCorroborate) && maker({0x00,0x40,0x8C},"AXIS",watchCorroborate));
    for(std::initializer_list<uint8_t> near:{std::initializer_list<uint8_t>{0x00,0x25,0x43},{0xD4,0xD9,0x1A},{0x64,0x9A,0x62},{0xA0,0xFF,0x0D}}){
        uint8_t a[6]={0,0,0,0,0,1};unsigned n=0;for(uint8_t b:near)a[n++]=b;
        assert(!list.match(a));
    }
    {   // A part of a block (28 bits): Netradyne's sixteenth, and not the sixteenths beside it.
        uint8_t a[6]={0xCC,0xC2,0x61,0x30,0,1};
        for(int fourth=0;fourth<256;++fourth){
            a[3]=static_cast<uint8_t>(fourth);const auto w=list.match(a);
            assert((w && !std::strcmp(list.label(w),"NETRADYNE"))==(fourth>=0x30 && fourth<=0x3F));
        }
    }
    {   // Tattile and Yuneec: inside a block, and just outside it.
        const auto label=[&](std::initializer_list<uint8_t> of){uint8_t a[6];unsigned n=0;for(uint8_t b:of)a[n++]=b;const auto w=list.match(a);return w?list.label(w):"";};
        assert(!std::strcmp(label({0x00,0x20,0x31,0,0,1}),"TATTILE") && !*label({0x00,0x20,0x32,0,0,1}));
        assert(!std::strcmp(label({0x70,0xB3,0xD5,0x0D,0x6F,1}),"TATTILE") && !*label({0x70,0xB3,0xD5,0x0D,0x70,1}));
        assert(!std::strcmp(label({0xDC,0x4A,0x9E,0x6F,0,1}),"TATTILE") && !*label({0xDC,0x4A,0x9E,0x70,0,1}));
        assert(!std::strcmp(label({0xE0,0xB6,0xF5,0x80,0,1}),"YUNEEC") && !*label({0xE0,0xB6,0xF5,0x90,0,1}));
        // Axon's second block, a plate reader's maker and a maker of police drones: each an alert, and the block beside it nothing.
        for(const auto& [first,second,third,word]:{std::tuple<int,int,int,const char*>{0xD8,0x1F,0x65,"AXON"},{0x00,0x1D,0x4D,"ADAPTIVE RECOG"},{0x14,0xDD,0x48,"SHIELD AI"}}) {
            const uint8_t in[6]={uint8_t(first),uint8_t(second),uint8_t(third),0,0,1},beside[6]={uint8_t(first),uint8_t(second),uint8_t(third+1),0,0,1};
            const auto w=list.match(in);assert(w && !std::strcmp(list.label(w),word) && list.tier(w)==watchAlert && !list.match(beside));
        }
    }
    int ring=0,gopro=0;
    for(unsigned i=0;i<list.count;++i){ring+=!std::strcmp(entries[i].label,"RING");gopro+=!std::strcmp(entries[i].label,"GOPRO");}
    assert(ring==13 && gopro==8);
    assert(maker({0x20,0x1F,0x55},"DJI OSMO",watchAlert) && maker({0xAC,0x61,0x1E},"DJI OSMO",watchAlert));   // Both of its blocks.
    // By network name and by Bluetooth: the lists are in src, tried here beside the makers.
    // A fleet's dash camera: the start and four digits, whole. It marks the row; a name like it but longer, shorter or with a letter is nothing.
    const auto fleet=names.matchName("Dash-0427");
    assert(fleet && fleet==names.matchName("DASH-9001") && !std::strcmp(names.label(fleet),"DASH CAM") && names.tier(fleet)==watchCorroborate);
    for(const char* no:{"Dash-Cam-0427","Dash-04271","Dash-042","Dash-04A7","Dash-","Dash 0427"})assert(!names.matchName(no));
    assert(names.tier(names.matchName("DashCam-0427"))==watchAlert);
    const auto dash=names.matchName("blackvue750x-TEST");
    assert(dash && !std::strcmp(names.label(dash),"DASH CAM") && names.tier(dash)==watchAlert && !names.matchName("BlackVu-TEST") && !names.matchName("Rover TEST"));
    const auto action=ble.matchBle(0x02F2,"");
    assert(action && !std::strcmp(ble.label(action),"ACTION CAM") && ble.tier(action)==watchAlert && !ble.matchBle(0x02F3,""));
    int dji=0;
    for(unsigned i=0;i<list.count;++i)if(!std::strcmp(entries[i].label,"DJI")){
        ++dji;assert(entries[i].tier==watchCorroborate && entries[i].bits==24);
    }
    assert(dji==14); // Manufacturer coverage is not an airborne-drone claim.
    int lytx=0;
    for(unsigned i=0;i<list.count;++i)if(!std::strcmp(entries[i].label,"LYTX")){
        ++lytx;assert(entries[i].tier==watchCorroborate && lookout::watchdata::families[i]==1);
    }
    assert(lytx==4);
    const uint8_t lytxPrefix[6]={0x50,0xDF,0x95,0,0,1};
    const auto lytxMatch=list.match(lytxPrefix);
    assert(lytxMatch && !std::strcmp(list.label(lytxMatch),"LYTX"));
    int samsara=0;const WatchEntry* block=nullptr;
    for(unsigned i=0;i<list.count;++i)if(!std::strcmp(entries[i].label,"SAMSARA")){
        ++samsara;assert(entries[i].tier==watchAlert);
        assert(lookout::watchdata::families[i]==1);
        if(entries[i].bits==28)block=&entries[i];
    }
    assert(samsara==3 && block);
    // The four cellular routers mark the row; none is dropped.
    int routers=0;
    for(unsigned i=0;i<list.count;++i)
        for(const char* router:{"AIRLINK","CRADLEPOINT","INSEEGO","PEPLINK"})if(!std::strcmp(entries[i].label,router)){
            ++routers;assert(entries[i].tier==watchCorroborate && lookout::watchdata::families[i]==4);
        }
    assert(routers==14);
    const uint8_t cradle[6]={0x00,0x30,0x44,0,0,1};
    const auto cradleMatch=list.match(cradle);
    assert(cradleMatch && !std::strcmp(list.label(cradleMatch),"CRADLEPOINT") && list.tier(cradleMatch)==watchCorroborate);
    // What the alert-timing bench waits for is on the list, under its label, and told.
    for(const auto& one:lookout::alerttiming::fixtures){
        const auto w=list.match(one.address);
        assert(w && !std::strcmp(list.label(w),lookout::alerttiming::label) && list.tier(w)==watchAlert);
        assert(lookout::alerttiming::fixture(one.address,one.name) && !lookout::alerttiming::fixture(one.address,"SYNTH V04"));
    }
    assert(!lookout::alerttiming::fixture(cradle,"SYNTH V04"));
    // Exercise the registry block boundaries with invented host suffixes.
    uint8_t a[6]={0xC0,0xD3,0x91,0xE0,0,1};
    for(int fourth=0;fourth<256;++fourth){
        a[3]=static_cast<uint8_t>(fourth);
        assert(Watchlist::begins(a,*block)==(fourth>=0xE0 && fourth<=0xEF));
    }
}
''')
    exe=temp/'check'
    subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-I'+str(root),
                    '-I'+str(root/'kit/include'),'-I'+str(root/'src'),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('watchlist: Samsara, Flipper and Pineapple HIGH; routers mark the row; tracker policy unchanged; cameras: dash and action alert, fixed mark the row; 267 prefixes')
