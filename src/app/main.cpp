// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The entry point: closes a console opened only for this program, then runs main_entry().
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/start_box.hpp"
#include "openmoo2/platform/dialogs.hpp"
#include "own_console.hpp"

int main(int argc, char** argv) {
    const bool unseen = openmoo2::app::drop_own_console();
    std::vector<std::string_view> args(argv + 1, argv + argc);
    return openmoo2::app::main_entry(
        args,
        {.show = [](const openmoo2::app::StartBox& box) { openmoo2::platform::show_error_box(box.title, box.text); },
         .output_unseen = unseen});
}
