// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Executes scripts written in Lua 5.5 in a closed room (docs/design/scripting.md).
#include <memory>

#include "openmoo2/scripting/script_host.hpp"

namespace openmoo2::scripting {

[[nodiscard]] std::unique_ptr<ScriptEngine> make_lua_engine();

}  // namespace openmoo2::scripting
