// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The game's loop beside the window (#2408). A picture that needs long, a screen that loads or a turn that is worked
// out must not hold up the monitor: one that follows the program changes its brightness a little with every late
// picture, and that is seen as flicker. So the loop runs on a thread of its own, and the window's thread, the only one
// that may talk to the window and draw, shows the last finished picture at an even pace.
//
// The two meet in three places only:
//   call()       the loop asks the window's thread to do something and waits for it;
//   hand_over()  the loop puts its finished picture into the one place both know. The place belongs to the loop while
//   it
//                is empty and to the window's thread while it is full, so no picture is ever half old and half new;
//   ask_loop()   the window's thread needs something done by the loop (the system ends the session).
// Without SDL, so tests run it without a window.
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>

namespace openmoo2::platform {

class SideLoop {
public:
    using Clock = std::chrono::steady_clock;
    using Work = std::function<void()>;

    // What the window's thread does between the calls. It must not throw through call(); what show() throws ends the
    // showing and comes out of the loop's next hand_over(), as if the loop had drawn itself.
    struct Window {
        // Before every round: events come in, and what the loop may read without a call is noted.
        Work look;
        // Until when a round waits for a new picture before it shows the last one again.
        std::function<Clock::time_point()> due;
        // Shows a picture. `full`: a new one lies in the place. True = it has been taken, the place is free again;
        // false = it is not finished with it and wants to be called again.
        std::function<bool(bool full)> show;
    };

    SideLoop() = default;
    SideLoop(const SideLoop&) = delete;
    SideLoop& operator=(const SideLoop&) = delete;
    SideLoop(SideLoop&&) = delete;
    SideLoop& operator=(SideLoop&&) = delete;
    ~SideLoop() = default;

    // Runs `loop` beside the calling thread, which is the window's from now on, until it ends. What it throws is thrown
    // here. False = there was no thread for it, and nothing has run.
    [[nodiscard]] bool run(const Work& loop, const Window& window);

    // Whether the calling thread has to ask: a loop runs, and this is not the window's thread.
    [[nodiscard]] bool aside() const;

    // --- for the loop's side ---
    // Runs `work` on the window's thread and waits. What it throws is thrown here. `answers`: ask_loop() may come in
    // while it waits, so everything the loop works on has to be whole. On the window's own thread it simply runs.
    void call(const Work& work, bool answers = false);
    // Waits until the place is empty, lets `fill` write the picture and marks it as full.
    void hand_over(const Work& fill);
    // Nothing new to show: waits until another picture has gone to the screen.
    void await_picture();

    // --- for the window's side ---
    // Has `work` done by the loop's thread at its next call that answers, and waits. Calls are served meanwhile.
    void ask_loop(const Work& work);

private:
    struct Call {
        const Work* work = nullptr;
        bool done = false;
        std::exception_ptr thrown{};
    };
    using Lock = std::unique_lock<std::mutex>;

    void serve_calls(Lock& lock);
    void answer(Lock& lock);
    void rounds(const Window& window);

    mutable std::mutex mutex_;
    std::condition_variable to_window_;
    std::condition_variable to_loop_;
    std::thread::id window_thread_{};
    bool running_ = false;
    bool ended_ = false;  // the loop
    bool full_ = false;   // the place
    std::uint64_t shown_ = 0;
    std::deque<Call*> calls_;
    Call* asked_ = nullptr;
    std::exception_ptr failed_{};  // what show() has thrown
};

}  // namespace openmoo2::platform
