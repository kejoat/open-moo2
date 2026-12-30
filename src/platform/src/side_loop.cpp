// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/side_loop.hpp"

#include <SDL3/SDL_thread.h>

#include <string>
#include <system_error>
#include <utility>

#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/run_on_stack.hpp"

namespace openmoo2::platform {
namespace {

// As much as the main thread has on Linux; on Windows that has 1 MB.
constexpr std::size_t kLoopStack = std::size_t{8} * 1024 * 1024;

std::exception_ptr carry_out(const SideLoop::Work& work) noexcept {
    try {
        work();
        return {};
    } catch (...) {
        return std::current_exception();
    }
}

}  // namespace

bool SideLoop::aside() const {
    const std::scoped_lock lock(mutex_);
    return running_ && std::this_thread::get_id() != window_thread_;
}

// What waits is done, one after the other, without the lock.
void SideLoop::serve_calls(Lock& lock) {
    while (!calls_.empty()) {
        Call* const call = calls_.front();
        calls_.pop_front();
        lock.unlock();
        std::exception_ptr thrown = carry_out(*call->work);
        lock.lock();
        call->thrown = std::move(thrown);
        call->done = true;
        to_loop_.notify_all();
    }
}

// The loop's thread does what the window's asks for.
void SideLoop::answer(Lock& lock) {
    if (!asked_) {
        return;
    }
    const std::shared_ptr<Asked> asked = std::exchange(asked_, nullptr);
    urgent_ = false;
    asked->begun = true;
    lock.unlock();
    std::exception_ptr thrown = carry_out(asked->work);
    lock.lock();
    asked->thrown = std::move(thrown);
    asked->done = true;
    to_window_.notify_all();
}

void SideLoop::call(const Work& work, bool answers) {
    if (!aside()) {
        work();
        return;
    }
    Call mine{.work = &work};
    Lock lock(mutex_);
    calls_.push_back(&mine);
    to_window_.notify_all();
    for (;;) {
        to_loop_.wait(lock, [&] { return mine.done || (asked_ && (answers || urgent_)); });
        if (mine.done) {
            break;
        }
        answer(lock);
    }
    if (mine.thrown) {
        std::rethrow_exception(mine.thrown);
    }
}

void SideLoop::hand_over(const Work& fill) {
    {
        Lock lock(mutex_);
        for (;;) {
            to_loop_.wait(lock, [&] { return (!full_ && !read_now_) || failed_ != nullptr || asked_; });
            answer(lock);
            if (failed_ != nullptr) {
                std::rethrow_exception(failed_);
            }
            if (!full_ && !read_now_) {
                break;
            }
        }
        filled_now_ = true;
    }
    const std::exception_ptr thrown = carry_out(fill);  // the window's thread does not touch the place meanwhile
    {
        const std::scoped_lock lock(mutex_);
        filled_now_ = false;
        full_ = thrown == nullptr;
        to_window_.notify_all();
    }
    if (thrown) {
        std::rethrow_exception(thrown);
    }
}

bool SideLoop::read_again(const Work& read) {
    {
        const std::scoped_lock lock(mutex_);
        if (filled_now_) {
            return false;
        }
        read_now_ = true;
    }
    const std::exception_ptr thrown = carry_out(read);
    {
        const std::scoped_lock lock(mutex_);
        read_now_ = false;
        to_loop_.notify_all();
    }
    if (thrown) {
        std::rethrow_exception(thrown);
    }
    return true;
}

void SideLoop::await_picture() {
    Lock lock(mutex_);
    const std::uint64_t before = shown_;
    while (shown_ == before && failed_ == nullptr) {
        to_loop_.wait(lock, [&] { return shown_ != before || failed_ != nullptr || asked_; });
        answer(lock);
    }
    if (failed_ != nullptr) {
        std::rethrow_exception(failed_);
    }
}

bool SideLoop::ask_loop(Work work, std::chrono::milliseconds patience, std::chrono::milliseconds most) {
    const auto mine = std::make_shared<Asked>();
    mine->work = std::move(work);
    const Clock::time_point start = Clock::now();
    Lock lock(mutex_);
    if (!running_ || ended_) {
        lock.unlock();
        mine->work();
        return true;
    }
    asked_ = mine;
    urgent_ = false;
    to_loop_.notify_all();
    const auto wake = [&] { return mine->done || ended_ || !calls_.empty(); };
    while (!mine->done && !ended_) {
        if (mine->begun) {  // it works on it: that is waited for in any case
            to_window_.wait(lock, wake);
        } else if (!to_window_.wait_until(lock, start + (urgent_ ? most : patience), wake) && !mine->begun) {
            if (urgent_) {
                OPENMOO2_LOG_WARN("platform", "the game's loop does not answer for {} ms", most.count());
                return false;
            }
            urgent_ = true;
            to_loop_.notify_all();
        }
        serve_calls(lock);
    }
    if (!mine->done) {  // the loop has ended before it saw it: nobody else works on anything now
        asked_ = nullptr;
        lock.unlock();
        mine->work();
        return true;
    }
    if (mine->thrown) {
        std::rethrow_exception(mine->thrown);
    }
    return true;
}

// The window's thread, until the loop has ended.
void SideLoop::rounds(const Window& window) {
    for (;;) {
        window.look();
        const Clock::time_point until = window.due();
        bool full = false;
        {
            Lock lock(mutex_);
            for (;;) {
                serve_calls(lock);
                if (ended_) {
                    return;
                }
                if (full_ && failed_ == nullptr) {
                    break;
                }
                // After a failure nothing is shown any more: only calls are served until the loop has ended.
                const auto wake = [&] { return !calls_.empty() || ended_ || (full_ && failed_ == nullptr); };
                if (failed_ != nullptr) {
                    to_window_.wait(lock, wake);
                } else if (!to_window_.wait_until(lock, until, wake)) {
                    break;
                }
            }
            full = full_;
        }
        bool taken = false;
        std::exception_ptr failed;
        try {
            taken = window.show(full);
        } catch (...) {
            failed = std::current_exception();
        }
        const std::scoped_lock lock(mutex_);
        failed_ = failed;
        if (full && taken) {  // one that has come meanwhile was not looked at yet
            full_ = false;
        }
        ++shown_;
        to_loop_.notify_all();
    }
}

bool SideLoop::run(const Work& loop, const Window& window) {
    std::exception_ptr thrown;
    std::string why;
    {
        const std::scoped_lock lock(mutex_);
        window_thread_ = std::this_thread::get_id();
        running_ = true;
        ended_ = full_ = filled_now_ = urgent_ = false;
        asked_ = nullptr;
        failed_ = nullptr;
    }
    std::thread thread;
    try {
        thread = std::thread([&] {
            try {
                why = run_on_stack(kLoopStack, [&] {
                    const crash::ThreadCover cover;
                    // SDL keeps something for each thread that calls it, and only gives back what its own threads had.
                    struct GivesBack {
                        ~GivesBack() { SDL_CleanupTLS(); }
                    } const gives_back;
                    loop();
                });
            } catch (...) {
                thrown = std::current_exception();
            }
            const std::scoped_lock lock(mutex_);
            ended_ = true;
            to_window_.notify_all();
        });
    } catch (const std::system_error& e) {
        why = e.what();
        const std::scoped_lock lock(mutex_);
        running_ = false;
        OPENMOO2_LOG_WARN("platform", "no thread for the game's loop, it shows its pictures itself: {}", why);
        return false;
    }
    std::exception_ptr window_thrown = carry_out([&] { rounds(window); });
    if (window_thrown) {  // look() or due(): the loop must still come to its end
        Lock lock(mutex_);
        failed_ = window_thrown;
        to_loop_.notify_all();
        while (!ended_) {
            to_window_.wait(lock, [&] { return ended_ || !calls_.empty(); });
            serve_calls(lock);
        }
    }
    thread.join();
    std::shared_ptr<Asked> late;  // asked for, but the loop never came by: done now, nobody else works on anything
    {
        const std::scoped_lock lock(mutex_);
        late = std::exchange(asked_, nullptr);
    }
    if (late) {
        static_cast<void>(carry_out(late->work));
    }
    {
        const std::scoped_lock lock(mutex_);
        running_ = false;
        full_ = false;
    }
    if (thrown) {
        std::rethrow_exception(thrown);
    }
    if (window_thrown) {
        std::rethrow_exception(window_thrown);
    }
    if (!why.empty()) {
        OPENMOO2_LOG_WARN("platform", "{}: the game's loop shows its pictures itself", why);
        return false;
    }
    return true;
}

}  // namespace openmoo2::platform
