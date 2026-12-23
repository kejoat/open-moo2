// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
#include <string>

namespace openmoo2 {

// The operating system with its version, the processor type and the number of cores, for the log: "Windows 10.0.26100,
// x64, 16 cores". Nothing that names the computer or the user.
[[nodiscard]] std::string system_info();

}  // namespace openmoo2
