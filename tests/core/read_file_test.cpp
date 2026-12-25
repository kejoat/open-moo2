// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Whole files (#1061): kind and size are looked at before anything is read.
#include "openmoo2/core/read_file.hpp"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "../held_file.hpp"
#include "../test_tmp.hpp"

#if !defined(_WIN32)
#include <sys/stat.h>
#endif

using namespace openmoo2;
namespace fs = std::filesystem;

TEST_CASE("read file: the whole of it, or why not (#1061)", "[core][files]") {
    const fs::path dir = test::unique_root("read-file");
    fs::create_directories(dir / "folder");
    const fs::path file = dir / "ten.txt";
    std::ofstream(file, std::ios::binary) << "0123\r\n789\n";
    std::ofstream(dir / "empty.txt", std::ios::binary).close();
    using Why = ReadError::Why;

    CHECK(read_file_text(file, 10).value() == "0123\r\n789\n");
    CHECK(read_file_bytes(file, kSmallFile).value().size() == 10);
    CHECK(read_file_text(dir / "empty.txt", 0).value().empty());

    const auto large = read_file_text(file, 9);
    REQUIRE_FALSE(large.has_value());
    CHECK(large.error().why == Why::too_large);
    CHECK(large.error().text() == "it has 10 bytes, at most 9 are read");
    CHECK(read_file_text(dir / "none.txt", 9).error().why == Why::missing);
    CHECK(read_file_text(dir / "none" / "none.txt", 9).error().why == Why::missing);
    CHECK(read_file_bytes(dir / "folder", kSmallFile).error().why == Why::no_file);  // threw on Linux

    CHECK(first_file_bytes(file, 4) == std::vector<std::uint8_t>{'0', '1', '2', '3'});
    CHECK(first_file_bytes(file, 100).size() == 10);
    CHECK(first_file_bytes(dir / "none.txt", 4).empty());
    CHECK(first_file_bytes(dir / "folder", 4).empty());
#if !defined(_WIN32)
    // A named pipe: reading it would wait for a writer for ever.
    REQUIRE(::mkfifo((dir / "pipe").c_str(), 0600) == 0);
    CHECK(read_file_text(dir / "pipe", kSmallFile).error().why == Why::no_file);
    CHECK(first_file_bytes(dir / "pipe", 4).empty());
#endif
}

TEST_CASE("read file: one that another program holds is waited for and never counts as missing (#1113)",
          "[core][files]") {
    using namespace std::chrono_literals;
    using Why = ReadError::Why;
    const fs::path dir = test::unique_root("read-file-held");
    fs::create_directories(dir);
    const fs::path file = dir / "mine.txt";
    std::ofstream(file, std::ios::binary) << "mine";
    const auto since = [](std::chrono::steady_clock::time_point start) {
        return std::chrono::steady_clock::now() - start;
    };
    {
        const test::HeldFile held(file);
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        CHECK(read_file_text(file, 100).error().why == Why::unreadable);
        CHECK(first_file_bytes(file, 4).empty());
        const auto start = std::chrono::steady_clock::now();
        CHECK(read_file_bytes(file, 100, 200ms).error().why == Why::unreadable);
        CHECK(since(start) >= 200ms);
    }
    // The other program lets go while we wait.
    {
        test::HeldFile held(file);
        std::thread other([&held] {
            std::this_thread::sleep_for(200ms);
            held.release();
        });
        const auto read = read_file_text(file, 100, 60s);
        other.join();
        REQUIRE(read.has_value());
        CHECK(*read == "mine");
    }
    // Nobody waits for one that is missing, too large or a folder.
    const auto start = std::chrono::steady_clock::now();
    CHECK(read_file_text(dir / "none.txt", 100, 60s).error().why == Why::missing);
    CHECK(read_file_text(file, 1, 60s).error().why == Why::too_large);
    CHECK(read_file_text(dir, 100, 60s).error().why == Why::no_file);
    CHECK(read_file_text(file, 100, 60s).has_value());
    CHECK(since(start) < 30s);
}
