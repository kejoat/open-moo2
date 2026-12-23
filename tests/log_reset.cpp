// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every test case starts with the log as a fresh program has it (#467): the log is one object for the whole process,
// and a test that made the memory of recent lines small (or changed levels) would else hide lines from the tests after
// it.
#include <catch2/catch_test_case_info.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include "openmoo2/core/log.hpp"

namespace {

// Catch listener that sets levels, files and the ring back before a test case.
class LogReset : public Catch::EventListenerBase {
public:
    using EventListenerBase::EventListenerBase;

    void testCaseStarting(const Catch::TestCaseInfo& /*info*/) override {
        openmoo2::log::Config config;
        config.read_env = false;  // OPENMOO2_LOG of the developer must not change test results
        openmoo2::log::init(config);
    }
};

}  // namespace

CATCH_REGISTER_LISTENER(LogReset)
