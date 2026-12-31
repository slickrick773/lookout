#pragma once
// The board's external memory as its own heap gives it out, for tests of the order in which things are taken and given back. The heap is
// ESP-IDF's TLSF (components/heap/tlsf), and the board uses the copy in the chip's ROM, which takes no more than is asked; the newest
// source takes the whole step. By reading that code, for a heap of this size and a word of four bytes:
//   - each piece has twelve bytes of checks round it and is a multiple of four, and each block has four bytes of its own before it;
//   - free blocks are kept by size in steps, a step being a thirty-second of the power of two below;
//   - what is asked is taken from the smallest step whose every block is large enough, so from a hole of just its size only when that is
//     the least of a step; in a step, from the block freed last; and what is over stays free behind it;
//   - a block given back joins the free ones on both its sides.
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
class BoardHeap {
public:
    static constexpr std::size_t none=~std::size_t{0},own=2312;  // The second: the heap's own lists, off the top.
    explicit BoardHeap(std::size_t bytes) {blocks_[0]={bytes-own-8,false,0};}
    static constexpr std::size_t size(std::size_t bytes) {return (bytes+12+3)&~std::size_t{3};}
    // The least a free block must have for `bytes` to be taken from it.
    static constexpr std::size_t lookedFor(std::size_t bytes) {const std::size_t step=stepOf(size(bytes));return (size(bytes)+step-1)/step*step;}
    std::size_t take(std::size_t bytes) {
        const std::size_t least=lookedFor(bytes),wants=size(bytes);
        auto best=blocks_.end();
        for(auto it=blocks_.begin();it!=blocks_.end();++it) {
            const Block& b=it->second;
            if(b.used || b.size<least)continue;
            if(best==blocks_.end() || floor(b.size)<floor(best->second.size) || (floor(b.size)==floor(best->second.size) && b.freed>best->second.freed))best=it;
        }
        if(best==blocks_.end())return none;
        const std::size_t at=best->first,over=best->second.size-wants;
        best->second.used=true;
        if(over>=16){best->second.size=wants;blocks_[at+wants+4]={over-4,false,++clock_};}
        return at;
    }
    void give(std::size_t at) {
        auto it=blocks_.find(at);assert(it!=blocks_.end() && it->second.used);
        it->second.used=false;it->second.freed=++clock_;
        const auto next=std::next(it);
        if(next!=blocks_.end() && !next->second.used){it->second.size+=next->second.size+4;blocks_.erase(next);}
        if(it!=blocks_.begin())if(const auto before=std::prev(it);!before->second.used){before->second.size+=it->second.size+4;before->second.freed=clock_;blocks_.erase(it);}
    }
    // As heap_caps_get_free_size() says it.
    std::size_t free() const {std::size_t n=0;for(const auto& b:blocks_)if(!b.second.used)n+=b.second.size+4;return n>16?n-16:0;}
private:
    struct Block {std::size_t size;bool used;std::uint64_t freed;};
    static constexpr std::size_t stepOf(std::size_t size) {std::size_t power=1;while(power*2<=size)power*=2;return power>=32?power/32:1;}
    static constexpr std::size_t floor(std::size_t size) {return size/stepOf(size)*stepOf(size);}
    std::map<std::size_t,Block> blocks_;std::uint64_t clock_=0;
};
