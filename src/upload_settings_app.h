#pragma once
#include "recon_data.h"
#include "section_app.h"
#include "upload_plan.h"
#include <algorithm>
#include <cstring>
namespace lookout {
// UPLOAD > WI-FI + KEYS: what SEND needs, typed on the handheld and kept in `lookout_upload.cfg` on
// the card (docs/UPLOADS.md), never in the board's own flash.
//
//   WIFI+KEYS  each field and whether the file has it; SAVE
//   NETWORKS  the networks Lookout hears now, strongest first, and TYPE A NAME for a hidden one
//   typing    the keyboard, with the symbols key, for one field
//   ASK       before leaving with something not saved: SAVE, DISCARD, or back to stay
//
// The page never holds what the file says, only whether each field is there and the network's
// name. A value typed here replaces the file's on SAVE; the rest of the file stays as it was.
// What was typed is wiped once it is saved, and when the page is closed.
class UploadSettingsApp final : public SectionApp {
public:
    enum Page : uint32_t {Fields=1,Networks,Typing,Ask};
    using Field=upload::KeyField;
    // What the card said, last time it was asked.
    enum class Card : uint8_t {Reading,Ready,NoFile,NoCard,Saving,Saved,Failed,TooLong};

    UploadSettingsApp(skateboard::Input& input,skateboard::Size size):SectionApp(input,size) {start();}
    ~UploadSettingsApp() {forget();}

    void networks(const recon::NetworkStore* store) {store_=store;}
    // A board whose radio has no 5 GHz (the 4.3" board) while its nodes hear both bands: a name heard only
    // up there is one this board cannot join as far as it has heard, and NETWORKS says so beside it. It can
    // still be picked: the network may be on both bands and not yet heard on the lower.
    void only24(bool yes) {only24_=yes;}
    // Coming in from UPLOAD: what was typed and not saved is gone, and the file is read again.
    void open() {forget();current_=Fields;scroll()=0;card_=Card::Reading;++statusAsked_;rebuild();}
    // The same, straight to one field's keyboard; OK or back there leads to the page.
    void open(Field f) {open();type(f);rebuild();}
    // Leaving: nothing typed stays behind.
    void closed() {forget();current_=Fields;rebuild();}
    // Typed and not on the card yet, so leaving now would lose it.
    bool unsaved() const {return card_!=Card::Saving && (edits_.any() || (under()==Typing && entry()[0]));}
    // The host was told to leave: ask first. It does so only while unsaved().
    void askFirst() {if(current_!=Ask){asked_=current_;current_=Ask;}leaving_=true;rebuild();}
    bool leaving() const {return current_==Ask && leaving_;}   // Else the question is the keyboard's back arrow's.
    Page page() const {return current_;}
    Card card() const {return card_;}
    const upload::KeyEdits& edits() const {return edits_;}

    // --- The firmware's side. It reads the file when wantsStatus() moves, writes it when
    // wantsSave() moves, and answers each.
    uint32_t wantsStatus() const {return statusAsked_;}
    uint32_t wantsSave() const {return saveAsked_;}
    void status(const upload::KeyStatus& now) {known_=now;card_=Card::Ready;rebuild();}
    void status(Card why) {known_={};card_=why;rebuild();}
    // The write is over. Saved: what was typed is now the file's, and wiped here.
    void saved(Card how,const upload::KeyStatus& now={}) {
        card_=how;
        if(how==Card::Saved){known_=now;edits_.wipe();}
        rebuild();
    }

protected:
    uint32_t pageId() const override {return current_;}
    bool first() const override {return current_==Fields;}
    Kind kind() const override {return current_==Typing?Kind::Keyboard:current_==Ask?Kind::Dialog:Kind::List;}
    void build() override {
        switch(current_) {
        case Fields: {
            title("WIFI+KEYS");
            const auto i=[](Field f){return static_cast<std::size_t>(f);};
            // NEARBY's rows: all eight fit upright with no scrolling, so SAVE is always in sight. Their values
            // have room for nine letters at full size.
            rowLines(skateboard::denseListRows);
            const char* name=edits_.changed[i(Field::WifiName)]?edits_.value[i(Field::WifiName)]:known_.wifiName;
            auto& wifi=row(name[0]?name:"WI-FI",name[0]?state(Field::WifiName):"PICK");
            if(name[0]){wifi.subtitle="WI-FI";wifi.smallerSecondary=wifi.elideTitle=true;}
            wifi.valueRole=edits_.changed[i(Field::WifiName)]?R::Warning:R::Text;
            for(Field f:{Field::WifiPassword,Field::WardriftKey,Field::WigleName,Field::WigleToken,Field::WdgwarsKey}) {
                static constexpr const char* labels[]={"","PASSWORD","WARDRIFT KEY","WIGLE NAME","WIGLE TOKEN","WDGWARS KEY"};
                row(labels[i(f)],state(f)).valueRole=edits_.changed[i(f)]?R::Warning:R::Text;
            }
            row("CARD",cardText()).valueRole=card_==Card::Failed || card_==Card::NoCard || card_==Card::TooLong ||
                                             (edits_.any() && (card_==Card::Ready || card_==Card::NoFile))?R::Warning:
                                             card_==Card::Saved?R::Success:R::Muted;
            auto& save=row(edits_.any()?"SAVE CHANGES":"SAVE",edits_.any()?"":"NO CHANGE");
            if(edits_.any())save.mark=R::Warning;else save.state=skateboard::Availability::Disabled;
            break;
        }
        case Networks: {
            title("NETWORK");rowLines(skateboard::denseListRows);
            row("TYPE A NAME","HIDDEN");
            for(std::size_t n=0;n<heardCount_;++n) {
                auto& r=row(heard_[n].name,text("%d DBM",heard_[n].signal));
                const bool beyond=only24_ && !heard_[n].low;
                r.subtitle=beyond?"HEARD ON 5 GHZ ONLY":heard_[n].open?"OPEN":"LOCKED";r.smallerSecondary=r.elideTitle=true;
                if(beyond)r.valueRole=R::Warning;
            }
            break;
        }
        case Typing: {
            static constexpr const char* titles[]={"WI-FI","PASSWORD","WARDRIFT","WIGLE","WIGLE","WDG WARS"};   // Nine letters at most: full size upright. The hint says which value.
            static constexpr const char* hints[]={"NETWORK NAME","NEW PASSWORD","NEW KEY","API NAME","API TOKEN","NEW KEY"};
            const auto f=static_cast<std::size_t>(typing_);
            title(titles[f]);keys(hints[f],false,true,upload::keyFieldLongest[f]);
            break;
        }
        case Ask:
            title("WIFI+KEYS");
            if(asked_==Typing)ask("NOT SAVED","YOU ARE STILL TYPING","GO BACK","DISCARD");
            else ask("NOT SAVED","KEEP YOUR CHANGES?","SAVE","DISCARD");
            break;
        }
    }
    bool on(skateboard::Action action) override {
        if(current_==Ask) {
            // DISCARD is the host's when leaving: it closes this page and goes where it was told to.
            if(action==No){wipeEntry();current_=Fields;}            // From the keyboard's back arrow: this field only.
            else if(action==Navigate || (action==Yes && asked_==Typing))current_=asked_;
            else if(action==Yes) {                                  // Saved from here, with CARD in view for the answer.
                current_=Fields;save();rebuild();scroll()=scrollLimit();
            }
            return false;
        }
        if(action==Navigate) {
            if(current_==Typing && entry()[0]){asked_=Typing;current_=Ask;leaving_=false;return false;}
            current_=Fields;return false;
        }
        if(current_==Fields && action>=RowBase && action<RowBase+8) {
            const std::size_t index=action-RowBase;
            if(index==0){listNetworks();scroll()=0;current_=Networks;}
            else if(index<=5)type(static_cast<Field>(index));
            else if(index==7)save();
            return false;
        }
        if(current_==Networks && action>=RowBase && action<RowBase+1+heardCount_) {
            const std::size_t index=action-RowBase;
            if(!index){type(Field::WifiName);return false;}
            const Heard& h=heard_[index-1];
            edits_.set(Field::WifiName,h.name);
            if(h.open)edits_.set(Field::WifiPassword,"");   // An open network has none.
            current_=h.open?Fields:Typing;typing_=Field::WifiPassword;setEntry("");
            if(card_==Card::Saved)card_=Card::Ready;
            return false;
        }
        return true;
    }
    // OK on the keyboard: the typed text becomes the field's new value. Nothing typed changes nothing,
    // so a tap on a field by mistake cannot empty it; the Wi-Fi name alone is never secret.
    void typed(const char* text) override {
        if(text[0] || (typing_==Field::WifiPassword && edits_.changed[static_cast<std::size_t>(Field::WifiName)]))edits_.set(typing_,text);
        wipeEntry();current_=Fields;
        if(card_==Card::Saved)card_=Card::Ready;
    }

private:
    struct Heard {char name[33];int8_t signal;bool open;bool low;};     // `low`: heard on a 2.4 GHz channel, where every board's radio reaches.
    static constexpr std::size_t mostHeard=maxRows-1;
    Page under() const {return current_==Ask?asked_:current_;}
    void save() {if(edits_.any() && card_!=Card::Saving && card_!=Card::Reading){card_=Card::Saving;++saveAsked_;}}
    void type(Field f) {typing_=f;setEntry("");current_=Typing;}
    const char* state(Field f) const {
        const auto i=static_cast<std::size_t>(f);
        if(edits_.changed[i])return edits_.value[i][0]?"NEW":"NONE";
        if(card_==Card::Reading)return "...";
        return known_.present[i]?"SET":"NOT SET";
    }
    const char* cardText() const {
        switch(card_) {
        case Card::Reading: return "READING";
        case Card::Ready: return edits_.any()?"NOT SAVED":"FILE READ";
        case Card::NoFile: return edits_.any()?"NOT SAVED":"NO FILE";
        case Card::NoCard: return "NO CARD";
        case Card::Saving: return "SAVING";
        case Card::Saved: return "SAVED";
        case Card::TooLong: return "TOO LONG";
        default: return "FAILED";
        }
    }
    // The networks heard now with a name, each name once at its strongest, strongest first.
    void listNetworks() {
        heardCount_=0;
        if(!store_)return;
        auto lease=store_->acquire();
        if(!lease)return;
        const auto& t=lease.value();
        for(std::size_t r=0;r<t.count;++r) {
            const auto& n=t.rows[r];
            if(!n.name[0])continue;
            Heard* same=nullptr;
            for(std::size_t h=0;h<heardCount_;++h)if(!std::strcmp(heard_[h].name,n.name))same=&heard_[h];
            const bool low=n.channel<=14;                    // No channel said counts as within reach.
            if(same){if(n.signal>same->signal){same->signal=n.signal;same->open=n.security==0;}same->low=same->low || low;continue;}
            Heard next{};std::snprintf(next.name,sizeof next.name,"%s",n.name);next.signal=n.signal;next.open=n.security==0;next.low=low;
            if(heardCount_<mostHeard)heard_[heardCount_++]=next;
            else {
                auto weakest=std::min_element(heard_.begin(),heard_.end(),[](const Heard& a,const Heard& b){return a.signal<b.signal;});
                if(next.signal>weakest->signal)*weakest=next;
            }
        }
        std::sort(heard_.begin(),heard_.begin()+heardCount_,[](const Heard& a,const Heard& b){return a.signal>b.signal;});
    }
    void forget() {edits_.wipe();wipeEntry();}

    Page current_=Fields,asked_=Fields;Field typing_=Field::WifiName;Card card_=Card::Reading;
    bool leaving_=false;upload::KeyEdits edits_{};upload::KeyStatus known_{};
    uint32_t statusAsked_=0,saveAsked_=0;
    const recon::NetworkStore* store_=nullptr;bool only24_=false;
    std::array<Heard,mostHeard> heard_{};std::size_t heardCount_=0;
};
}
