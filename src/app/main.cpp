// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "own_console.hpp"

int main(int argc, char** argv) {
    openmoo2::app::drop_own_console();
    std::vector<std::string_view> args(argv + 1, argv + argc);
    return openmoo2::app::main_entry(args);
}
