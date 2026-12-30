// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once

#include <string>
#include <string_view>

namespace openmoo2 {

// Version of this build, set from the CMake project version. Until 1.0: 0, our count of builds, a further fix within
// one of them (docs/building.md "Version number", #2642).
struct Version {
    int major;
    int minor;
    int patch;
};

[[nodiscard]] Version version() noexcept;

// "OpenMOO2 1.0.0" style string for logs, crash reports and --version.
[[nodiscard]] std::string_view version_string() noexcept;

// The number of this build (#943): ten digits made of its sources, rule tables and libraries (cmake/BuildNumber.cmake).
// Two builds of the same sources have the same one on every system, builds between two releases have different ones.
[[nodiscard]] std::string_view build_number() noexcept;
// "1.0.0 build 3f2a91c04d": which program it was, exactly. Saves hold the version alone.
[[nodiscard]] std::string full_version();

}  // namespace openmoo2
