// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Long paths (#2094). Every file of the player is opened, listed, written and copied through the standard library, so
// the one place that decides how long a path may be is the program's manifest (packaging/windows/utf8.manifest,
// longPathAware). Windows follows it only when long paths are also switched on in Windows itself; here the program
// finds out whether they are, so a message can say what is wrong instead of "not there".
#include <cstddef>
#include <filesystem>
#include <system_error>

namespace openmoo2 {

// Without long paths Windows refuses a folder from about this many letters, a file from about 260.
inline constexpr std::size_t kShortFolderPath = 248;
inline constexpr std::size_t kShortFilePath = 260;

// Whether this program may use longer paths. Always true elsewhere than on Windows.
[[nodiscard]] bool long_paths_usable() noexcept;

// Whether a path that could not be used was refused for its length. `limit`: one of the two above; `error`: what the
// system said.
[[nodiscard]] bool path_too_long(const std::filesystem::path& path, std::size_t limit,
                                 const std::error_code& error = {}) noexcept;

// For tests only: as long as one lives, long_paths_usable() answers false.
class LongPathsAssumedOff {
public:
    LongPathsAssumedOff() noexcept;
    ~LongPathsAssumedOff();
    LongPathsAssumedOff(const LongPathsAssumedOff&) = delete;
    LongPathsAssumedOff& operator=(const LongPathsAssumedOff&) = delete;
    LongPathsAssumedOff(LongPathsAssumedOff&&) = delete;
    LongPathsAssumedOff& operator=(LongPathsAssumedOff&&) = delete;
};

}  // namespace openmoo2
