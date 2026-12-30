// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A thread with a stated stack (run_on_stack.hpp): std::thread knows no size, so the system is asked.
#include "openmoo2/core/run_on_stack.hpp"

#include <cstdint>
#include <exception>
#include <format>
#include <system_error>

#include "openmoo2/core/crash.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// After windows.h.
#include <process.h>
#else
#include <pthread.h>
#endif

namespace openmoo2 {
namespace {

// What the thread gets and what it leaves; stands on the stack of the caller, who waits.
struct Work {
    const std::function<void()>& run;
    std::exception_ptr thrown{};
};

void carry_out(Work& work) noexcept {
    const crash::ThreadCover cover;  // of the game's loop and of a campaign's script
    crash::test_crash_here("stack");
    try {
        work.run();
    } catch (...) {
        work.thrown = std::current_exception();
    }
}

std::string no_thread(int error) {
    return std::format("no thread for it: {}", std::system_category().message(error));
}

}  // namespace

#if defined(_WIN32)

std::string run_on_stack(std::size_t stack, const std::function<void()>& work) {
    Work given{.run = work};
    const auto entry = [](void* argument) -> unsigned {
        carry_out(*static_cast<Work*>(argument));
        return 0;
    };
    const std::uintptr_t made = _beginthreadex(nullptr, static_cast<unsigned>(stack), entry, &given,
                                               STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (made == 0) {
        return no_thread(static_cast<int>(::GetLastError()));
    }
    const HANDLE thread = reinterpret_cast<HANDLE>(made);  // NOLINT(*-reinterpret-cast,*-no-int-to-ptr)
    ::WaitForSingleObject(thread, INFINITE);
    ::CloseHandle(thread);
    if (given.thrown) {
        std::rethrow_exception(given.thrown);
    }
    return {};
}

#else

std::string run_on_stack(std::size_t stack, const std::function<void()>& work) {
    Work given{.run = work};
    pthread_attr_t attributes;
    if (const int error = pthread_attr_init(&attributes); error != 0) {
        return no_thread(error);
    }
    pthread_t thread{};
    int error = pthread_attr_setstacksize(&attributes, stack);
    if (error == 0) {
        error = pthread_create(
            &thread, &attributes,
            [](void* argument) -> void* {
                carry_out(*static_cast<Work*>(argument));
                return nullptr;
            },
            &given);
    }
    pthread_attr_destroy(&attributes);
    if (error != 0) {
        return no_thread(error);
    }
    pthread_join(thread, nullptr);
    if (given.thrown) {
        std::rethrow_exception(given.thrown);
    }
    return {};
}

#endif

}  // namespace openmoo2
