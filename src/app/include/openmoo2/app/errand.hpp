// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Work that may stand still for a long time, such as reading a folder of a network drive that is gone (#1800): it runs
// in a thread of its own, and nobody has to wait for it. Who gives an errand up lets it run out behind him; it finds
// that out at its next step and changes nothing any more.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>

#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::app {

namespace detail {
// Counts the threads that run, for wait_for_errands.
void errand_begins() noexcept;
void errand_ends() noexcept;
}  // namespace detail

// At the end of the program: waits until every errand has run out, at most `most`. False = one still stands somewhere.
bool wait_for_errands(std::chrono::milliseconds most) noexcept;

template <class Result>
class Errand {
public:
    // What the thread and the one who waits share.
    class Room {
    public:
        // Whether nobody waits any more: asked by the work before every step that takes time.
        [[nodiscard]] bool dropped() const noexcept { return dropped_; }
        // Changes the result; every call counts as a step the other side sees.
        template <class Change>
        void change(Change change) {
            const std::scoped_lock lock(mutex_);
            change(result_);
            ++steps_;
        }

    private:
        friend class Errand;
        void finish() {
            {
                const std::scoped_lock lock(mutex_);
                done_ = true;
                ++steps_;
            }
            over_.notify_all();
        }
        std::mutex mutex_{};
        std::condition_variable over_{};
        Result result_{};
        std::uint32_t steps_ = 0;
        bool done_ = false;
        std::atomic<bool> dropped_{false};
    };

    Errand() = default;  // nothing to do: done
    // `work` gets the Room. It must hold everything it needs itself: it may outlive whoever began it.
    template <class Work>
    explicit Errand(Work work) : room_(std::make_shared<Room>()) {
        auto run = [room = room_, work = std::move(work)] {
            try {
                work(*room);
            } catch (const std::exception& e) {
                OPENMOO2_LOG_WARN("app", "work beside the picture ended: {}", e.what());
            }
            room->finish();
        };
        detail::errand_begins();
        try {
            std::thread([run]() mutable {
                const crash::ThreadCover cover;
                crash::test_crash_here("errand");
                {  // what the work holds goes before it counts as over
                    const auto mine = std::move(run);
                    mine();
                }
                detail::errand_ends();
            }).detach();
        } catch (const std::system_error& e) {  // the system has no thread left: then it is done here
            OPENMOO2_LOG_WARN("app", "no thread for work beside the picture: {}", e.what());
            detail::errand_ends();
            run();
        }
    }
    Errand(const Errand&) = delete;
    Errand& operator=(const Errand&) = delete;
    Errand(Errand&&) noexcept = default;
    Errand& operator=(Errand&& other) noexcept {
        drop();
        room_ = std::move(other.room_);
        return *this;
    }
    ~Errand() { drop(); }

    // Until it is done, at most `most`; true = it is.
    bool wait_for(std::chrono::milliseconds most) const {
        if (!room_) {
            return true;
        }
        std::unique_lock lock(room_->mutex_);
        return room_->over_.wait_for(lock, most, [this] { return room_->done_; });
    }
    void wait() const {
        if (room_) {
            std::unique_lock lock(room_->mutex_);
            room_->over_.wait(lock, [this] { return room_->done_; });
        }
    }
    // Another number each time something has changed.
    [[nodiscard]] std::uint32_t steps() const {
        if (!room_) {
            return 0;
        }
        const std::scoped_lock lock(room_->mutex_);
        return room_->steps_;
    }
    // Looks at the result so far: look(const Result&, bool done).
    template <class Look>
    void look(Look look) const {
        if (room_) {
            const std::scoped_lock lock(room_->mutex_);
            look(std::as_const(room_->result_), room_->done_);
        }
    }

private:
    void drop() noexcept {
        if (room_) {
            room_->dropped_ = true;
        }
    }
    std::shared_ptr<Room> room_{};
};

}  // namespace openmoo2::app
