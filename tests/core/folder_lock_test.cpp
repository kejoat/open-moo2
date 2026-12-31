// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// One program at a time in a folder (#1122).
#include "openmoo2/core/folder_lock.hpp"

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <optional>
#include <thread>
#include <vector>

#include "../test_tmp.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using std::chrono::milliseconds;

TEST_CASE("folder lock: one at a time in a folder, whatever way its path is written (#1122)", "[core]") {
    const fs::path dir = test::unique_root("openmoo2-folder-lock");
    const fs::path other = dir / "other";
    fs::create_directories(other);
    std::optional<FolderLock> first(std::in_place, dir);
    REQUIRE(first->held());
    // Another program is a thread here: on Windows a thread may take its own lock again.
    const auto elsewhere = [](const fs::path& folder, milliseconds patience) {
        bool held = false;
        std::thread([&] { held = FolderLock(folder, patience).held(); }).join();
        return held;
    };
    CHECK_FALSE(elsewhere(dir, milliseconds{0}));
    CHECK_FALSE(elsewhere(other / "..", milliseconds{30}));
    CHECK(elsewhere(other, milliseconds{0}));
    // Let go while the other one waits.
    std::atomic<bool> waiting{false};
    bool held = false;
    std::thread waiter([&] {
        waiting = true;
        held = FolderLock(dir, milliseconds{20000}).held();
    });
    while (!waiting) {
        std::this_thread::yield();
    }
    std::this_thread::sleep_for(milliseconds{50});
    first.reset();
    waiter.join();
    CHECK(held);
    CHECK(fs::is_empty(other));
}

TEST_CASE("folder lock: one for everybody at this computer keeps others away, too (#2515)", "[core]") {
    const fs::path dir = test::unique_root("openmoo2-folder-lock-computer");
    fs::create_directories(dir);
    constexpr auto kAll = FolderLock::Reach::computer;
    bool busy = false, held = false;
    {
        const FolderLock first(dir, FolderLock::kWait, kAll);
        REQUIRE(first.held());
        std::thread([&] { busy = FolderLock(dir, milliseconds{0}, kAll).busy(); }).join();
        CHECK(busy);
    }
    std::thread([&] { held = FolderLock(dir, milliseconds{0}, kAll).held(); }).join();
    CHECK(held);
}

TEST_CASE("folder lock: a folder that is not there stops nothing (#1122)", "[core]") {
    const fs::path dir = test::unique_root("openmoo2-folder-lock-none");
    const FolderLock lock(dir / "not" / "there", milliseconds{0});
    CHECK_FALSE(fs::exists(dir / "not"));
}

TEST_CASE("folder lock: it tells a folder that another has from one it cannot lock (#2223)", "[core]") {
    const fs::path dir = test::unique_root("openmoo2-folder-lock-busy");
    fs::create_directories(dir);
    const FolderLock first(dir);
    CHECK_FALSE(first.busy());
    bool busy = false;
    std::thread([&] { busy = FolderLock(dir, milliseconds{0}).busy(); }).join();
    CHECK(busy);
    CHECK_FALSE(FolderLock(dir / "not" / "there", milliseconds{0}).busy());
}

TEST_CASE("folder lock: many at once, never two inside (#1122)", "[core]") {
    const fs::path dir = test::unique_root("openmoo2-folder-lock-many");
    fs::create_directories(dir);
    std::atomic<int> inside{0};
    std::atomic<int> most{0};
    std::atomic<int> times{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 6; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < 40; ++i) {
                const FolderLock lock(dir, milliseconds{60000});
                const int now = ++inside;
                if (now > most.load()) {
                    most = now;
                }
                times += lock.held() ? 1 : 0;
                std::this_thread::yield();
                --inside;
            }
        });
    }
    for (std::thread& t : threads) {
        t.join();
    }
    CHECK(times == 240);
    CHECK(most == 1);
}
