#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace skateboard {

// Fixed-capacity immutable snapshots for one publisher and any number of readers.
// The publisher never changes a bank while a SnapshotLease pins it. If every
// non-current bank is pinned, publish returns false and the caller may count a drop.
template <typename T, std::size_t Banks = 3> class SnapshotStore {
    static_assert(std::is_trivially_copyable<T>::value,
                  "snapshot data must be a bounded value type");
    static_assert(Banks >= 3, "at least three banks are required");
    static constexpr uint32_t Writer = uint32_t{1} << 31;
    static constexpr uint32_t Readers = Writer - 1;
    struct Bank {
        std::atomic<uint32_t> state{0};
        T value{};
        uint32_t generation = 0;
    };
public:
    class SnapshotLease {
    public:
        SnapshotLease() = default;
        SnapshotLease(const SnapshotLease&) = delete;
        SnapshotLease& operator=(const SnapshotLease&) = delete;
        SnapshotLease(SnapshotLease&& other) noexcept { moveFrom(other); }
        SnapshotLease& operator=(SnapshotLease&& other) noexcept {
            if (this != &other) { reset(); moveFrom(other); }
            return *this;
        }
        ~SnapshotLease() { reset(); }
        explicit operator bool() const { return bank_ != nullptr; }
        const T* operator->() const { return bank_ ? &bank_->value : nullptr; }
        const T& value() const { return bank_->value; }
        uint32_t generation() const { return bank_ ? bank_->generation : 0; }
        void reset() {
            if (bank_) { bank_->state.fetch_sub(1, std::memory_order_release); bank_ = nullptr; }
        }
    private:
        friend class SnapshotStore;
        explicit SnapshotLease(Bank* bank) : bank_(bank) {}
        void moveFrom(SnapshotLease& other) { bank_ = other.bank_; other.bank_ = nullptr; }
        Bank* bank_ = nullptr;
    };

    SnapshotStore() = default;
    SnapshotStore(const SnapshotStore&) = delete;
    SnapshotStore& operator=(const SnapshotStore&) = delete;

    // Single-publisher API. No allocation or waiting; false means every spare
    // bank is leased and this update should be coalesced or counted as dropped.
    bool publish(const T& value) {
        const std::size_t current = active_.load(std::memory_order_seq_cst);
        for (std::size_t offset = 1; offset < Banks; ++offset) {
            const std::size_t index = (current + offset) % Banks;
            uint32_t expected = 0;
            if (!banks_[index].state.compare_exchange_strong(
                    expected, Writer, std::memory_order_acquire,
                    std::memory_order_relaxed)) continue;
            banks_[index].value = value;
            banks_[index].generation = generation_.fetch_add(1, std::memory_order_relaxed) + 1;
            banks_[index].state.store(0, std::memory_order_release);
            active_.store(index, std::memory_order_seq_cst);
            return true;
        }
        return false;
    }

    // Single-publisher API for large values. Copies the current value into a
    // spare bank, lets `change` edit it in place, and publishes it, so the
    // publisher needs no copy of its own. False as for publish().
    template <typename F> bool update(F&& change) {
        const std::size_t current = active_.load(std::memory_order_seq_cst);
        for (std::size_t offset = 1; offset < Banks; ++offset) {
            const std::size_t index = (current + offset) % Banks;
            uint32_t expected = 0;
            if (!banks_[index].state.compare_exchange_strong(
                    expected, Writer, std::memory_order_acquire,
                    std::memory_order_relaxed)) continue;
            // The current bank does not change while it is current: only this publisher writes.
            banks_[index].value = banks_[current].value;
            change(banks_[index].value);
            banks_[index].generation = generation_.fetch_add(1, std::memory_order_relaxed) + 1;
            banks_[index].state.store(0, std::memory_order_release);
            active_.store(index, std::memory_order_seq_cst);
            return true;
        }
        return false;
    }

    SnapshotLease acquire() const {
        // Bounded retries keep this safe to call from a frame scheduler. A brief
        // publisher race may yield an empty lease; the caller retries next frame.
        // Every atomic observation/CAS consumes this one shared budget. In
        // particular, a contended reader-counter CAS cannot spin independently
        // of the outer active-bank retry limit.
        std::size_t attempts = 0;
        while (attempts < Banks * 2) {
            ++attempts;
            const std::size_t index = active_.load(std::memory_order_seq_cst);
            Bank& bank = const_cast<Bank&>(banks_[index]);
            ++attempts;
            if (attempts > Banks * 2) break;
            uint32_t state = bank.state.load(std::memory_order_acquire);
            while (!(state & Writer) && (state & Readers)) {
                if (attempts >= Banks * 2) return {};
                if ((state & Readers) == Readers) break;
                ++attempts;
                if (bank.state.compare_exchange_weak(state, state + 1,
                        std::memory_order_acquire, std::memory_order_relaxed)) {
                    if (active_.load(std::memory_order_seq_cst) == index)
                        return SnapshotLease(&bank);
                    bank.state.fetch_sub(1, std::memory_order_release);
                    break;
                }
            }
            if (state == 0) {
                if (attempts >= Banks * 2) return {};
                ++attempts;
                if (bank.state.compare_exchange_strong(state, 1,
                        std::memory_order_acquire, std::memory_order_relaxed)) {
                    if (active_.load(std::memory_order_seq_cst) == index)
                        return SnapshotLease(&bank);
                    bank.state.fetch_sub(1, std::memory_order_release);
                }
            }
        }
        return {};
    }

    uint32_t lastGeneration() const { return generation_.load(std::memory_order_acquire); }

private:
    mutable std::array<Bank, Banks> banks_{};
    std::atomic<std::size_t> active_{0};
    std::atomic<uint32_t> generation_{0};
};

// The other direction: a few ids a reader asks the publisher to keep, such as
// the row a detail page has open. One task pins and unpins; the publisher
// only looks. A pin is a request, not a promise: a row can be dropped in the
// instant before its pin lands, so the reader must still cope with it gone.
template <std::size_t Capacity = 4> class PinSet {
public:
    bool pin(uint32_t id) {
        if (!id) return false;
        if (holds(id)) return true;
        for (auto& slot : ids_) if (!slot.load(std::memory_order_relaxed)) { slot.store(id, std::memory_order_release); return true; }
        return false;
    }
    void unpin(uint32_t id) {
        if (id) for (auto& slot : ids_) if (slot.load(std::memory_order_relaxed) == id) slot.store(0, std::memory_order_release);
    }
    bool holds(uint32_t id) const {
        if (id) for (const auto& slot : ids_) if (slot.load(std::memory_order_acquire) == id) return true;
        return false;
    }
private:
    std::array<std::atomic<uint32_t>, Capacity> ids_{};
};

// A bounded table for a SnapshotStore: `count` rows are in use. `revision` is
// the publisher's own counter, for a reader to tell one table from the next.
template <typename Row, std::size_t Capacity> struct SnapshotTable {
    uint32_t revision = 0;
    std::size_t count = 0;
    std::array<Row, Capacity> rows{};
    static constexpr std::size_t capacity = Capacity;
};

} // namespace skateboard
