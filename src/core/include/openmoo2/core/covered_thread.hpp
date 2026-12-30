// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The one place that starts threads (#2612): each has the cover for crash reports from its first line on (#2537), so an
// overflow of its stack or an error that nobody catches leaves a full report. scripts/ci/check_layers.py refuses every
// other way to start one; only run_on_stack asks the system itself, for a stack of a stated size, and has the cover,
// too.
#include <future>
#include <thread>
#include <type_traits>
#include <utility>

#include "openmoo2/core/crash.hpp"

namespace openmoo2 {

// A std::thread with the cover. As there, one that is still joinable must not be destroyed.
class CoveredThread {
public:
    CoveredThread() noexcept = default;
    template <class Work>
        requires(!std::is_same_v<std::remove_cvref_t<Work>, CoveredThread>)
    explicit CoveredThread(Work&& work)
        : thread_([work = std::forward<Work>(work)]() mutable {
              const crash::ThreadCover cover;
              work();
          }) {}

    [[nodiscard]] bool joinable() const noexcept { return thread_.joinable(); }
    void join() { thread_.join(); }
    void detach() { thread_.detach(); }

private:
    std::thread thread_{};
};

// std::async on a thread of its own, with the cover: what `work` gives or throws is in the future.
template <class Work>
[[nodiscard]] auto covered_async(Work work) {
    return std::async(std::launch::async, [work = std::move(work)]() mutable {
        const crash::ThreadCover cover;
        return work();
    });
}

}  // namespace openmoo2
