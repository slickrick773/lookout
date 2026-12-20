#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace lookout {
// Bytes from one writer to one reader, with no lock: the radio's listener puts whole records
// in, the card's task takes them out. A record goes in whole or not at all; one that does not
// fit is counted and let go. The memory is the caller's.
class FrameRing {
public:
    FrameRing(uint8_t* room,std::size_t size):data_(room),size_(size){}
    // Writer: room for `bytes`, contiguous, or null. Then commit(bytes) to hand them over.
    uint8_t* reserve(std::size_t bytes) {
        const std::size_t head=head_.load(std::memory_order_relaxed),tail=tail_.load(std::memory_order_acquire);
        const std::size_t used=head-tail;
        if(!data_ || bytes==0 || bytes>size_)return nullptr;
        std::size_t at=head%size_;
        // A record does not wrap: if it would, the rest of the end is skipped (marked by a gap).
        std::size_t skip=at+bytes>size_?size_-at:0;
        if(used+skip+bytes>size_){++dropped_;return nullptr;}
        pendingSkip_=skip;
        return data_+(skip?0:at);
    }
    void commit(std::size_t bytes) {
        const std::size_t head=head_.load(std::memory_order_relaxed);
        if(pendingSkip_){gapAt_.store(head%size_,std::memory_order_relaxed);}
        head_.store(head+pendingSkip_+bytes,std::memory_order_release);pendingSkip_=0;
    }
    // Reader: the next run of bytes ready, contiguous, and how many; then release(bytes).
    const uint8_t* peek(std::size_t& bytes) {
        const std::size_t tail=tail_.load(std::memory_order_relaxed),head=head_.load(std::memory_order_acquire);
        if(head==tail){bytes=0;return nullptr;}
        const std::size_t at=tail%size_;
        const std::size_t gap=gapAt_.load(std::memory_order_relaxed);
        std::size_t end=at+(head-tail)>size_?size_:at+(head-tail);
        if(gap!=none && gap>=at && gap<end)end=gap;
        if(end==at){                                          // At a skipped end: go round.
            tail_.store(tail+(size_-at),std::memory_order_release);gapAt_.store(none,std::memory_order_relaxed);
            return peek(bytes);
        }
        bytes=end-at;return data_+at;
    }
    void release(std::size_t bytes){tail_.store(tail_.load(std::memory_order_relaxed)+bytes,std::memory_order_release);}
    std::size_t used() const {return head_.load(std::memory_order_acquire)-tail_.load(std::memory_order_acquire);}
    uint32_t dropped() const {return dropped_;}
    void clear(){tail_.store(head_.load(std::memory_order_acquire),std::memory_order_release);gapAt_.store(none,std::memory_order_relaxed);}
private:
    static constexpr std::size_t none=~std::size_t(0);
    uint8_t* data_;std::size_t size_;
    std::atomic<std::size_t> head_{0},tail_{0},gapAt_{none};
    std::size_t pendingSkip_=0;volatile uint32_t dropped_=0;
};
}
