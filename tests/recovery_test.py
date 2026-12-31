"""Regression tests for the node, the saved records and the handheld report."""
from pathlib import Path
import os
import unittest, subprocess
node=Path("firmware/xiao_c5_node/src/main.cpp").read_text()
hand=Path("firmware/ws_c5_35/src/main.cpp").read_text()
def body(name):
    start=node.index(name)
    return node[start:node.index("\n}",start)+2]
def run(name,src,cases=None):
    Path("build").mkdir(exist_ok=True)
    exe="build/recovery-"+name
    subprocess.run([os.environ.get("CXX", "c++"),"-std=c++17","-Isrc","-Ikit/include","-x","c++","-","-o",exe],input=src,text=True,check=True)
    if cases:
        test,labels=cases
        for label in labels:
            with test.subTest(case=label):
                subprocess.run([exe,label],check=True)
    else:subprocess.run([exe],check=True)

class Recovery(unittest.TestCase):
    def node(self,case):
        # Buffers already allocated. Exercise the actual role change and restart.
        role=body("static bool set(bool on,bool active) {")
        role=role[:role.index("    if(on && !made)")] + role[role.index('    }\n',role.index('Serial.printf("NODE_BLE,start'))+6:]
        run(case,"""
#include <cassert>
#include <cstdint>
#include <cstdio>
struct {void println(const char*){} template<class... A>void printf(const char*,A...){} } Serial;
struct {bool active=true,bluetooth=true;}plan;
unsigned millis(){return 40000;}
int lock,portMAX_DELAY,LOOKOUT_NODE_BLE_WINDOW,LOOKOUT_NODE_BLE_EVERY_REPORT;
void xSemaphoreTake(int,int){} void xSemaphoreGive(int){}
namespace c5 {
struct BleScanConfig{bool active;unsigned seconds,window;bool everyReport;};
struct BleScan{
 enum class Health{Running,NoMemory,NoHost,Starting,NotStarted};
 inline static Health h=Health::NoMemory;
 inline static bool wants=true,paused=false,started=false;
 static Health health(){return h;}
 static bool start(){started=true;h=Health::Starting;return true;}
 static void configure(BleScanConfig cfg){wants=cfg.active;}
 static void pause(bool yes){paused=yes;}
};}
namespace blue{bool role=true,made=true,up=true;int queued=0,startTries=0;unsigned startTriedAt=0;
""" + role + body('static void watch() {') + '}' + body('static void listenOnly() {') +
"""
int main(){using B=c5::BleScan;
""" + ("""
blue::watch();assert(!blue::up && B::started);
listenOnly();B::h=B::Health::Running;blue::watch();
assert(!plan.active && !B::wants && blue::up);
blue::up=false;assert(blue::set(false,false));assert(!blue::role && B::paused);
""" if case=="quiet" else """
blue::up=false;B::h=B::Health::NotStarted;blue::watch();assert(B::started);
""") + "}")
    def test_role_under_lock(self):
        # The role is laid down while a pass waits for the lock: nothing of that pass may be queued.
        # With the node's own queue and relay, and a second run where the role stays: that one is queued.
        run("role-lock", """
#include <cassert>
#include <cstring>
#include "ble_relay.h"
#include "skateboard/core/ble_heard.h"
unsigned millis(){return 1;}
int lock,portMAX_DELAY;bool laidDown=true;
namespace c5{struct BleScan{static bool ownServiceFromData(size_t){return false;}};}
namespace blue{namespace core=skateboard::core;constexpr size_t queueMost=256;
bool role=true;size_t queued=0;unsigned dueTotal=0,over=0;core::BleHeard queue[queueMost];lookout::BleRelay relay;}
void xSemaphoreTake(int,int){if(laidDown){blue::role=false;blue::queued=0;}}   // set(false) wins the lock first.
void xSemaphoreGive(int){}
namespace blue{
""" + body("static size_t placeOf(").split("\n")[0] + "\n" + body("static void put(const core::BleHeard& d") + body("static void before(void*,core::DeviceTracker::Sighting* heard,size_t kept,uint32_t) {") + """
}
int main(){static skateboard::core::DeviceTracker::Sighting heard[3]{};for(int i=0;i<3;++i){heard[i].address[5]=uint8_t(i+1);heard[i].name="";}
blue::before(nullptr,heard,3,0);assert(!blue::queued);
laidDown=false;blue::role=true;blue::before(nullptr,heard,3,0);assert(blue::queued==3);}""")
    def test_expiry(self):self.node("quiet")
    def test_task(self):self.node("task")
    def test_hand_retry(self):
        a=hand.index("if(const auto health=c5::BleScan::health();")
        run("hand-retry", """
#include <cassert>
#include <cstdint>
int scansStartedAt=0;
unsigned now=30001;unsigned millis(){return now;}
struct {template<class... A>void printf(const char*,A...){}void println(const char*){}} Serial;
struct {bool exchange(bool){return false;}} blePassFailed;
int MALLOC_CAP_INTERNAL;int heap_caps_get_free_size(int){return 0;}
namespace c5{struct BleScan{
    enum class Health {NotStarted,NoMemory,NoHost};
    static Health health(){return Health::NotStarted;}
    inline static int starts=0;
    static bool start(){++starts;return false;}
};}
void check(){
""" + hand[a:hand.index("    power.wifiFailed=",a)] + """
}
int main(){
    check();assert(!c5::BleScan::starts);
    scansStartedAt=1;check();assert(c5::BleScan::starts==1);
    check();assert(c5::BleScan::starts==1);
    for(int i=0;i<5;++i){now+=30000;check();}
    assert(c5::BleScan::starts==3);
}""")
    def test_snapshot(self):
        log=node[node.index('if(blue::made)',node.index('void loop()')):]
        self.assertTrue(0<=log.find("xSemaphoreTake(blue::lock")<log.find("blue::relay.used")<log.find("xSemaphoreGive(blue::lock"))
        self.assertTrue("WifiScan::scanPace(" in hand)
    def test_report(self):
        a=hand.index("static void radio() {",hand.index("namespace keep {"))
        run("report", """
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#define LOOKOUT_WIFI_SCAN_ACTIVE 1
#define LOOKOUT_BLE_SCAN_ACTIVE 1
#define LOOKOUT_BLE_SCAN_SECONDS 2
#define LOOKOUT_BLE_SCAN_WINDOW 1
unsigned now;unsigned millis(){return now;}
struct {bool listenOnly(){return true;}} settings;
struct Screen{auto& settings(){return ::settings;}} screen;
Screen& theScreen(){return screen;}
struct {char line[256];template<class... A>void printf(const char* fmt,A... args){snprintf(line,256,fmt,args...);}} Serial;
struct {bool load(){return false;}} wifiPassFailed,blePassFailed;
namespace c5{
struct BleScanConfig{bool active;unsigned seconds,window;};
struct WifiScan{inline static bool paused=true;
static unsigned active(bool){return 2;}static bool held(){return paused;}static bool takenUp(unsigned){return !paused;}};
struct BleScan{enum class Health{NoHost,NoMemory,Running};inline static Health h=Health::NoHost;
static unsigned configure(BleScanConfig){return 2;}static Health health(){return h;}
static bool held(){return false;}static bool takenUp(unsigned){return h==Health::Running;}};
}
""" + hand[a:hand.index("\n}",a)+2] + """
int main(){
    radio();now=3001;radio();
    assert(strstr(Serial.line,"wifi_state=paused,ble_state=failed"));
    c5::BleScan::h=c5::BleScan::Health::Running;radio();
    assert(strstr(Serial.line,"wifi_state=paused,ble_state=applied"));
    c5::WifiScan::paused=false;radio();assert(strstr(Serial.line,"taken_up=1"));
}""")
    def test_records(self):
        a=hand.index("namespace keep {\n")
        run("records", """
#include <cassert>
#include <cstdint>
#include <cstring>
#include "settings_storage.h"
#include "mine_list.h"
using namespace lookout::settings_storage;
using lookout::MineList;
#define LOOKOUT_BUILD "test"
const char imageMark[]="test";
struct {template<class... A>void printf(const char*,A...){}void println(const char*){}} Serial;
unsigned now;unsigned millis(){return now;}
struct Settings{Values data;unsigned rev=0,restored=0;
const Values& values(){return data;}unsigned revision(){return rev;}unsigned restores(){return restored;}} ui;
MineList list;
struct Screen{
    Settings& settings(){return ui;}void loadSettings(Values v){ui.data=v;}
    Screen& alerts(){return *this;}MineList& mine(){return list;}
    void version(const char*){}void deviceAddress(void*,void*){}
} screen;
Screen& theScreen(){return screen;}
enum{ESP_OK,ESP_ERR_NVS_NOT_FOUND,ESP_ERR_NVS_INVALID_LENGTH,NVS_READONLY,ESP_MAC_WIFI_STA,ESP_MAC_BT};
int esp_read_mac(void*,int){return -1;}
using nvs_handle_t=int;
bool broken=true;unsigned writes=0;const char* scenario;
Saved disk{layout,{}};MineList::Saved savedList;
int nvs_open(const char*,int,int*){return 0;}void nvs_close(int){}
int nvs_get_blob(int,const char* n,void* out,size_t* bytes){
    if(broken)return -1;
    if(!strcmp(n,"mine"))memcpy(out,&savedList,*bytes);
    else {
        if(!strcmp(scenario,"overlong")){++*bytes;return ESP_ERR_NVS_INVALID_LENGTH;}
        if(!strcmp(scenario,"short"))*bytes=2;
        memcpy(out,&disk,*bytes);
    }
    return 0;
}
struct Preferences{
    bool begin(const char*,bool){return true;}void end(){}
    size_t getBytes(const char* n,void* out,size_t size){return nvs_get_blob(0,n,out,&size)?0:size;}
    size_t putBytes(const char* n,const void* data,size_t size){
        ++writes;
        if(!strcmp(n,"mine"))memcpy(&savedList,data,size);else memcpy(&disk,data,size);
        return size;
    }
};
""" + hand[a:hand.index("// PASSIVE SCAN:",a)] + """
}
int main(int,char** argv){
    scenario=argv[1];
    if(!strcmp(scenario,"toggle")){
        // Kept: the scans ask, volume 20. The read fails at the start, so the screen shows PASSIVE SCAN on.
        // Off and back on is a choice made: the kept "off" must not come back over it.
        disk.values.listenOnly=false;disk.values.volume=20;
        keep::load();assert(ui.data.listenOnly);
        ui.data.listenOnly=false;++ui.rev;keep::step();
        ui.data.listenOnly=true;++ui.rev;keep::step();
        broken=false;now=3000;keep::step();
        assert(writes==1 && disk.values.listenOnly && disk.values.volume==20);
        return 0;
    }
    if(!strcmp(scenario,"restore")){
        // Kept: scans ask, nodes and the phone link on, volume 20, a crew theme open. The read fails at the
        // start, so the screen shows the defaults already. RESTORE DEFAULTS confirmed there changes nothing
        // on the screen and still has to hold: nothing that sends may come back at the next power-on.
        disk.values.listenOnly=false;disk.values.nodes=true;disk.values.bridge=true;disk.values.volume=20;disk.values.crew=3;
        keep::load();assert(ui.data.listenOnly && !ui.data.nodes && !ui.data.bridge);
        ui.data=Values{};++ui.rev;++ui.restored;keep::step();
        broken=false;now=3000;keep::step();
        assert(writes==1 && disk.values.listenOnly && !disk.values.nodes && !disk.values.bridge && disk.values.volume==60);
        assert(disk.values.crew==3);                             // What RESTORE leaves alone stays as it was kept.
        return 0;
    }
    if(!strcmp(scenario,"removed")){
        // A device in the kept list, which cannot be read at the start. The owner marks it MINE and then
        // NOT MINE. When the list reads, it is out of it: NOT MINE is not undone.
        savedList.count=2;savedList.address[0][0]=2;savedList.address[1][0]=2;savedList.address[1][5]=1;
        uint8_t theirs[6]{2,0,0,0,0,0};
        keep::load();
        list.add(theirs);keep::step();list.remove(theirs);keep::step();
        broken=false;now=12000;keep::step();
        assert(!list.has(theirs) && list.count()==1 && savedList.count==1 && savedList.address[0][5]==1);
        return 0;
    }
    if(!strcmp(scenario,"full") || !strcmp(scenario,"room")){
        // A kept list that could not be read at the start, with no room (or room for one) for what was
        // added meanwhile: the kept list stays whole and goes on the screen, the overflow is dropped,
        // and the retrying ends.
        const bool full=!strcmp(scenario,"full");
        savedList.count=full?MineList::most:MineList::most-1;
        for(unsigned i=0;i<savedList.count;++i){savedList.address[i][0]=2;savedList.address[i][5]=uint8_t(i);}
        keep::load();
        uint8_t first[6]{6,0,0,0,0,1},second[6]{6,0,0,0,0,2};
        list.add(first);list.add(second);
        keep::step();assert(!writes && list.count()==2);
        broken=false;now=12000;keep::step();
        assert(list.count()==MineList::most && list.full());
        assert(list.has(first)==!full && !list.has(second));
        assert(savedList.count==MineList::most && savedList.address[0][5]==0 && savedList.address[30][5]==30);
        const unsigned settled=writes;assert(settled==1);
        now+=12000;keep::step();now+=12000;keep::step();assert(writes==settled);
        return 0;
    }
    if(strcmp(scenario,"unreadable")){
        broken=false;
        const bool mine=!strcmp(scenario,"mine");
        if(mine)savedList.count=MineList::most+1;
        if(!strcmp(scenario,"unknown"))disk.layout=layout+1;
        keep::load();assert(!writes);
        if(mine){uint8_t fresh[6]{};fresh[0]=2;list.add(fresh);}
        else{ui.data.brightness=40;++ui.rev;}
        keep::step();now=3000;keep::step();
        assert(writes==1);
        if(mine)assert(savedList.count==1 && savedList.address[0][0]==2);
        else assert(disk.layout==layout && disk.values.brightness==40);
        return 0;
    }
    disk.values.volume=20;
    savedList.count=1;savedList.address[0][0]=2;
    keep::load();ui.data.brightness=40;++ui.rev;
    uint8_t other[6]{};other[0]=6;list.add(other);
    keep::step();now=3000;keep::step();assert(!writes);
    now+=12000;keep::step();assert(!writes);
    broken=false;now+=12000;keep::step();
    assert(writes==2 && savedList.count==2 && list.count()==2);
    assert(disk.values.brightness==40 && disk.values.volume==20);
    ++ui.rev;ui.data.brightness=60;keep::step();now+=2100;keep::step();
    assert(disk.values.volume==20 && disk.values.brightness==60);
}""",(self,["short","unknown","overlong","mine","unreadable","toggle","full","room","restore","removed"]))
    def test_card(self):
        driver=Path("firmware/ws_c5_35/src/upload_run.h").read_text()
        save=Path("firmware/ws_c5_35/src/upload_keys.h").read_text()
        a=driver.index("struct KeysDisk {")
        start=save.index("const bool ok=",save.index("up::rewriteKeys"))
        run("card", """
#include <initializer_list>
#include "upload_plan.h"
#include <cassert>
#include <cstdint>
#include <cstring>
namespace up=lookout::upload;
#include <cerrno>
#include <cstdio>
namespace matchlog {constexpr char cardMount[]="/test-card";}
constexpr char keysPath[]="/a",keysTempPath[]="/b",keysOldPath[]="/c";
enum {FR_OK,FR_NO_FILE,FILE_WRITE};
struct FILINFO{};
int look=2;unsigned writes=0;
// Drive zero is an empty volume. Only the registered card mount holds the file.
int f_stat(const char*,FILINFO*){return FR_NO_FILE;}
struct stat{};
int stat(const char* path,struct stat*){
    assert(!strncmp(path,"/test-card/",11));
    int status=!strcmp(path,"/test-card/a")?look:FR_NO_FILE;
    if(status==FR_OK)return 0;
    errno=status==FR_NO_FILE?ENOENT:EIO;return -1;
}
struct File{operator bool(){return true;}void close(){}size_t size(){return 1;}
int write(const uint8_t*,size_t){++writes;return 1;}int read(uint8_t*,size_t){return -1;}};
struct {bool exists(const char* n){return n[0]=='a' && !look;}
bool rename(const char*,const char*){return true;}bool remove(const char*){return true;}
File open(const char*,int=0){return {};}} SD;
""" + driver[a:driver.index("\n};",a)+3] + """
int main(int,char** argv){
    KeysDisk disk;
    using F=up::KeysFile;
    if(!strcmp(argv[1],"invalid")){
        for(auto f:{F::Error,F::None}){
            assert(!disk.name(f));
            assert(!disk.exists(f) && !disk.remove(f) && !disk.write(f,"",0));
            assert(!disk.rename(F::Main,f) && !disk.rename(f,F::Main));
            char out[1];assert(disk.read(f,out,1)<0 && !writes);
        }
        return 0;
    }
    if(!strcmp(argv[1],"mount")){
        look=FR_OK;assert(disk.source()==F::Main && disk.exists(F::Main));
        return 0;
    }
    assert(disk.source()==F::Error);
    look=FR_NO_FILE;const auto from=disk.source();assert(from==up::KeysFile::None);
    look=FR_OK;
    struct Work{char in[2]{},out[2]{};}work;auto* w=&work;int length=1;
""" + save[start:save.index(";",start)+1] + """
    assert(!ok && !writes);
}""",(self,["mount","invalid","error"]))
    def test_evidence(self):
        self.assertTrue("15 unanswered visits" in Path("DISCLAIMER.md").read_text())
        self.assertTrue("unchecked" in Path("docs/releases/v0.1.0.md").read_text())

if __name__=="__main__": unittest.main()
