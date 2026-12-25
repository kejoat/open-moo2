// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once

namespace openmoo2::app {

// Windows: openmoo2.exe is a console program (--help, --version and the log in a terminal work as usual), so a start
// from the start menu or by a double click gets a console window of its own next to the game. This closes it; a
// console shared with a shell and redirected output are left alone. Elsewhere it closes nothing (#292). Returns whether
// what the program writes to the standard error can be read by nobody: not in a shell, not in a file, not by another
// program (#1093).
[[nodiscard]] bool drop_own_console();

}  // namespace openmoo2::app
