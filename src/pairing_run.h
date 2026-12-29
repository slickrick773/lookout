#pragma once
// Pairing on a board, either chip: src/pairing.h with the chip's store, its random source and the node link behind it.
// ESP-IDF's own calls, which both the Arduino boards and the 4.3" board have; the desk tests the part above it.
//
// The key is kept in the flash's settings store under a name of its own, "pairing", apart from the settings: never on the
// card, and never on the serial line but as src/pairing.h says it. Whoever reads a board's flash whole has it.
// All of this is the loop's task's: the store is written from it, and its stack is in internal memory.
#include "pairing.h"
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <nvs.h>
#include <ctime>
namespace lookout::pairing {
template<class Radio> class Run final : public Host {
    using Heard=skateboard::core::nodelink::Heard;
    static constexpr std::size_t boardsMost=48;                // As many as a board that manages can hear, with a few over. None is forgotten to make room.
public:
    using Say=void(*)(const char*);
    Run(Kind kind,Say say) : board_(*this,kind),say_(say) {}
    // Once, with the settings store up and before the link is: from here on no frame goes the wrong way.
    void start() {board_.start();}
    Board& board() {return board_;}
    // From the task that reads the cable. True: it was one of these, and the loop has it or the computer will ask again.
    bool heard(const char* text,std::size_t n) {
        if(n<5 || std::memcmp(text,"PAIR,",5))return false;
        mail_.put(text,n);
        return true;
    }
    // Each turn of the loop. True when a line was answered: the board may be paired, or another key's, since.
    bool step(uint32_t now) {return mail_.take([&](const char* text,std::size_t n){board_.line(text,n,now);});}
    // Kept here too, for the key that is given later.
    void takeOpen(bool yes) {if(yes!=open_){open_=yes;Radio::door().takeOpen(yes);}}
    void worksFor(const uint8_t* address) {has_=address!=nullptr;if(address)std::memcpy(works_,address,6);Radio::door().worksFor(address);}
    // Whether that board has been heard with this key since this one was switched on: before that, nothing but a question is taken there.
    bool met(const uint8_t address[6]) {return !Radio::door().hasKey() || Radio::door().knows(address);}
    // Each node here now marked paired or open, for NODES, and counted for the page. A handheld that is heard at all is paired.
    template<class Row> void mark(Row* rows,std::size_t count) {
        paired_=openNodes_=0;
        for(std::size_t i=0;i<count;++i) {
            using Pair=typename Row::Pair;
            const bool has=board_.locked() && Radio::door().knowsNode(rows[i].id);
            rows[i].pair=!board_.locked()?Pair::Unsaid:has?Pair::Paired:Pair::Open;
            if(!rows[i].handheld && board_.locked())++(has?paired_:openNodes_);
        }
    }
    Seen seen() {return {paired_,openNodes_,otherKey(),Radio::door().clearPlaces()};}
    // Frames locked with a key that is not this board's, since it was switched on.
    uint32_t otherKey() {return Radio::door().heard(Heard::OtherKey);}
    // For the serial line: counts, and no digits.
    void line(char* out,std::size_t room) {
        auto& door=Radio::door();const auto n=[&](Heard h){return static_cast<unsigned long>(door.heard(h));};
        std::snprintf(out,room,"state=%d,why=%d,boards=%u,taken=%lu,plain=%lu,in_the_clear=%lu,other_key=%lu,bad=%lu,again=%lu,unproven=%lu,full=%lu,not_said=%lu,clear_places=%lu,paired_only=%d",static_cast<int>(board_.state()),
                      static_cast<int>(board_.why()),static_cast<unsigned>(door.boards()),n(Heard::Taken),n(Heard::Plain),n(Heard::InTheClear),n(Heard::OtherKey),n(Heard::Bad),n(Heard::Again),
                      n(Heard::Unproven),n(Heard::Full),static_cast<unsigned long>(door.notSaid()),static_cast<unsigned long>(door.clearPlaces()),board_.pairedOnly()?1:0);
    }
    static constexpr std::size_t lineRoom=288;

private:
    static constexpr const char* store="pairing";
    // One value read or written, with the store opened and shut around it. Nothing there: true, and `there` false.
    template<class Get> static bool read(Get get,bool& there) {
        there=false;nvs_handle_t handle;
        esp_err_t e=nvs_open(store,NVS_READONLY,&handle);
        if(e==ESP_OK){e=get(handle);nvs_close(handle);}
        there=e==ESP_OK;
        return there || e==ESP_ERR_NVS_NOT_FOUND;
    }
    template<class Set> static bool write(Set set) {
        nvs_handle_t handle;
        if(nvs_open(store,NVS_READWRITE,&handle)!=ESP_OK)return false;
        const bool ok=set(handle)==ESP_OK && nvs_commit(handle)==ESP_OK;
        nvs_close(handle);
        return ok;
    }
    bool readKey(uint8_t key[keySize],bool& there) override {
        std::size_t n=keySize;
        return read([&](nvs_handle_t h){return nvs_get_blob(h,"key",key,&n);},there) && (!there || n==keySize);
    }
    bool writeKey(const uint8_t key[keySize]) override {return write([&](nvs_handle_t h){return nvs_set_blob(h,"key",key,keySize);});}
    bool eraseKey() override {return write([](nvs_handle_t h){const esp_err_t e=nvs_erase_key(h,"key");return e==ESP_ERR_NVS_NOT_FOUND?ESP_OK:e;});}
    bool readStart(uint32_t& start) override {start=0;bool there;return read([&](nvs_handle_t h){return nvs_get_u32(h,"start",&start);},there);}
    bool writeStart(uint32_t start) override {return write([&](nvs_handle_t h){return nvs_set_u32(h,"start",start);});}
    bool readSwitches(uint8_t& switches) override {switches=0;bool there;return read([&](nvs_handle_t h){return nvs_get_u8(h,"switches",&switches);},there);}
    bool writeSwitches(uint8_t switches) override {return write([&](nvs_handle_t h){return nvs_set_u8(h,"switches",switches);});}
    void random(uint8_t* out,std::size_t n) override {esp_fill_random(out,n);}
    uint32_t clock() override {const time_t now=time(nullptr);return now>0 && now<=0xFFFFFFFFll?static_cast<uint32_t>(now):0;}
    bool lock(const uint8_t key[keySize],uint32_t start) override {
        constexpr std::size_t size=Radio::Door::room(boardsMost);
        if(!place_)place_=static_cast<uint8_t*>(heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
        if(!place_)place_=static_cast<uint8_t*>(heap_caps_malloc(size,MALLOC_CAP_8BIT));
        uint8_t own[6];
        if(!place_ || esp_read_mac(own,ESP_MAC_WIFI_STA)!=ESP_OK || !Radio::door().begin(key,own,start,place_,size))return false;
        Radio::door().takeOpen(open_);Radio::door().worksFor(has_?works_:nullptr);
        return true;
    }
    void shut() override {Radio::door().close();}
    void open() override {Radio::door().end();}
    uint32_t digits() override {return Radio::door().digits();}
    void say(const char* line) override {say_(line);}
    Board board_;Mail mail_;Say say_;
    uint8_t* place_=nullptr;uint8_t works_[6]{};bool has_=false,open_=false;uint8_t paired_=0,openNodes_=0;
};
}
