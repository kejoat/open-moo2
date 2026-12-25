// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The log of a test as a file, for tests that look at whole lines: log::recent_lines() keeps only the first 512 bytes
// of each.
#pragma once
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"

namespace openmoo2::test {

// Every line of every level goes to this new file from now on.
inline void log_to(const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::remove(file, ec);
    log::Config config;
    config.levels = "trace";
    config.read_env = false;  // the developer's OPENMOO2_LOG must not change test results
    config.file = file;
    config.max_file_bytes = std::size_t{256} * 1024 * 1024;  // one file, however much it is
    REQUIRE(log::init(config));
}

// Ends the log and returns the lines of the file.
inline std::vector<std::string> end_log(const std::filesystem::path& file) {
    log::shutdown();
    std::ifstream in(file, std::ios::binary);
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) {
        if (line.ends_with('\r')) {
            line.pop_back();
        }
        lines.push_back(std::move(line));
    }
    return lines;
}

}  // namespace openmoo2::test
