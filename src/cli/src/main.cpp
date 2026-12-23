// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include <iostream>
#include <string_view>
#include <vector>

#include "openmoo2/cli/tool.hpp"
#include "openmoo2/core/log.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

// The tool writes UTF-8. A Windows console reads its own code page: it is set to UTF-8 while the tool runs and given
// back afterwards (#511). Redirected output is the UTF-8 bytes either way.
class Utf8Console {
public:
#ifdef _WIN32
    Utf8Console() : before_(GetConsoleOutputCP()) {
        if (before_ != 0) {  // 0: there is no console
            SetConsoleOutputCP(CP_UTF8);
        }
    }
    ~Utf8Console() {
        if (before_ != 0) {
            SetConsoleOutputCP(before_);
        }
    }
#else
    Utf8Console() = default;
    ~Utf8Console() = default;
#endif
    Utf8Console(const Utf8Console&) = delete;
    Utf8Console& operator=(const Utf8Console&) = delete;
    Utf8Console(Utf8Console&&) = delete;
    Utf8Console& operator=(Utf8Console&&) = delete;

#ifdef _WIN32
private:
    UINT before_;
#endif
};

}  // namespace

int main(int argc, char** argv) {
    [[maybe_unused]] const Utf8Console console;  // only Windows has something to do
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
