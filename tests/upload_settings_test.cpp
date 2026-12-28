// UPLOAD > WI-FI + KEYS at the desk: made-up networks, names and keys only.
#include "upload_settings_app.h"
#include "skateboard/slick.h"
#include "skateboard/navbar.h"
#include <cassert>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
using namespace skateboard;
using namespace lookout;
using A=UploadSettingsApp;
using F=upload::KeyField;
namespace {
struct Labels final : Painter {
    int cut=0,count=0;char seen[128][40]{};
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        if(count<128)std::snprintf(seen[count],sizeof seen[count],"%s",label);
        ++count;const int used=fitScale(r,label,scale);
        if(static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used)++cut;
    }
    bool has(const char* l) const {for(int i=0;i<count && i<128;++i)if(!std::strcmp(seen[i],l))return true;return false;}
    bool contains(const char* l) const {for(int i=0;i<count && i<128;++i)if(std::strstr(seen[i],l))return true;return false;}
};
recon::NetworkRow net(uint32_t id,const char* name,int8_t signal,uint8_t security) {
    recon::NetworkRow r{};r.id=id;std::snprintf(r.name,sizeof r.name,"%s",name);r.signal=signal;r.security=security;
    r.bssid[0]=0x02;r.bssid[5]=static_cast<uint8_t>(id);return r;
}
}
int main() {
    recon::NetworkStore store;
    {
        recon::NetworkTable t{};
        t.rows[t.count++]=net(1,"Desk Net",-70,1);
        t.rows[t.count++]=net(2,"Desk Net",-48,1);      // The same name louder: listed once, at -48.
        t.rows[t.count++]=net(3,"",-30,1);              // Hidden: not listed.
        t.rows[t.count++]=net(4,"Open Cafe",-60,0);
        t.rows[t.count++]=net(5,"Far Away",-90,2);
        assert(store.publish(t));
    }
    for(Size whole:{Size{480,320},Size{320,480}}) {
        const Size size=navBarContent(whole);
        Input input;A app(input,size);app.hosted(true);app.networks(&store);
        assert(app.valid() && app.check());
        auto tapSetting=[&](std::size_t i){app.perform(SectionApp::RowBase+i);};
        auto typeText=[&](const char* text){
            for(const char* c=text;*c;++c) {
                // Find the key: letters in their case (shift as needed), the symbols layer for the rest.
                const char ch=*c;const bool upper=ch>='A' && ch<='Z';const bool symbol=!std::isalnum(static_cast<unsigned char>(ch)) && ch!=' ';
                auto press=[&](KeyFunc f,char want){
                    const auto l=app.keyboard().layout(app.contentSize());
                    for(std::size_t i=0;i<l.count;++i)if(l.key[i].func==f && (f!=KeyFunc::Char || l.key[i].ch==want)){app.perform(SectionApp::KeyBase+i);return true;}
                    return false;
                };
                auto findLayer=[&](bool wantSymbols){
                    const auto l=app.keyboard().layout(app.contentSize());bool showing=false;
                    for(std::size_t i=0;i<l.count;++i)if(l.key[i].func==KeyFunc::Symbols)showing=!std::strcmp(l.key[i].label,"ABC");
                    if(showing!=wantSymbols)assert(press(KeyFunc::Symbols,0));
                };
                findLayer(symbol);
                if(ch==' '){assert(press(KeyFunc::Space,0));continue;}
                if(!press(KeyFunc::Char,ch)){assert(upper || !symbol);assert(press(KeyFunc::Shift,0));assert(press(KeyFunc::Char,ch));assert(press(KeyFunc::Shift,0));}
            }
        };
        auto ok=[&]{const auto l=app.keyboard().layout(app.contentSize());for(std::size_t i=0;i<l.count;++i)if(l.key[i].func==KeyFunc::Accept)app.perform(SectionApp::KeyBase+i);};

        // A row's value, scrolled into view or not.
        auto value=[&](std::size_t i){const auto& m=app.listModel();assert(i<m.count);return std::string(m.rows[i].value);};
        auto noSecret=[&](const char* secret){for(std::size_t i=0;i<app.listModel().count;++i)assert(!std::strstr(app.listModel().rows[i].value,secret) && !std::strstr(app.listModel().rows[i].label,secret));};
        // Opening asks the firmware to read the file; until it answers the fields say so.
        const uint32_t asked=app.wantsStatus();app.open();assert(app.wantsStatus()==asked+1 && app.card()==A::Card::Reading);
        upload::Keys onCard;std::snprintf(onCard.wifiName,sizeof onCard.wifiName,"Desk Net");std::snprintf(onCard.wigleName,sizeof onCard.wigleName,"AIDmadeup");
        std::snprintf(onCard.wigleToken,sizeof onCard.wigleToken,"tok_made_up");
        app.status(upload::KeyStatus::of(onCard));
        {Labels l;app.paint(l,size,app.theme());
         assert(l.cut==0 && l.has("WIFI+KEYS") && l.has("Desk Net") && l.has("WARDRIFT KEY") && l.has("NOT SET"));
         assert(value(1)=="NOT SET" && value(2)=="NOT SET" && value(3)=="SET" && value(4)=="SET" && value(5)=="NOT SET" && value(6)=="FILE READ" && value(7)=="NO CHANGE");
         assert(!l.contains("tok_made_up"));noSecret("tok_made_up");}
        // Upright, every row is whole on the first screen, SAVE too, at NEARBY's height; no value is too long
        // for full-size letters there.
        if(size.height>size.width) {
            const auto rows=app.list().layout(app.contentSize());
            assert(!app.scrollLimit() && rows.visible==8 && rows.rows[0].h==listRowPitch(app.contentSize(),denseListRows)-(rows.rows[1].y-rows.rows[0].y-rows.rows[0].h));
            assert(rows.rows[7].y+rows.rows[7].h<=rows.viewport.y+rows.viewport.h);
        }
        for(auto how:{A::Card::Reading,A::Card::Ready,A::Card::NoFile,A::Card::NoCard,A::Card::Saving,A::Card::Saved,A::Card::Failed,A::Card::TooLong}) {
            app.status(how);for(std::size_t i=0;i<8;++i)assert(value(i).size()<=9);
        }
        app.status(upload::KeyStatus::of(onCard));
        // SAVE with nothing typed does nothing.
        const uint32_t saves=app.wantsSave();tapSetting(7);assert(app.wantsSave()==saves);

        // WI-FI: the networks heard, each name once, strongest first, no hidden ones; TYPE A NAME first.
        tapSetting(0);assert(app.page()==A::Networks && app.check());
        const auto& rows=app.listModel();
        assert(rows.count==4 && !std::strcmp(rows.rows[0].label,"TYPE A NAME") && !std::strcmp(rows.rows[1].label,"Desk Net") &&
               !std::strcmp(rows.rows[2].label,"Open Cafe") && !std::strcmp(rows.rows[3].label,"Far Away"));
        {Labels l;app.paint(l,size,app.theme());assert(l.cut==0 && l.has("-48 DBM") && !l.has("-70 DBM"));assert(!std::strcmp(rows.rows[2].subtitle,"OPEN") && !std::strcmp(rows.rows[1].subtitle,"LOCKED"));}
        // An open network needs no password: straight back, the password set to none.
        app.perform(SectionApp::RowBase+2);
        assert(app.page()==A::Fields && app.edits().changed[0] && !std::strcmp(app.edits().value[0],"Open Cafe") &&
               app.edits().changed[1] && !app.edits().value[1][0]);
        // A locked one goes to the password, with the symbols key, and may hold any printable character.
        tapSetting(0);app.perform(SectionApp::RowBase+1);assert(app.page()==A::Typing && app.check());
        {Labels l;app.paint(l,size,app.theme());assert(l.cut==0 && l.has("PASSWORD") && l.has("#+") && l.has("NEW PASSWORD"));}
        const char* password="Made up pass-1 !@#$%^&*()_+[]{};:'\",.<>/?`~|\\";
        typeText(password);assert(!std::strcmp(app.entry(),password));
        {Labels l;app.paint(l,size,app.theme());assert(l.cut==0);}     // A long entry shows its end, not cut.
        ok();
        assert(app.page()==A::Fields && !std::strcmp(app.edits().value[0],"Desk Net") && !std::strcmp(app.edits().value[1],password));
        assert(!app.entry()[0]);                                         // What was typed is wiped from the keyboard.
        {Labels l;app.paint(l,size,app.theme());assert(l.cut==0 && l.has("NEW") && !l.contains("pass-1"));
         assert(!std::strcmp(app.listModel().rows[0].label,"Desk Net") && value(0)=="NEW" && value(1)=="NEW" && value(6)=="NOT SAVED" && !std::strcmp(app.listModel().rows[7].label,"SAVE CHANGES"));noSecret("pass-1");}

        // A key, a token longer than the old twenty-character limit; OK with nothing typed changes nothing.
        tapSetting(2);typeText("wdk_made_up_0123456789abcdef");ok();
        assert(!std::strcmp(app.edits().value[2],"wdk_made_up_0123456789abcdef"));
        tapSetting(3);ok();assert(!app.edits().changed[3]);
        // Back from the keyboard with letters typed asks; DISCARD drops that field only, GO BACK keeps typing.
        tapSetting(4);typeText("half");app.perform(SectionApp::Navigate);assert(app.page()==A::Ask && !app.leaving() && app.check());
        {Labels l;app.paint(l,size,app.theme());assert(l.cut==0 && l.has("YOU ARE STILL TYPING") && l.has("GO BACK") && l.has("DISCARD") && !l.contains("half"));}
        app.perform(SectionApp::Yes);assert(app.page()==A::Typing && !std::strcmp(app.entry(),"half"));
        app.perform(SectionApp::Navigate);app.perform(SectionApp::No);
        assert(app.page()==A::Fields && !app.edits().changed[4] && !app.entry()[0] && app.edits().changed[2] && app.unsaved());
        // With nothing typed there is nothing to ask about.
        tapSetting(4);app.perform(SectionApp::Navigate);assert(app.page()==A::Fields);

        // WDG Wars' key: a field like the others, its label whole and what was typed never shown.
        assert(!std::strcmp(app.listModel().rows[5].label,"WDGWARS KEY") && value(5)=="NOT SET");
        tapSetting(5);assert(app.page()==A::Typing && app.check());
        {Labels l;app.paint(l,size,app.theme());assert(l.cut==0 && l.has("WDG WARS") && l.has("NEW KEY"));}
        const char* wdg="wdgmadeup0123456789abcdef0123456789abcdef0123456789abcdef0123456";   // 64 characters.
        typeText(wdg);ok();assert(!std::strcmp(app.edits().value[5],wdg) && value(5)=="NEW");noSecret("wdgmadeup");
        // Dragged to the end of the list and back: every row can be reached whole, and no key is among them.
        auto drag=[&](int by) {
            const auto r=app.scrollViewport();const auto g=input.generation();
            const int from=by<0?r.y+r.h-5:r.y+5;
            app.dispatch({PointerPhase::Down,{r.x+r.w/2,from},g},true);
            for(PointerPhase phase:{PointerPhase::Move,PointerPhase::Up}) {
                const Action a=app.dispatch({phase,{r.x+r.w/2,from+by},g},true);
                if(app.liveScroll(a))app.perform(a);
            }
        };
        {
            bool key=false,save=false;
            for(int i=0;i<40;++i) {
                Labels l;app.paint(l,size,app.theme());assert(l.cut==0 && !l.contains("wdgmadeup"));
                key|=l.has("WDGWARS KEY");save|=l.has("SAVE CHANGES");
                if(app.scrollOffset()==app.scrollLimit())break;
                drag(-60);
            }
            assert(key && save && app.scrollOffset()==app.scrollLimit());
            for(int i=0;i<40 && app.scrollOffset();++i)drag(60);
            assert(!app.scrollOffset());
        }

        // SAVE asks the firmware once; the answer clears what was typed.
        tapSetting(7);assert(app.wantsSave()==saves+1 && app.card()==A::Card::Saving);
        tapSetting(7);assert(app.wantsSave()==saves+1);                // Not twice while saving.
        upload::Keys after=onCard;std::snprintf(after.wardriftKey,sizeof after.wardriftKey,"x");std::snprintf(after.wifiPassword,sizeof after.wifiPassword,"x");std::snprintf(after.wdgwarsKey,sizeof after.wdgwarsKey,"x");
        app.saved(A::Card::Saved,upload::KeyStatus::of(after));
        assert(!app.edits().any());for(const auto& v:app.edits().value)for(char c:v)assert(!c);
        assert(value(1)=="SET" && value(2)=="SET" && value(5)=="SET" && value(6)=="SAVED" && value(7)=="NO CHANGE");
        // A failed write keeps what was typed so SAVE can be tried again.
        tapSetting(3);typeText("AIDnew");ok();tapSetting(7);app.saved(A::Card::Failed);
        assert(app.edits().changed[3]);assert(value(6)=="FAILED" && value(3)=="NEW");
        // Leaving with that not saved: the page asks, shows no secret, and its back arrow stays.
        assert(app.unsaved());app.askFirst();assert(app.page()==A::Ask && app.check() && app.unsaved());
        {Labels l;app.paint(l,size,app.theme());assert(l.cut==0 && l.has("NOT SAVED") && l.has("KEEP YOUR CHANGES?") && l.has("SAVE") && l.has("DISCARD") && !l.contains("AIDnew"));}
        app.askFirst();                                                  // Told twice: still the page it came from.
        app.perform(SectionApp::Navigate);assert(app.page()==A::Fields && app.edits().changed[3]);
        // SAVE from there asks the firmware once and shows the card's answer, not yet safe until it comes.
        const uint32_t before=app.wantsSave();app.askFirst();app.perform(SectionApp::Yes);
        assert(app.page()==A::Fields && app.wantsSave()==before+1 && app.card()==A::Card::Saving && app.scrollOffset()==app.scrollLimit());
        {Labels l;app.paint(l,size,app.theme());assert(l.cut==0 && l.has("SAVING"));}
        app.saved(A::Card::NoCard);assert(app.unsaved() && app.edits().changed[3]);   // Failed: asked about again.
        // Half typed: GO BACK leads to the keyboard with the letters still there.
        tapSetting(4);typeText("half");assert(app.unsaved());app.askFirst();
        {Labels l;app.paint(l,size,app.theme());assert(l.cut==0 && l.has("YOU ARE STILL TYPING") && l.has("GO BACK") && l.has("DISCARD") && !l.contains("half"));}
        app.perform(SectionApp::Yes);assert(app.page()==A::Typing && !std::strcmp(app.entry(),"half") && app.wantsSave()==before+1);
        app.perform(SectionApp::Navigate);assert(app.page()==A::Ask);app.askFirst();assert(app.leaving());   // Then told to leave as well.
        // Closing the page wipes it.
        app.closed();assert(!app.edits().any() && !app.unsaved());
        // Nothing but an open keyboard is nothing to lose; one letter is.
        tapSetting(4);assert(!app.unsaved());typeText("h");assert(app.unsaved());app.closed();assert(!app.unsaved() && !app.entry()[0]);
        // No card: said so.
        app.open();app.status(A::Card::NoCard);assert(value(6)=="NO CARD");
        std::printf("uploads at %dx%d: fields, networks, typing with symbols, save and wipe hold\n",size.width,size.height);
    }
    // A board whose radio has no 5 GHz, with nodes that hear both bands (the 4.3" board): a name heard only
    // up there says so. It is still there to pick, and a handheld's list is as it was.
    {
        recon::NetworkStore both;recon::NetworkTable t{};
        auto on=[&](uint32_t id,const char* name,int8_t signal,uint8_t security,uint8_t channel){auto r=net(id,name,signal,security);r.channel=channel;t.rows[t.count++]=r;};
        on(1,"Up High",-40,1,149);on(2,"Both Bands",-50,1,36);on(3,"Both Bands",-70,1,6);on(4,"Down Low",-60,0,11);on(5,"No Channel",-65,1,0);on(6,"High And Open",-80,0,44);
        assert(both.publish(t));
        for(Size whole:{Size{480,320},Size{320,480},Size{800,480}}) {
            const Size size=navBarContent(whole);
            Input input;A app(input,size);app.hosted(true);app.networks(&both);
            const auto& rows=app.listModel();
            const auto second=[&](const char* name) {for(std::size_t i=0;i<rows.count;++i)if(!std::strcmp(rows.rows[i].label,name))return std::string(rows.rows[i].subtitle);return std::string("NOT LISTED");};
            app.perform(SectionApp::RowBase+0);assert(app.page()==A::Networks && rows.count==6 && !std::strcmp(rows.rows[1].label,"Up High"));
            assert(second("Up High")=="LOCKED" && second("High And Open")=="OPEN");                    // A handheld joins on either band.
            app.perform(SectionApp::Navigate);assert(app.page()==A::Fields);
            app.only24(true);app.perform(SectionApp::RowBase+0);assert(app.page()==A::Networks && rows.count==6);
            assert(second("Up High")=="HEARD ON 5 GHZ ONLY" && second("High And Open")=="HEARD ON 5 GHZ ONLY" && second("Both Bands")=="LOCKED" &&
                   second("Down Low")=="OPEN" && second("No Channel")=="LOCKED");
            {Labels l;app.paint(l,size,app.theme());assert(l.cut==0 && l.has("HEARD ON 5 GHZ ONLY") && l.has("-50 DBM"));}
            app.perform(SectionApp::RowBase+1);assert(app.page()==A::Typing && !std::strcmp(app.edits().value[0],"Up High"));
        }
        std::printf("uploads on a board with no 5 GHz: a name heard only there says so\n");
    }
}
