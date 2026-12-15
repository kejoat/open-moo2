// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once

#include <string_view>

namespace openmoo2 {

// Version of this build (semantic versioning, ADR 0013), set from the CMake project version.
struct Version {
    int major;
    int minor;
    int patch;
};

[[nodiscard]] Version version() noexcept;

// "OpenMOO2 1.0.0" style string for logs, crash reports and --version.
[[nodiscard]] std::string_view version_string() noexcept;

}  // namespace openmoo2
