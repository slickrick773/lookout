#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
// The holder's own list: names and addresses he asked to be told of, beside the list a product ships.
// The product reads them from wherever they are written (a file on a card) and hands them over whole; this
// keeps them and says whether something heard is one of them. Core's Watchlist (sightings.h) gives every
// entry here one number, after all of its own, one label and one level.
//
// A name is compared whole, or by how it begins; capitals never matter, and a curly apostrophe, as phones
// write it in the names they give themselves, is a plain one. What a radio hands over can be less than
// the name: cut at so many bytes, a Bluetooth name its device shortened, or with an underscore for each byte
// that could not be printed. Each compare says which of those it may be.
//
// One task writes, any number read, and nobody waits: two lists, one in use, the other free to be filled. A
// reader marks the list it is in, and the writer is given the other one only while nobody is still in it.
namespace skateboard::core {
struct OwnEntry {
    enum Kind : uint8_t {Wifi=1,Ble,Address};
    static constexpr std::size_t nameMost=32;
    uint8_t kind=0,size=0;                       // Characters of a name, or bytes of an address (three to six).
    bool begins=false;                           // A name: true for "begins with".
    char text[nameMost+1]{};                     // A name as ownFold() leaves it, or the address's bytes.
    bool operator==(const OwnEntry& o) const {return kind==o.kind && size==o.size && begins==o.begins && !std::memcmp(text,o.text,size);}
};
// One character of a name as it is compared, and the way past it.
inline char ownFold(const char*& at) {
    const auto* u=reinterpret_cast<const uint8_t*>(at);
    if((u[0]==0xE2 && u[1]==0x80 && (u[2]==0x98 || u[2]==0x99))){at+=3;return '\'';}
    if(u[0]==0xCA && u[1]==0xBC){at+=2;return '\'';}
    const char c=*at++;
    return c>='A' && c<='Z'?static_cast<char>(c+32):c;
}
// How a name was come by. `cut`: it is no longer than this many bytes even when the name is. `shortened`: its device
// says there is more of it. `cleaned`: an underscore may be a byte that could not be printed, or a comma or a quote.
struct OwnHeard {std::size_t cut=0;bool shortened=false,cleaned=false;};
class OwnWatch {
public:
    static constexpr std::size_t most=32;
    static constexpr uint16_t onLink=0xFFFF;     // Its number between boards, whose own lists need not be alike (node_link.h's Alert).
    static constexpr const char* label="MY LIST";
    // `sum`: of what is in it, whatever the order. 0 is nothing in it; the same sum is the same list.
    struct List {OwnEntry entries[most];uint8_t count=0;uint32_t sum=0;};

    // --- The one task that writes.
    // The list to fill, empty; or null while somebody is still reading it: ask again later.
    List* spare() {
        const unsigned at=1u-active_.load();
        if(in_[at].load())return nullptr;
        lists_[at]=List{};return &lists_[at];
    }
    // What was put in the spare list is the list from now on.
    void use() {const unsigned at=1u-active_.load();active_.store(at);sum_.store(lists_[at].count?lists_[at].sum:0);}

    // --- Anyone.
    uint32_t sum() const {return sum_.load(std::memory_order_relaxed);}
    bool address(const uint8_t* a) const {
        return sum() && any([&](const OwnEntry& e){return e.kind==OwnEntry::Address && !std::memcmp(a,e.text,e.size);});
    }
    bool name(OwnEntry::Kind kind,const char* have,OwnHeard how={}) const {
        return sum() && have && *have && any([&](const OwnEntry& e){return e.kind==kind && same(e,have,how);});
    }
    static bool same(const OwnEntry& e,const char* have,OwnHeard how={}) {
        const bool atCut=how.cut && std::strlen(have)>=how.cut;
        const auto unprinted=[](char c){return c<32 || c>126 || c==',' || c=='"';};
        std::size_t i=0;
        while(i<e.size && *have) {
            const char* next=have;const char want=e.text[i];
            if(ownFold(next)==want){have=next;++i;continue;}
            if(want=='\'') {
                // A curly one's three bytes, as three underscores or cut off among them.
                std::size_t n=0;
                if(how.cleaned)while(n<3 && have[n]=='_')++n;
                else if(static_cast<uint8_t>(have[0])==0xE2)n=static_cast<uint8_t>(have[1])==0x80?2:1;
                if(n && !have[n] && atCut)return true;
                if(!how.cleaned || n<3)return false;
                have+=3;++i;continue;
            }
            if(!how.cleaned || *have!='_' || !unprinted(want))return false;
            ++have;++i;
        }
        if(i<e.size)return atCut;                // The name was cut before the entry's end: as much as is known agrees.
        return e.begins || (!*have && !how.shortened);
    }
private:
    template<class Test> bool any(Test test) const {
        for(;;) {
            const unsigned at=active_.load();
            in_[at].fetch_add(1);
            const bool still=active_.load()==at;           // Else it may be the writer's by now: the other one.
            bool found=false;
            if(still)for(std::size_t i=0;i<lists_[at].count && !found;++i)found=test(lists_[at].entries[i]);
            in_[at].fetch_sub(1);
            if(still)return found;
        }
    }
    List lists_[2]{};
    std::atomic<unsigned> active_{0};mutable std::atomic<unsigned> in_[2]{{0},{0}};std::atomic<uint32_t> sum_{0};
};
}
