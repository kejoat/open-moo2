// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include <iostream>
#include <string_view>
#include <vector>

#include "openmoo2/cli/tool.hpp"
#include "openmoo2/core/log.hpp"

int main(int argc, char** argv) {
    // Logging only on request (OPENMOO2_LOG): stdout is for results, stderr for diagnostics.
    openmoo2::log::Config log_config;
    log_config.default_levels = "warn";
    log_config.console = true;
    openmoo2::log::init(log_config);
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    const openmoo2::cli::Tool tool;
    const int code = tool.run(args, std::cout, std::cerr);
    openmoo2::log::shutdown();
    return code;
}
