// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The versions of a campaign that are kept beside its folder (docs/design/campaign-editor-steps.md section 3.4, #1498,
// #2840): each one file (kept_version.hpp), in a folder of their own outside of the campaign. The folders that programs
// before 0.169 have made there stay as they are.
#include <cstddef>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/editor/document.hpp"
#include "openmoo2/editor/kept_version.hpp"

namespace openmoo2::editor {

// The clock of the author's computer.
struct Moment {
    int year = 2000, month = 1, day = 1, hour = 0, minute = 0, second = 0;
    [[nodiscard]] std::string date() const;  // "2026-12-27"
    [[nodiscard]] std::string text() const;  // "2026-12-27 14:30:05"
};
[[nodiscard]] Moment now();
// When the newest of these files of the folder was written, as Moment::text(); empty = nobody can tell.
[[nodiscard]] std::string newest_time(const std::filesystem::path& folder, const campaign::PackageFiles& files);

inline constexpr std::size_t kMostCopies = 10;  // of days; the oldest go. A version that was not chosen always stays.

class Copies {
public:
    // The folder of one campaign; made when the first file is.
    explicit Copies(std::filesystem::path folder) : folder_(std::move(folder)) {}

    [[nodiscard]] const std::filesystem::path& folder() const noexcept { return folder_; }
    // The file with the state of the last saving.
    [[nodiscard]] std::filesystem::path state() const { return folder_ / "saved.omcampaign"; }
    // Keeps the files as `day` or `outside`, and reads them again; where they lie. The error says why not: then nothing
    // may be written over them. Of a day and a program one copy is enough, and one of the same files that is there.
    [[nodiscard]] Expected<std::filesystem::path, Words> keep(const campaign::PackageFiles& files, VersionKind kind,
                                                              const Moment& when);
    // The files that may be copies, the last name first: of one day, the newest. Not the state.
    [[nodiscard]] std::vector<std::filesystem::path> files() const;

private:
    std::filesystem::path folder_{};
};

// What differs between two states, in numbers for a list.
struct Difference {
    std::size_t stations = 0;  // new, gone or changed
    std::size_t texts = 0;     // the same, over all languages
    bool other = false;        // anything else in campaign.json, or the script
};
[[nodiscard]] Difference difference(const campaign::PackageFiles& a, const campaign::PackageFiles& b);

// Whether a folder lies in another one or is the same.
[[nodiscard]] bool is_inside(const std::filesystem::path& folder, const std::filesystem::path& of);

}  // namespace openmoo2::editor
