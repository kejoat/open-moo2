// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Closing the console window Windows opens for a console program started without a shell (#292).
#include "own_console.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <array>
#include <cstdio>
#endif

namespace openmoo2::app {

void drop_own_console() {
#if defined(_WIN32)
    std::array<DWORD, 2> processes{};
    // 1 = nobody but this program is attached: the console was opened for it.
    if (GetConsoleProcessList(processes.data(), static_cast<DWORD>(processes.size())) != 1) {
        return;
    }
    DWORD mode = 0;
    const bool out_on_console = GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode) != 0;
    const bool err_on_console = GetConsoleMode(GetStdHandle(STD_ERROR_HANDLE), &mode) != 0;
    FreeConsole();
    // The streams that went to the closed console write into nothing from now on instead of failing.
    std::FILE* ignored = nullptr;
    if (out_on_console) {
        (void)freopen_s(&ignored, "NUL", "w", stdout);
    }
    if (err_on_console) {
        (void)freopen_s(&ignored, "NUL", "w", stderr);
    }
#endif
}

}  // namespace openmoo2::app
