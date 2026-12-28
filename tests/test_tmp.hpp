// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Per-process scratch roots for tests. catch_discover_tests runs every test case as its own process and ctest runs
// them in parallel, so fixed folder names collide; the process id makes each root unique, and it is removed at exit.
#pragma once

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace openmoo2::test {

namespace detail {
// The scratch roots made by this process.
inline std::vector<std::filesystem::path>& roots() {
    static std::vector<std::filesystem::path> r;
    return r;
}
// Removes them; runs at exit.
inline void remove_roots() {
    std::error_code ec;
    for (const auto& r : roots()) {
        std::filesystem::remove_all(r, ec);
    }
}
}  // namespace detail

// `<base>-<pid>` below `parent` (default: the system temp dir); removed when the process exits.
inline std::filesystem::path unique_root(const std::string& base, const std::filesystem::path& parent = {}) {
#ifdef _WIN32
    const long pid = _getpid();
#else
    const long pid = static_cast<long>(getpid());
#endif
    static std::mutex mutex;
    const std::scoped_lock lock(mutex);
    std::error_code ec;
    const std::filesystem::path base_dir = parent.empty() ? std::filesystem::temp_directory_path(ec) : parent;
    const std::filesystem::path root = base_dir / (base + "-" + std::to_string(pid));
    auto& r = detail::roots();
    if (r.empty()) {
        std::atexit(detail::remove_roots);
    }
    if (std::find(r.begin(), r.end(), root) == r.end()) {
        // Windows reuses process ids: a killed run may have left its folder behind.
        std::filesystem::remove_all(root, ec);
        r.push_back(root);
    }
    return root;
}

// Gives a file or folder of a test another name. A virus scanner or the indexer may hold what was just written for a
// moment, and Windows refuses the new name then (#1938): tried again for ten seconds.
inline bool try_rename_when_free(const std::filesystem::path& from, const std::filesystem::path& to) noexcept {
    std::error_code ec;
    for (int n = 0; n < 1000; ++n) {
        std::filesystem::rename(from, to, ec);
        if (!ec) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}
// The same, and the error is thrown when the name cannot be given.
inline void rename_when_free(const std::filesystem::path& from, const std::filesystem::path& to) {
    if (!try_rename_when_free(from, to)) {
        std::filesystem::rename(from, to);
    }
}

}  // namespace openmoo2::test
