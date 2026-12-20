#pragma once
// THIS IS MINE: the devices the holder has said are theirs. One of these raises no notice and no sound and is
// listed in grey under the rest, whatever the watch list says of it. Kept over a restart, by address, so it
// holds for a camera, a router or an earbud case that keeps its address, and not for a thing that changes it.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout {
class MineList {
public:
    static constexpr std::size_t most=32;
    static constexpr uint8_t layout=1;
    struct Saved {uint8_t layout=MineList::layout,count=0;uint8_t address[most][6]{};};
    static_assert(sizeof(Saved)==2+most*6);
    bool has(const uint8_t address[6]) const {return find(address)<saved_.count;}
    bool full() const {return saved_.count>=most;}
    std::size_t count() const {return saved_.count;}
    bool add(const uint8_t address[6]) {
        if(has(address))return true;
        if(full())return false;
        std::memcpy(saved_.address[saved_.count++],address,6);++revision_;return true;
    }
    void remove(const uint8_t address[6]) {
        const std::size_t i=find(address);if(i>=saved_.count)return;
        std::memcpy(saved_.address[i],saved_.address[--saved_.count],6);std::memset(saved_.address[saved_.count],0,6);++revision_;
    }
    void clear() {if(saved_.count){saved_=Saved{};++revision_;}}
    const Saved& saved() const {return saved_;}
    uint32_t revision() const {return revision_;}
    uint32_t loads() const {return loads_;}                 // Moves when a kept list is put in: what is shown of it is made again.
    bool load(const void* bytes,std::size_t size) {
        Saved s;if(size!=sizeof s)return false;
        std::memcpy(&s,bytes,size);if(s.layout!=layout || s.count>most)return false;
        saved_=s;++loads_;return true;
    }
private:
    std::size_t find(const uint8_t address[6]) const {
        std::size_t i=0;while(i<saved_.count && std::memcmp(saved_.address[i],address,6))++i;
        return i;
    }
    Saved saved_{};uint32_t revision_=0,loads_=0;
};
}
