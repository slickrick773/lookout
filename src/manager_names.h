// Makers' names on a board with room to hold the whole file (firmware/s31_43c_manager): the card's
// vendors.bin, the handhelds' own file (vendor_index.h), read once into memory and looked up there. The pages
// ask by key; a new key is answered with an empty result and then the real one, as the handheld's firmware
// answers, and a key is asked once until the file held changes.
#pragma once
#include "vendor_index.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout::manager {
class Names {
public:
    // The file whole, the caller's to keep while this is used. Nothing held: every name comes back empty.
    void hold(const uint8_t* bytes,std::size_t size) {held_=bytes;size_=bytes?size:0;asked_=0;++files_;}
    bool held() const {return held_!=nullptr;}
    vendor::Result find(uint64_t key) const {
        vendor::Result none{};none.key=key;
        if(!held_)return none;
        return vendor::lookup(key,size_,[this](uint32_t offset,void* out,std::size_t length) {
            if(offset>size_ || length>size_-offset)return false;
            std::memcpy(out,held_+offset,length);return true;
        });
    }
    // Once a turn with the key the pages want now (0: none). True when `empty` and then `found` are to be
    // handed to the pages, in that order.
    bool step(uint64_t key,vendor::Result& empty,vendor::Result& found) {
        if(!key){asked_=0;return false;}
        if(key==asked_)return false;
        asked_=key;++lookups_;
        empty=vendor::Result{};empty.key=key;
        found=find(key);
        if(found.name[0])++named_;
        return true;
    }
    uint32_t lookups() const {return lookups_;}
    uint32_t named() const {return named_;}
private:
    const uint8_t* held_=nullptr;std::size_t size_=0;
    uint64_t asked_=0;uint32_t lookups_=0,named_=0,files_=0;
};
} // namespace lookout::manager
