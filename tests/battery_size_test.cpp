// The rate the handheld charges its battery at: what is kept and how it is read, what the power chip is told and what
// is made of its answers, SETTINGS' BATTERY row, and the board's own part (firmware/ws_c5_35/src/battery_charge_run.h)
// run here with the whole app, against a made-up chip, bus and flash.
#include "lookout_app.h"
#include "skateboard/navbar.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
using namespace skateboard;
using A=lookout::SettingsApp;
namespace b=lookout::battery;

// ---- The board, made up ----
static uint32_t now=1000;
static uint32_t millis() {return now;}
static void delay(uint32_t ms) {now+=ms;}
struct {int lines=0;char last[160]{};template<class... T> void printf(const char* f,T... a) {++lines;std::snprintf(last,sizeof last,f,a...);}void println(const char* l) {printf("%s\n",l);}} Serial;
static std::map<std::string,uint16_t> flash;static bool flashReads=true,flashWrites=true;static int writes=0;
struct Preferences {
    bool begin(const char* space,bool) {return !std::strcmp(space,"lookout");}
    void end() {}
    size_t putUShort(const char* name,uint16_t value) {++writes;if(!flashWrites)return 0;flash[name]=value;return 2;}
};
// Reading tells nothing kept, the space itself missing among it, from a read that failed.
using nvs_handle_t=int;
enum {ESP_OK=0,ESP_FAIL=-1,ESP_ERR_NVS_NOT_FOUND=0x1102,NVS_READONLY=0};
static int nvs_open(const char* space,int,nvs_handle_t* at) {*at=1;return !flashReads || std::strcmp(space,"lookout")?ESP_FAIL:flash.empty()?ESP_ERR_NVS_NOT_FOUND:ESP_OK;}
static int nvs_get_u16(nvs_handle_t,const char* name,uint16_t* value) {const auto at=flash.find(name);if(at==flash.end())return ESP_ERR_NVS_NOT_FOUND;*value=at->second;return ESP_OK;}
static void nvs_close(nvs_handle_t) {}
// The bus, shared with the touch panel and the GPS: one holder at a time, and the holder cannot take it twice.
static bool held=false,busy=false;static uint32_t heldAt=0,longestHeld=0;
static bool take() {if(held || busy){now+=100;return false;}held=true;heldAt=now;return true;}
static void give() {held=false;if(now-heldAt>longestHeld)longestHeld=now-heldAt;}
namespace Esp32C5 {namespace I2cBus {
struct Guard {const bool got;explicit Guard(uint32_t) : got(take()) {}~Guard() {if(got)give();}explicit operator bool() const {return got;}};
}}
// How long the chip's library waits for a byte after a read that failed: a second, unless it is told otherwise.
static struct {uint32_t wait=1000;void setTimeout(uint32_t ms) {wait=ms;}} Wire;
// The power chip as the board's driver shows it: it keeps its rate through a restart, may refuse a while, and a read that
// failed comes back as nought and called good (XPowersLib gives 0 for it). begin() is for whoever holds the bus, and asks
// three times; the others take the bus themselves, and do nothing before a begin() has found the chip.
namespace WsC5_35 {namespace Battery {
static uint16_t rate=200;static int deaf=0,blind=0,absent=0,told=0,asked=0;static bool there=false,lost=false;
static bool present() {return there;}
static bool begin() {
    assert(held);++asked;
    if(absent>0){--absent;for(int i=0;i<3;++i)now+=lost?50+Wire.wait:1;return there=false;}   // Lost: it answers its address and not the read.
    return there=true;
}
static bool setChargeCurrentMa(uint16_t ma) {++told;if(!there || !take())return false;give();if(deaf>0){--deaf;return false;}rate=ma;return true;}
static bool chargeCurrentMa(uint16_t& ma) {if(!there || !take())return false;give();if(blind>0){--blind;ma=0;return true;}ma=rate;return true;}
}}
static lookout::LookoutApp* page=nullptr;
static lookout::LookoutApp& theScreen() {return *page;}
#include "../firmware/ws_c5_35/src/battery_charge_run.h"
namespace chip=WsC5_35::Battery;

namespace {
struct Labels final : Painter {
    int cut=0,count=0;char seen[64][40]{};
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        if(count<64)std::snprintf(seen[count],sizeof seen[count],"%s",label);
        ++count;const int used=fitScale(r,label,scale);
        if(static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used){++cut;std::printf("  cut: \"%s\"\n",label);}
    }
    bool has(const char* l) const {for(int i=0;i<count && i<64;++i)if(!std::strcmp(seen[i],l))return true;return false;}
};
const SettingItem& row(const A& app,std::size_t i) {return app.listModel().items[i];}
bool listed(const A& app) {for(std::size_t i=0;i<app.topModel().count;++i)if(!std::strcmp(app.topModel().rows[i].label,"BATTERY"))return true;return false;}
}

static void rule() {
    // Only the one number is the larger battery. Nothing, damage, and sizes a later version may add are the small one.
    for(uint32_t mah=0;mah<=0xFFFF;++mah)assert((b::fromSaved(static_cast<uint16_t>(mah))==b::Size::Large)==(mah==3000));
    static_assert(b::milliamps(b::Size::Small)==200 && b::milliamps(b::Size::Large)==400);
    static_assert(b::fromSaved(b::toSaved(b::Size::Large))==b::Size::Large && b::fromSaved(b::toSaved(b::Size::Small))==b::Size::Small);
    static_assert(b::Shown{}.size==b::Size::Small && !b::Rate{}.set() && !b::Rate{200,0}.set() && !b::Rate{200,400}.set() && b::Rate{200,200}.set());
    static_assert(std::char_traits<char>::length(b::savedName)<=15);   // The flash store's longest name.
    // Too fast is more than was told, or no answer. Less than was told is not, nor a rate on its way.
    static_assert(b::Shown{b::Size::Small,{200,400}}.tooFast() && b::Shown{b::Size::Large,{400,0}}.tooFast() && !b::Shown{b::Size::Large,{400,200}}.tooFast());
    static_assert(b::Shown{b::Size::Large,{400,200}}.failed() && !b::Shown{b::Size::Small,{400,400}}.tooFast() && !b::Shown{b::Size::Small,{200,200}}.tooFast());
    // Told again at once for another size, every ten seconds while it was not taken, and never once it was.
    static_assert(b::due({200,200},400,0) && !b::due({200,200},200,0xFFFFFFFF) && !b::due({200,400},200,9999) && b::due({200,400},200,10000) && b::due({200,0},200,10000));
}
// The board starts: the chip has gone on as it was, and what the board had in its own memory is gone.
static bool start() {
    chip::there=false;cellcharge::unsaved=cellcharge::failed=cellcharge::largeKept=false;cellcharge::triedAt=0;
    cellcharge::begin();return cellcharge::rate().set();
}
// A minute of the task that has the bus, and of the screen's loop.
static void minute() {for(const uint32_t until=now+60000;now<until;now+=20){cellcharge::onBus(now);cellcharge::step();}}
static void board() {
    chip::absent=0;chip::deaf=chip::blind=0;
    // An update from an older version: nothing kept, 400 left in the chip. Nothing is written: SMALL is what nothing kept means.
    flash.clear();chip::rate=400;Serial.lines=0;
    assert(start() && chip::rate==200 && Serial.lines==1 && writes==0);
    assert(!std::strcmp(Serial.last,"CHARGE_CURRENT,set=1,wanted=200,ma=200\n"));
    // The chip refuses, and answers with nothing: tried again, and then it holds.
    chip::rate=400;chip::deaf=2;chip::blind=1;chip::told=0;
    assert(start() && chip::rate==200 && chip::told==3);
    // It does not answer at first at all.
    chip::rate=400;chip::absent=2;assert(start() && chip::rate==200);
    // The larger size kept, and a value that means nothing here.
    flash[b::savedName]=3000;assert(start() && chip::rate==400 && cellcharge::size==b::Size::Large);
    flash[b::savedName]=5000;chip::rate=400;assert(start() && chip::rate==200 && writes==0);
    // It never takes it: the last word is that it did not, and what it still has.
    flash.clear();chip::rate=400;chip::deaf=1000;
    assert(!start() && !std::strcmp(Serial.last,"CHARGE_CURRENT,set=0,wanted=200,ma=400\n"));
    const A& app=page->settings();
    page->perform(navigateTo(lookout::handheld::Settings,0));assert(!listed(app));
    cellcharge::step();assert(listed(app));page->perform(A::PageBase+A::Battery);assert(app.page()==A::Battery);
    assert(!std::strcmp(row(app,1).value,"NOT SET") && !std::strcmp(row(app,1).hint,"STILL 400 MA: UNPLUG USB") && row(app,1).valueRole==Role::Warning);
    // Told again from the bus's task, not more than every ten seconds, until it takes it.
    now+=10000;cellcharge::onBus(now);const int told=chip::told;now+=5000;cellcharge::onBus(now);assert(chip::told==told);
    chip::deaf=0;now+=5000;cellcharge::onBus(now);assert(chip::rate==200);cellcharge::step();assert(!std::strcmp(row(app,1).value,"200 MA"));
    const int settled=chip::told;now+=100000;cellcharge::onBus(now);assert(chip::told==settled);      // Taken: left alone.
    // The larger one: asked first, nothing done before YES, then at once and kept.
    const auto press=[&](Action action) {page->perform(action);cellcharge::step();cellcharge::onBus(now);cellcharge::step();};
    press(A::actionFor(0));assert(app.asking() && chip::rate==200 && !flash.count(b::savedName));
    press(A::Cancel);assert(app.batterySize()==b::Size::Small && chip::rate==200 && !flash.count(b::savedName));
    page->perform(A::actionFor(0));page->perform(A::Accept);cellcharge::step();
    assert(flash[b::savedName]==3000 && !std::strcmp(row(app,1).value,"..."));                       // Not called set before the chip says so.
    cellcharge::onBus(now);cellcharge::step();assert(chip::rate==400 && !std::strcmp(row(app,1).value,"400 MA"));
    assert(start() && chip::rate==400);                                                              // And at the next start.
    // Back: no question, at once.
    page->perform(A::actionFor(0));assert(!app.asking());cellcharge::step();cellcharge::onBus(now);assert(chip::rate==200 && flash[b::savedName]==0);
    // LARGE, and the chip stays at the slower rate: said, but nobody is told to pull the cable for it.
    chip::deaf=1000;press(A::actionFor(0));press(A::Accept);
    assert(chip::rate==200 && !std::strcmp(row(app,1).value,"NOT SET") && !std::strcmp(row(app,1).hint,"ONLY 200 MA: TRYING AGAIN") && row(app,1).valueRole!=Role::Warning);
    chip::deaf=0;minute();assert(chip::rate==400 && !std::strcmp(row(app,1).hint,"READ BACK FROM THE CHIP"));
    // RESTORE DEFAULTS is the small one, and is kept as that.
    page->perform(A::Navigate);page->perform(A::PageBase+A::About);
    for(std::size_t i=0;i<app.listModel().count;++i)if(!std::strcmp(row(app,i).label,"DEFAULTS"))page->perform(A::actionFor(i));
    assert(app.asking());press(A::Accept);
    assert(chip::rate==200 && flash[b::savedName]==0 && app.batterySize()==b::Size::Small);
    // The flash refuses the way back to small: the rate is down all the same, the row says what a restart may bring, and it is tried again.
    page->perform(A::Navigate);page->perform(A::PageBase+A::Battery);press(A::actionFor(0));press(A::Accept);assert(chip::rate==400);
    flashWrites=false;press(A::actionFor(0));
    assert(chip::rate==200 && flash[b::savedName]==3000 && !std::strcmp(row(app,0).hint,"RESTART MAY BRING 400 MA"));
    const int tried=writes;cellcharge::step();assert(writes==tried);
    flashWrites=true;now+=10000;cellcharge::step();assert(flash[b::savedName]==0 && !std::strcmp(row(app,0).hint,"MAKER MUST ALLOW 200 MA"));
    const int kept=writes;now+=60000;cellcharge::step();assert(writes==kept);                         // Kept once, not over and over.
    // It refuses LARGE: a restart brings the slower rate, so only that it is not kept is said.
    flashWrites=false;press(A::actionFor(0));press(A::Accept);assert(chip::rate==400 && !std::strcmp(row(app,0).hint,"NOT SAVED: TRYING AGAIN"));
    flashWrites=true;press(A::actionFor(0));assert(chip::rate==200 && flash[b::savedName]==0);
    // LARGE is kept and one start cannot read it. The page says SMALL, so SMALL is what is kept from then on.
    flash[b::savedName]=3000;chip::rate=400;flashReads=false;
    assert(start() && chip::rate==200 && flash[b::savedName]==0);cellcharge::step();
    assert(app.batterySize()==b::Size::Small && !std::strcmp(row(app,0).hint,"MAKER MUST ALLOW 200 MA"));
    flashReads=true;assert(start() && chip::rate==200);
    // Neither read nor written: what a restart may bring is said until it is written.
    flash[b::savedName]=3000;flashReads=flashWrites=false;assert(start() && chip::rate==200);cellcharge::step();
    assert(flash[b::savedName]==3000 && !std::strcmp(row(app,0).hint,"RESTART MAY BRING 400 MA"));
    flashWrites=true;minute();assert(flash[b::savedName]==0 && !std::strcmp(row(app,0).hint,"MAKER MUST ALLOW 200 MA"));flashReads=true;
}
// A chip that says nothing at the start is asked for again for as long as the board is on, with the bus held for that
// and for no longer than a read of the GPS holds it; once it answers, it is told.
static void silent() {
    const A& app=page->settings();
    const auto quiet=[&] {
        flash.clear();chip::rate=400;chip::absent=1000;assert(!start() && chip::rate==400);cellcharge::step();
        assert(!std::strcmp(row(app,1).value,"NOT SET") && !std::strcmp(row(app,1).hint,"NO ANSWER: UNPLUG USB") && row(app,1).valueRole==Role::Warning);
    };
    quiet();const int asked=chip::asked;minute();assert(chip::asked>=asked+5 && chip::asked<=asked+7 && chip::rate==400);   // Every ten seconds, no oftener.
    chip::absent=0;minute();
    assert(chip::rate==200 && cellcharge::rate().set() && !std::strcmp(row(app,1).value,"200 MA"));
    const int found=chip::asked;minute();assert(chip::asked==found);                                  // Found: not looked for again.
    // The same with nothing but onBus running, as in CHARGE MODE and on a board that stays dark.
    quiet();chip::absent=2;for(int i=0;i<3000;++i){now+=20;cellcharge::onBus(now);}assert(chip::rate==200);
    // Somebody else has the bus: the chip is not touched, and is asked for the next time.
    quiet();chip::absent=0;busy=true;const int before=chip::asked;for(int i=0;i<1000;++i){now+=20;cellcharge::onBus(now);}
    assert(chip::asked==before && chip::rate==400);busy=false;minute();assert(chip::rate==200);
    // It answers its address and loses every read, the slowest way to fail.
    longestHeld=0;chip::lost=true;quiet();minute();assert(longestHeld>0 && longestHeld<=150);chip::lost=false;chip::absent=0;minute();assert(chip::rate==200);
}
// BATTERY through the whole app, by touch: the row is there once the board has said, each tap does what it says, and
// what the chip answers is drawn without anybody touching the page.
static void whole() {
    for(const Size size:{Size{480,320},Size{320,480}}) {
        Input input;const auto made=std::make_unique<lookout::LookoutApp>(input,size,lookout::LookoutApp::Feeds{});
        auto& app=*made;assert(app.valid());uint32_t t=1000;app.tick(t);
        const auto shows=[&](const char* word) {Labels l;app.paint(l,size,app.theme());return l.has(word);};
        const auto tap=[&](Action want) {
            const auto h=app.hits(size);
            for(int y=0;y<size.height;++y)for(int x=0;x<size.width;++x)if(h.at({x,y})==want) {
                PointerEvent e{};e.point={x,y};e.generation=input.generation();e.phase=PointerPhase::Down;
                Action did=app.dispatch(e,true);e.phase=PointerPhase::Up;const Action up=app.dispatch(e,true);if(!did)did=up;
                if(did)app.perform(did);
                return did==want;
            }
            return false;
        };
        const auto drawnAgain=[&] {for(const uint32_t until=t+3000;t<until;t+=20)if(app.tick(t))return true;return false;};   // It looks every two seconds.
        app.perform(navigateTo(lookout::handheld::Settings,0));assert(app.child()==lookout::LookoutApp::Settings && !listed(app.settings()));
        app.battery({b::Size::Small,{200,200}});assert(listed(app.settings()));
        app.perform(A::PageBase+A::Battery);assert(shows("SMALL") && shows("200 MA"));
        while(drawnAgain()) {}                                                                        // What opening the page asked for.
        app.battery({b::Size::Small,{200,200}});assert(!drawnAgain());
        assert(tap(A::actionFor(0)) && app.settings().asking() && app.settings().batteryPicks()==0 && shows("3000 MAH OR MORE?"));
        assert(tap(A::Accept) && app.settings().batterySize()==b::Size::Large && app.settings().batteryPicks()==1 && shows("LARGE") && shows("..."));
        while(drawnAgain()) {}
        app.battery({b::Size::Large,{400,400}});assert(drawnAgain() && shows("400 MA"));
        assert(tap(A::actionFor(0)) && !app.settings().asking() && app.settings().batterySize()==b::Size::Small && app.settings().batteryPicks()==2);
    }
}
static void pages() {
    for(Size screen:{Size{480,320},Size{320,480}})for(bool hosted:{true,false})for(uint8_t text=0;text<3;++text) {
        Input input;const Size size=hosted?navBarContent(screen):screen;A app(input,size);app.hosted(hosted);if(hosted)app.screen(screen);
        A::Values v;v.textSize=text;v.portrait=screen.height>screen.width;app.load(v);
        assert(app.valid() && !listed(app));                                                          // A board that never says has no such row.
        const auto clean=[&](const char* word) {Labels l;app.paint(l,size,app.theme());assert(l.cut==0);return l.has(word);};
        for(const auto shown:{b::Shown{b::Size::Small,{200,200}},b::Shown{b::Size::Large,{400,400}},b::Shown{b::Size::Small,{200,400}},b::Shown{b::Size::Small,{200,0}},
                              b::Shown{b::Size::Small,{400,400}},b::Shown{b::Size::Large,{400,200}},b::Shown{b::Size::Small,{200,200},true},b::Shown{b::Size::Small,{200,200},true,true}}) {
            assert(app.battery(shown) && !app.battery(shown));app.open();clean("");
            assert(app.topModel().count==9 && !std::strcmp(app.topModel().rows[7].label,"BATTERY") && !std::strcmp(app.topModel().rows[8].label,"ABOUT"));
            app.perform(app.topModel().rows[7].action);assert(app.page()==A::Battery);
            assert(clean(shown.size==b::Size::Large?"LARGE":"SMALL"));
        }
        const uint32_t picks=app.batteryPicks();
        app.perform(A::actionFor(0));assert(app.asking() && app.batteryPicks()==picks && clean("SMALLER CAN OVERHEAT") && clean("3000 MAH OR MORE?") && clean("YES") && clean("CANCEL"));
        app.perform(A::Navigate);assert(!app.asking() && app.batterySize()==b::Size::Small && app.batteryPicks()==picks);     // The arrow is no answer.
        app.perform(A::actionFor(0));app.perform(A::Accept);assert(app.batterySize()==b::Size::Large && app.batteryPicks()==picks+1);
        assert(!std::memcmp(&app.values(),&v,sizeof v));                                              // None of it is in the settings record.
    }
}
int main() {
    rule();
    {Input input;const auto made=std::make_unique<lookout::LookoutApp>(input,Size{480,320},lookout::LookoutApp::Feeds{});page=made.get();board();silent();page=nullptr;}
    whole();pages();
    std::puts("battery size: 200 mA unless said otherwise, told and read back, kept, and every way back to it");
}
