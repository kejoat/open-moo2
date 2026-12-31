// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Older states of a campaign (docs/design/campaign-editor-steps.md section 3.4, #1498): one folder for each, readable
// like any campaign, in a folder of their own outside of the campaign. A copy is complete when its campaign.json is
// there, which is written last; anything else is passed over.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/editor/document.hpp"

namespace openmoo2::editor {

// The clock of the author's computer.
struct Moment {
    int year = 2000, month = 1, day = 1, hour = 0, minute = 0, second = 0;
    [[nodiscard]] std::string date() const;  // "2026-12-27"
    [[nodiscard]] std::string text() const;  // "2026-12-27 14:30:05"
};
[[nodiscard]] Moment now();

enum class CopyKind : std::uint8_t {
    day,      // the campaign as a day of work found it; also before a newer program changes it for the first time
    pack,     // before it is packed
    outside,  // what another program had written, or what was here when that was taken
    named,    // the author asked for it; never taken away
};

struct Copy {
    std::filesystem::path folder{};
    CopyKind kind = CopyKind::day;
    std::string name{};     // of a named one
    std::string time{};     // Moment::text()
    std::string program{};  // the version that made it
};

inline constexpr std::size_t kMostCopies = 10;  // without the named ones; the oldest go

class Copies {
public:
    // The folder of all copies of one campaign; made when the first copy is.
    explicit Copies(std::filesystem::path folder) : folder_(std::move(folder)) {}

    [[nodiscard]] const std::filesystem::path& folder() const noexcept { return folder_; }
    // Keeps the files. The error says why not; then nothing may be written over them. For `day` one that is there from
    // the same day and program is enough.
    [[nodiscard]] Expected<std::filesystem::path, Words> keep(const campaign::PackageFiles& files, CopyKind kind,
                                                              const Moment& when, std::string_view name = {});
    // The complete copies, the newest first.
    [[nodiscard]] std::vector<Copy> list() const;
    [[nodiscard]] static Expected<campaign::PackageFiles, Words> read(const Copy& copy);

    // ---- a writing of several files that a stop could cut in two (storage.cpp) ----
    struct Unfinished {
        campaign::PackageFiles after{};               // what is being written
        std::map<std::string, std::string> before{};  // SHA-256 of each file that was there
        std::string mark{};                           // whoever made the note knows it again by this
        // Read back: all its files are there as they were written. Else it must never be finished: one that is missing
        // would be taken for one that is to go.
        bool whole = true;
    };
    [[nodiscard]] Words begin(const Unfinished& writing, const Moment& when);  // why not, empty = noted
    void finished();
    [[nodiscard]] std::optional<Unfinished> unfinished() const;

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

// For tests only: as long as one lives, `step` is called before everything that copies.cpp and storage.cpp do on the
// disk. It throws where the program is to be stopped.
class BeforeEachStep {
public:
    explicit BeforeEachStep(std::function<void()> step);
    ~BeforeEachStep();
    BeforeEachStep(const BeforeEachStep&) = delete;
    BeforeEachStep& operator=(const BeforeEachStep&) = delete;
    BeforeEachStep(BeforeEachStep&&) = delete;
    BeforeEachStep& operator=(BeforeEachStep&&) = delete;
    static void now();  // called by the two

private:
    std::function<void()> step_;
};

}  // namespace openmoo2::editor
