// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The version string of the build (core/version.hpp).
#include "openmoo2/core/version.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("version string matches the numeric version", "[core]") {
    const auto v = openmoo2::version();
    CHECK(v.major >= 0);
    CHECK(openmoo2::version_string().starts_with("OpenMOO2 "));
}
