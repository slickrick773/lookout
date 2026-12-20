#pragma once
#include "skateboard/core.h"
#include <array>
#include <cstdio>

namespace skateboard {

// Long-running work that outlives the page that started it.
//
// A Job owns its own state. Pages are views: they read the job and send it
// start() and stop(). A shell keeps a JobRegistry so it can show what is
// running on every page and stop any of it from anywhere. Nothing here creates
// a thread; a product whose job runs in its own task implements start() and
// stop() by handing the request to that task.
enum class JobState : uint8_t { Idle, Starting, Running, Stopping, Failed };

class Job {
public:
    virtual ~Job() = default;
    virtual const char* name() const = 0;          // A short label, for example "LOGGER".
    virtual JobState state() const = 0;
    virtual void start() = 0;
    // Ask the job to stop. Must return at once, and must be safe to call again
    // while it is stopping or after it has stopped: a shell calls it from the UI
    // loop and may call it twice. A job that needs time to wind down reports
    // Stopping until it has, and is still counted as running meanwhile.
    virtual void stop() = 0;
    // Called every pass with the clock. Cheap, and safe to call more than once per pass.
    virtual void service(uint32_t /*nowMs*/) {}
    virtual uint32_t elapsedSeconds() const { return 0; }
    virtual const char* status() const { return ""; }   // One line, for example "74 records".
    // Changes whenever anything a view shows has changed.
    virtual uint32_t revision() const = 0;
    bool active() const {
        const JobState s = state();
        return s == JobState::Starting || s == JobState::Running || s == JobState::Stopping;
    }
};

template <std::size_t Capacity = 8> class JobRegistry {
public:
    bool add(Job& job) {
        if (count_ >= Capacity) return false;
        jobs_[count_++] = &job;
        return true;
    }
    std::size_t count() const { return count_; }
    Job* job(std::size_t i) const { return i < count_ ? jobs_[i] : nullptr; }
    std::size_t activeCount() const {
        std::size_t n = 0;
        for (std::size_t i = 0; i < count_; ++i) n += jobs_[i]->active();
        return n;
    }
    // The i-th job that is running, in registration order.
    Job* activeJob(std::size_t position) const {
        for (std::size_t i = 0; i < count_; ++i)
            if (jobs_[i]->active() && position-- == 0) return jobs_[i];
        return nullptr;
    }
    void stopAll() { for (std::size_t i = 0; i < count_; ++i) if (jobs_[i]->active()) jobs_[i]->stop(); }
    // Service every job. True when something a view shows has changed since the last call.
    bool service(uint32_t nowMs) {
        uint32_t sum = 0;
        for (std::size_t i = 0; i < count_; ++i) { jobs_[i]->service(nowMs); sum += jobs_[i]->revision(); }
        const bool changed = sum != seen_;
        seen_ = sum;
        return changed;
    }
private:
    std::array<Job*, Capacity> jobs_{};
    std::size_t count_ = 0;
    uint32_t seen_ = 0;
};

// Something a job wants the person to know. The shell decides how to show it.
struct Notice {
    char title[16] = {};
    char message[16] = {};
    Role role = Role::Accent;
    Action act = 0;            // What the shell does if the person asks for more; 0 for nothing.
    uint32_t tag = 0;          // The poster's own label, so a shell can filter or group.
};

// A bounded first-in first-out queue of notices. Not safe across threads: a
// product with tasks drains its own queue into this one from the UI loop.
template <std::size_t Capacity = 8> class NoticeQueue {
public:
    bool post(const char* title, const char* message, Role role = Role::Accent, Action act = 0, uint32_t tag = 0) {
        if (size_ >= Capacity) { ++dropped_; return false; }
        Notice& n = items_[(head_ + size_) % Capacity];
        std::snprintf(n.title, sizeof n.title, "%s", title ? title : "");
        std::snprintf(n.message, sizeof n.message, "%s", message ? message : "");
        n.role = role; n.act = act; n.tag = tag;
        ++size_; ++revision_; ++posted_;
        return true;
    }
    bool empty() const { return size_ == 0; }
    std::size_t size() const { return size_; }
    const Notice& front() const { return items_[head_]; }
    void pop() { if (size_) { head_ = (head_ + 1) % Capacity; --size_; ++revision_; } }
    uint32_t dropped() const { return dropped_; }
    uint32_t revision() const { return revision_; }   // Moves on every post and every pop.
    uint32_t posted() const { return posted_; }       // Notices taken since start: moves only when one arrives.
private:
    std::array<Notice, Capacity> items_{};
    std::size_t head_ = 0, size_ = 0;
    uint32_t dropped_ = 0, revision_ = 0, posted_ = 0;
};

} // namespace skateboard
