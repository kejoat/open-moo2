// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The nebulae are not in a save, so whoever makes a turn state from one and counts a trip has to fill them in first.
// The app forgot it at one place after the other (#1432, #1433, #2261): now every test case of the app fails that
// counts a trip without them, also in a galaxy that has none.
#include <catch2/catch_test_case_info.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include "openmoo2/sim/movement.hpp"

namespace {

void trip_without_nebulae() {
    FAIL_CHECK("a trip is counted on a state made from a save, and nobody has called fill_nebulae()");
}

// Catch listener that sets the check for the test cases of the app; the others may work on a bare save.
class MissingNebulae : public Catch::EventListenerBase {
public:
    using EventListenerBase::EventListenerBase;

    void testCaseStarting(const Catch::TestCaseInfo& info) override {
        bool app = false;
        for (const auto& tag : info.tags) {
            app = app || tag == Catch::Tag("app");
        }
        openmoo2::sim::on_missing_nebulae(app ? &trip_without_nebulae : nullptr);
    }
};

}  // namespace

CATCH_REGISTER_LISTENER(MissingNebulae)
