// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every run-through of a test case starts with the look of a fresh program: the switches of the accessibility settings
// and the language of the letters are one object for the whole process, and a test that runs the program (app::run)
// with "Calm pictures" or German data would else leave them switched on for the tests after it.
#include <catch2/catch_test_case_info.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>
#include <cstdint>

#include "openmoo2/core/access_settings.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/ui/access.hpp"

namespace {

// Catch listener that sets the look back before each run-through (one for every section and generated value).
class LookReset : public Catch::EventListenerBase {
public:
    using EventListenerBase::EventListenerBase;

    void testCasePartialStarting(const Catch::TestCaseInfo& /*info*/, std::uint64_t /*part*/) override {
        openmoo2::ui::set_access_look(openmoo2::AccessSettings{}, openmoo2::Language::english);
    }
};

}  // namespace

CATCH_REGISTER_LISTENER(LookReset)
