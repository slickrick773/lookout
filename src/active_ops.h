#pragma once
#include <cstddef>
#include <cstdint>
// What the ACTIVE task-runner UI asks of whatever actually does the work.
// Every method is an empty stub: the screens call them at the right moments
// and nothing happens. A product derives from active_task_ops_t and does the
// work; there is no radio transmit here, and the UI never does any itself.
//
// The UI hands over only what it has gathered: which tool, which targets, and
// the three parameters the form collected. Results come back through the
// numbers the Run and Result screens are bound to, not through these calls.
namespace lookout {
struct active_task_ops_t {
    struct Parameters { uint16_t durationSeconds; int16_t channel; uint16_t intervalMs; };   // channel < 0 means auto.
    virtual ~active_task_ops_t() = default;
    virtual void begin(std::size_t /*tool*/, const std::size_t* /*targets*/, std::size_t /*count*/, Parameters /*params*/) {}
    virtual void stop() {}                 // The user asked to stop, or backed out of the run.
    virtual void acknowledge() {}          // The user left the result page.
};
}
