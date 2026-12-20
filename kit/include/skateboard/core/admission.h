#pragma once
#include <atomic>
#include <cstdint>
// Core: the gate a radio callback passes through, and the way to shut it and
// know the callback has gone quiet. One 32-bit word holds the gate's state,
// how many callers are inside, and how many have been let in since it opened,
// so letting one in is a single compare-and-add and letting it out a single
// subtract. Nothing is allocated, queued or logged, and nothing blocks on the
// callback's side.
//
// The side that owns the gate (a scan task) opens it, and at the end of a pass
// closes it and drains it: waits, for a bounded time, until nobody is inside.
// If the wait runs out the gate is quarantined, not assumed idle: somebody is
// still inside, the buffers they write are not safe to read, and the gate
// stays shut until recover() finds it empty.
//
// It knows no radio and no clock. drain() is handed the wait.
namespace skateboard::core {
class Admission {
public:
    enum class State : uint8_t {Closed=0,Open=1,Closing=2,Quarantined=3};
    enum class Drained : uint8_t {Quiet,Quarantined};
    struct Counts {uint32_t admitted=0,turnedAway=0;};

    // The callback's side. True: inside, and leave() must follow. False: turned away, counted.
    bool enter() noexcept {
        uint32_t seen=word_.load(std::memory_order_relaxed);
        for(;;) {
            if((seen>>stateShift)!=static_cast<uint32_t>(State::Open) || (seen&insideMask)==insideMask) {
                turnedAway_.fetch_add(1,std::memory_order_relaxed);
                return false;
            }
            // One inside, one admitted, in one step. The admitted count wraps within its field.
            const uint32_t next=(seen&~admittedMask)|((seen+admittedOne)&admittedMask);
            if(word_.compare_exchange_weak(seen,next+1,std::memory_order_acquire,std::memory_order_relaxed))return true;
        }
    }
    void leave() noexcept {word_.fetch_sub(1,std::memory_order_release);}
    // Enter for the length of a scope.
    class Ticket {
    public:
        explicit Ticket(Admission& gate) noexcept : gate_(gate.enter()?&gate:nullptr) {}
        Ticket(const Ticket&)=delete;
        Ticket& operator=(const Ticket&)=delete;
        ~Ticket() {if(gate_)gate_->leave();}
        explicit operator bool() const noexcept {return gate_!=nullptr;}
    private:
        Admission* gate_;
    };

    // The owner's side. One owner; these are not for the callback.
    // Open a closed gate, with the admitted count at zero. False if it is not closed. The
    // turned-away count is not touched here: callers come to a shut gate too, and resetting
    // it would lose whoever came between the owner's last look and this.
    bool open() noexcept {
        uint32_t seen=word_.load(std::memory_order_relaxed);
        if((seen>>stateShift)!=static_cast<uint32_t>(State::Closed) || (seen&insideMask))return false;
        word_.store(static_cast<uint32_t>(State::Open)<<stateShift,std::memory_order_release);
        return true;
    }
    // Stop letting callers in. Those inside carry on; drain() waits for them.
    void close() noexcept {setState(State::Open,State::Closing);}
    // Wait until nobody is inside: `wait` is called between looks, at most `waits` times.
    // Quiet: the gate is closed and empty. Quarantined: the waits ran out with somebody inside.
    template <typename Wait> Drained drain(uint32_t waits,Wait&& wait) noexcept {
        close();
        for(uint32_t n=0;;++n) {
            if(!inside()){setState(State::Closing,State::Closed);return state()==State::Closed?Drained::Quiet:Drained::Quarantined;}
            if(n>=waits)break;
            wait();
        }
        setState(State::Closing,State::Quarantined);
        return Drained::Quarantined;
    }
    // A quarantined gate that has emptied at last becomes a closed one. False while somebody is inside.
    bool recover() noexcept {
        if(state()!=State::Quarantined || inside())return false;
        setState(State::Quarantined,State::Closed);
        return state()==State::Closed;
    }
    // A look: admitted since the gate was opened, turned away since the last take().
    Counts counts() const noexcept {
        return {(word_.load(std::memory_order_acquire)&admittedMask)>>admittedShift,turnedAway_.load(std::memory_order_relaxed)};
    }
    // The account of one opening, for the owner once the gate is closed: admitted since it was
    // opened, and turned away since the last take, which is taken out as it is read so that
    // none is counted twice and none is lost.
    Counts take() noexcept {
        return {(word_.load(std::memory_order_acquire)&admittedMask)>>admittedShift,turnedAway_.exchange(0,std::memory_order_relaxed)};
    }
    State state() const noexcept {return static_cast<State>(word_.load(std::memory_order_acquire)>>stateShift);}
    uint32_t inside() const noexcept {return word_.load(std::memory_order_acquire)&insideMask;}

    // The word: 8 bits of callers inside, 22 bits of callers admitted, 2 bits of state.
    static constexpr uint32_t insideMask=0xFFu,admittedShift=8,admittedOne=1u<<admittedShift,
                              admittedMask=0x3FFFFFu<<admittedShift,stateShift=30;

private:
    // Change the state if it is `from`, leaving the counts as they are.
    void setState(State from,State to) noexcept {
        uint32_t seen=word_.load(std::memory_order_relaxed);
        while((seen>>stateShift)==static_cast<uint32_t>(from) &&
              !word_.compare_exchange_weak(seen,(seen&~(3u<<stateShift))|(static_cast<uint32_t>(to)<<stateShift),
                                           std::memory_order_acq_rel,std::memory_order_relaxed)) {}
    }
    std::atomic<uint32_t> word_{0};
    std::atomic<uint32_t> turnedAway_{0};
};
}
