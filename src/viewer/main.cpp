// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include <string_view>
#include <vector>

#include "openmoo2/viewer/run.hpp"

int main(int argc, char** argv) {
    std::vector<std::string_view> args(argv + 1, argv + argc);
    return openmoo2::viewer::viewer_main(args);
}
