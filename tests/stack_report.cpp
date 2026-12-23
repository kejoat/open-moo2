// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Windows: with OPENMOO2_STACK_REPORT=1 the test program prints, for every test case that pushed the main thread's
// stack deeper, how much of the thread's stack the program had used at its deepest point so far (issue #232: the rule
// tables returned by value ate the 1 MiB stack of a debug build). Silent without the variable.
#ifdef _WIN32
#include <windows.h>

#include <catch2/catch_test_case_info.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>
#include <cstdio>

#include "stack_depth.hpp"

namespace {

// Catch listener that prints after a test case how deep the stack has grown.
class StackReport : public Catch::EventListenerBase {
public:
    using EventListenerBase::EventListenerBase;

    void testCaseEnded(const Catch::TestCaseStats& stats) override {
        if (GetEnvironmentVariableA("OPENMOO2_STACK_REPORT", nullptr, 0) == 0) {
            return;
        }
        std::size_t reserved = 0;
        const std::size_t used = openmoo2::test::stack_used(&reserved);
        if (used >= last_ + 32U * 1024U) {
            std::fprintf(stderr, "stack: %zu KiB of %zu KiB used after '%s' (+%zu KiB)\n", used / 1024, reserved / 1024,
                         stats.testInfo->name.c_str(), (used - last_) / 1024);
        }
        last_ = used;
    }

private:
    std::size_t last_ = 0;
};

}  // namespace

CATCH_REGISTER_LISTENER(StackReport)
#endif
