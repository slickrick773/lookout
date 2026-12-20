#pragma once
#include "skateboard/core.h"

namespace skateboard {

// An application running inside another one (a section of a larger product)
// sends this from its first page to ask to be closed. The host watches for it
// and never passes it on.
constexpr Action exitAction = 0xFFFFFFF0u;
// A hosted application's header status block sends this when it is tapped. The
// host handles it, for example by showing what is running.
constexpr Action statusAction = 0xFFFFFFF1u;

struct StatusItem;

// A request to open another section of a host at a target of that section's
// choosing. It is an ordinary action value, so any control, row or notice can
// carry it; the host decodes it. Section 0 is not used.
constexpr Action navigateBase = 0xFE000000u;
constexpr Action navigateTo(uint8_t section, uint16_t target = 0) {
    return navigateBase | (static_cast<Action>(section) << 16) | target;
}
constexpr bool isNavigate(Action action) { return (action & 0xFF000000u) == navigateBase; }
constexpr uint8_t navigateSection(Action action) { return static_cast<uint8_t>(action >> 16); }
constexpr uint16_t navigateTarget(Action action) { return static_cast<uint16_t>(action); }

// What to repaint after an action changed the application's model.
struct Repaint {
    Rect damage{};           // Empty repaints the whole screen.
    bool keepInput = false;  // Hit geometry is unchanged, so input stays live.
    bool thenHeader = false; // Repaint the header band once `damage` is done.
};

// An application as the run loop sees it: a screen that also turns pointer
// events into actions and actions into model changes. The application owns its
// Input, navigation, data and services. Only the first five calls are required.
class Application : public Screen {
public:
    virtual const Theme& theme() const = 0;
    // The generation of the Input this application dispatches through.
    virtual uint32_t generation() const = 0;
    // `ready` is false while the visible frame does not yet match the model.
    virtual Action dispatch(PointerEvent event, bool ready) = 0;
    // Change the model for one action and say what must be repainted.
    virtual Repaint perform(Action action) = 0;

    // A scroll that keeps following the finger. While a frame is in flight the
    // run loop holds the latest one instead of restarting the frame each time.
    virtual bool liveScroll(Action) const { return false; }
    // Identity of the visible page. Nonzero lets one content gesture made during
    // a redraw wait and run against the new page once it is on screen.
    virtual uint32_t route() const { return 0; }
    // Controls that stay live during a redraw, such as top-level tabs. The run
    // loop routes the whole gesture to dispatch() with `ready` still false; the
    // application must accept these controls regardless of `ready`.
    virtual bool priority(Point) const { return false; }
    // A press that is still down: for how long, and where the finger is now.
    // Called every pass while a finger is on the glass. Return an action to make
    // this a long press: it is applied once, and the rest of that touch,
    // including its release, is ignored.
    virtual Action held(uint32_t /*heldMs*/, Point /*at*/) { return 0; }
    // A host's own header symbol, shown beside this application's, and the
    // action a tap on the status block sends (0 for none). An application with a
    // frame stores both and puts them in its header.
    virtual void shellStatus(const StatusItem& /*item*/, Action /*action*/) {}
    // Periodic model refresh. True means the screen must be repainted.
    virtual bool tick(uint32_t /*nowMs*/) { return false; }
    // Asked once after tick() returned true: what that refresh has to repaint. The whole
    // screen, unless the application knows that only a part of it moved.
    virtual Repaint refreshed() { return {}; }
    // The display changed size or orientation: lay out for `size` from now on.
    virtual void resized(Size /*size*/) {}
    // Bracket one render frame, for example to pin a data snapshot.
    virtual void beginFrame() {}
    virtual void endFrame() {}
};

// The run loop every Skateboard application shares: frame scheduling, input
// gating while a frame is in flight, one queued content gesture, one held live
// scroll, and the first reveal. No heap, no hardware access, no global state.
//
// Call order each pass: pointer() for a new pointer event, then step().
class Runtime {
public:
    struct Status {
        bool reveal = false; // Turn the backlight on now. Reported once.
    };

    // `settleMs` is the wait between the first complete frame and the reveal;
    // the glass lags the panel memory, so lighting at once can show old pixels.
    Runtime(Application& app, Size size, uint16_t* strip, std::size_t stripPixels,
            int rowsPerStep = 8, uint32_t settleMs = 150)
        : app_(app), size_(size), renderer_(strip, stripPixels),
          rows_(rowsPerStep), settleMs_(settleMs) {}
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    // Paint the first frame. False if the size or strip buffer is unusable.
    bool start() {
        inputReady_ = false;
        running_ = begin({});
        return running_;
    }
    // Forget everything, including the reveal. For restarting after a failure.
    void stop() {
        renderer_.cancel();
        app_.endFrame();
        running_ = inputReady_ = headerPending_ = false;
        settling_ = revealed_ = firstFrameDone_ = false;
        contactActive_ = priorityGesture_ = false;
        holdFired_ = swallow_ = false;
        clearQueue();
        heldScroll_ = 0;
        clearApplied();
    }

    // The display changed size or orientation, for example after a rotation.
    // Anything in flight is dropped and the whole screen is painted again.
    bool resize(Size size) {
        renderer_.cancel();
        app_.endFrame();
        clearQueue();
        heldScroll_ = 0;
        headerPending_ = contactActive_ = priorityGesture_ = false;
        size_ = size;
        app_.resized(size);
        inputReady_ = false;
        running_ = begin({});
        return running_;
    }

    bool running() const { return running_; }
    Size size() const { return size_; }
    bool busy() const { return renderer_.busy(); }
    bool inputReady() const { return inputReady_; }
    bool revealed() const { return revealed_; }
    Action heldScroll() const { return heldScroll_; }
    Action lastApplied() const { return lastApplied_; }
    unsigned appliedCount() const { return appliedCount_; }
    void clearApplied() { lastApplied_ = 0; appliedCount_ = 0; }
    Renderer& renderer() { return renderer_; }

    // Feed one pointer event; any resulting action is applied.
    void pointer(PointerEvent event) {
        if (!running_) return;
        apply(dispatch(event));
    }

    // Apply an action directly, as if a control had produced it.
    void apply(Action action) {
        if (!action) return;
        lastApplied_ = action;
        ++appliedCount_;
        if (app_.liveScroll(action) && renderer_.busy()) {
            heldScroll_ = action;
            return;
        }
        heldScroll_ = 0;
        renderer_.cancel(); // Retire the old model before changing it.
        headerPending_ = false;
        app_.endFrame();
        const Repaint repaint = app_.perform(action);
        inputReady_ = repaint.keepInput;
        headerPending_ = repaint.thenHeader;
        running_ = begin(repaint.damage);
        if (!running_) inputReady_ = false;
    }

    // Advance by at most one strip. Call once per loop pass.
    Status step(uint32_t nowMs, Display& display) {
        Status status;
        if (!running_) return status;
        lastStep_ = nowMs;
        if (contactActive_ && !holdFired_) {
            const Action longPress = app_.held(uint32_t(nowMs - contactSince_), lastPoint_);
            if (longPress) {
                // The press has become a long press: withdraw it, act, and ignore the release.
                holdFired_ = swallow_ = true;
                app_.dispatch({PointerPhase::Cancel, lastPoint_, lastGeneration_}, inputReady_);
                clearQueue();
                priorityGesture_ = false;
                apply(longPress);
            }
        }
        if (settling_ && uint32_t(nowMs - settleFrom_) >= settleMs_) {
            settling_ = false;
            revealed_ = true;
            status.reveal = true;
        }
        if (renderer_.busy()) {
            if (renderer_.step(display) == Step::Complete) frameComplete(nowMs);
        } else if (!contactActive_ && app_.tick(nowMs)) {
            // A refresh can change hit identities and retire the generation, unless the
            // application says its hit geometry is as it was.
            const Repaint repaint = app_.refreshed();
            inputReady_ = inputReady_ && repaint.keepInput;
            headerPending_ = repaint.thenHeader;
            running_ = begin(repaint.damage);
            if (!running_) inputReady_ = false;
        }
        return status;
    }

private:
    bool begin(Rect damage) {
        app_.beginFrame();
        const bool ok = renderer_.begin(app_, size_, app_.theme(), rows_, damage);
        if (!ok) app_.endFrame();
        return ok;
    }

    static bool movedFar(Point from, Point to) {
        const int dx = to.x - from.x, dy = to.y - from.y;
        return dx * dx + dy * dy > 144;
    }
    void clearQueue() { queuedPress_ = queuedComplete_ = queuedMoved_ = false; }

    Action dispatch(PointerEvent event) {
        const uint32_t route = app_.route();
        const bool up = event.phase == PointerPhase::Up, cancel = event.phase == PointerPhase::Cancel;
        if (event.phase == PointerPhase::Down) { contactActive_ = true; contactSince_ = lastStep_; holdFired_ = swallow_ = false; }
        if (up || cancel) contactActive_ = false;
        lastPoint_ = event.point; lastGeneration_ = event.generation;
        if (swallow_) { if (up || cancel) swallow_ = false; return 0; }

        // A queued gesture belongs to the page and generation it was made on.
        if (!route || ((queuedPress_ || queuedComplete_) &&
                       (queuedRoute_ != route || queuedGeneration_ != app_.generation())))
            clearQueue();

        if (route && event.phase == PointerPhase::Down && app_.priority(event.point)) {
            // A real press on a priority control beats older deferred content.
            clearQueue();
            priorityGesture_ = true;
        }
        if (priorityGesture_) {
            const Action action = app_.dispatch(event, inputReady_);
            if (up || cancel) priorityGesture_ = false;
            return action;
        }
        if (inputReady_ || !route) return app_.dispatch(event, inputReady_);

        // A frame is in flight. The first completed content gesture owns the
        // one queue slot; later gestures never replace it.
        if (queuedComplete_) return 0;
        if (event.phase == PointerPhase::Down) {
            if (!queuedPress_) {
                queuedPress_ = true;
                queuedDown_ = queuedMove_ = event.point;
                queuedMoved_ = false;
                queuedRoute_ = route;
                queuedGeneration_ = event.generation;
            }
        } else if (event.phase == PointerPhase::Move && queuedPress_) {
            queuedMove_ = event.point;
            if (movedFar(queuedDown_, event.point)) queuedMoved_ = true;
        } else if (up && queuedPress_) {
            queuedMove_ = event.point;
            if (movedFar(queuedDown_, event.point)) queuedMoved_ = true;
            if (event.generation == queuedGeneration_) {
                queuedComplete_ = true;
                queuedUp_ = event.point;
            }
            queuedPress_ = false;
        } else if (cancel) {
            queuedPress_ = false;
            queuedMoved_ = false;
        } else {
            // Let an already active drag or swipe finish while redraw is pending.
            return app_.dispatch(event, false);
        }
        return 0;
    }

    // Replay the queued gesture against the frame that is now on screen.
    void flushQueue() {
        if (!queuedComplete_ && !queuedPress_) return;
        const bool current = app_.route() && app_.route() == queuedRoute_ &&
                             queuedGeneration_ == app_.generation();
        const Point down = queuedDown_, move = queuedMove_, up = queuedUp_;
        const uint32_t generation = queuedGeneration_;
        const bool complete = queuedComplete_, moved = queuedMoved_;
        clearQueue();
        if (!current) return;
        app_.dispatch({PointerPhase::Down, down, generation}, true);
        const Action moveAction = moved ? app_.dispatch({PointerPhase::Move, move, generation}, true) : 0;
        const Action action = complete ? app_.dispatch({PointerPhase::Up, up, generation}, true) : 0;
        if (complete) apply(action ? action : moveAction);
        else if (moveAction) apply(moveAction);
    }

    void frameComplete(uint32_t nowMs) {
        app_.endFrame();
        if (heldScroll_) {
            const Action action = heldScroll_;
            heldScroll_ = 0;
            const uint32_t routeBefore = app_.route(), generationBefore = app_.generation();
            apply(action);
            // A committed drag may advance the same page's generation while a
            // second drag is already queued. Rebase only that moved gesture on
            // the unchanged viewport; queued taps stay stale.
            if (app_.liveScroll(action) && queuedMoved_ && app_.route() &&
                app_.route() == routeBefore && queuedRoute_ == routeBefore &&
                queuedGeneration_ == generationBefore && app_.generation() != generationBefore)
                queuedGeneration_ = app_.generation();
        } else if (headerPending_) {
            headerPending_ = false;
            running_ = begin(chrome(size_).header);
            if (!running_) inputReady_ = false;
        } else {
            inputReady_ = true;
            flushQueue();
            if (!firstFrameDone_) {
                firstFrameDone_ = true;
                settling_ = true;
                settleFrom_ = nowMs;
            }
        }
    }

    Application& app_;
    Size size_;
    Renderer renderer_;
    int rows_;
    uint32_t settleMs_;
    bool running_ = false, inputReady_ = false, headerPending_ = false;
    bool settling_ = false, revealed_ = false, firstFrameDone_ = false;
    bool contactActive_ = false, priorityGesture_ = false, holdFired_ = false, swallow_ = false;
    uint32_t lastStep_ = 0, contactSince_ = 0, lastGeneration_ = 0;
    Point lastPoint_{};
    bool queuedPress_ = false, queuedComplete_ = false, queuedMoved_ = false;
    Point queuedDown_{}, queuedMove_{}, queuedUp_{};
    uint32_t queuedRoute_ = 0, queuedGeneration_ = 0, settleFrom_ = 0;
    Action heldScroll_ = 0, lastApplied_ = 0;
    unsigned appliedCount_ = 0;
};

} // namespace skateboard
