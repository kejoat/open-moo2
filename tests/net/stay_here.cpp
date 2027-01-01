// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A lock for every test program that has the line of network play in it (#2595): before the first test it says how far
// a line may go, whatever a test, or the code it runs, asks for. Without a variable nothing opens at all, so no test
// run on somebody's computer can bring up the question of the firewall. OPENMOO2_LINE_TESTS: 127.0.0.1 alone (ctest
// sets it on Linux and on servers). OPENMOO2_NETWORK_TESTS: the network, too, on GitHub's machines only
// (tests/CMakeLists.txt).
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>
#include <optional>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/net/address.hpp"
#include "openmoo2/net/library_line.hpp"

namespace {

using openmoo2::content::environment_variable;
using openmoo2::net::Reach;

class StayHere final : public Catch::EventListenerBase {
public:
    using Catch::EventListenerBase::EventListenerBase;
    void testRunStarting(const Catch::TestRunInfo& /*run*/) override {
        openmoo2::net::LineLibrary::limit(
            !environment_variable("OPENMOO2_NETWORK_TESTS").empty() ? std::optional{Reach::others}
            : !environment_variable("OPENMOO2_LINE_TESTS").empty()  ? std::optional{Reach::here}
                                                                    : std::nullopt);
    }
};

}  // namespace

CATCH_REGISTER_LISTENER(StayHere)
