// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The folders the system keeps for the player's own things.
#include <string>

namespace openmoo2::platform {

// The player's folder for pictures, UTF-8; empty when the system names none.
[[nodiscard]] std::string user_pictures_folder();

}  // namespace openmoo2::platform
