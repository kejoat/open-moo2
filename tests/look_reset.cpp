// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every run-through of a test case starts with the look of a fresh program: the switches of the accessibility settings
// and the language of the letters are one object for the whole process, and a test that runs the program (app::run)
// with "Calm pictures" or German data would else leave them switched on for the tests after it. The same with the
// player's file that was refused and that nobody has told of yet: the next test that runs the main loop's round would
// show it (#2735). The tests run in another order each time, so such a leftover is seen now and then only.
#include <catch2/catch_test_case_info.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>
#include <cstdint>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/app/own_sounds.hpp"
#include "openmoo2/core/access_settings.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/ui/access.hpp"

namespace {

// Catch listener that sets all this back before each run-through (one for every section and generated value).
class LookReset : public Catch::EventListenerBase {
public:
    using EventListenerBase::EventListenerBase;

    void testCasePartialStarting(const Catch::TestCaseInfo& /*info*/, std::uint64_t /*part*/) override {
        openmoo2::ui::set_access_look(openmoo2::AccessSettings{}, openmoo2::Language::english);
        openmoo2::app::begin_start();  // what the box of a failed start and the counters of the main loop go by
        static_cast<void>(openmoo2::app::take_refused_picture());
        static_cast<void>(openmoo2::app::take_refused_sound());
    }
};

}  // namespace

CATCH_REGISTER_LISTENER(LookReset)
