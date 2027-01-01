// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// One whole version of a campaign in one file (docs/design/campaign-editor-steps.md section 3.4, #2840): the state of
// the last saving, and every older or other version that is kept. It is a campaign as one file (.omcampaign) with a
// readme.txt that says what it is and holds the hash of each file, so it is there whole or it is not used. Any files
// can be in it, also those the game would refuse: it is somebody's work all the same.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/safe_file.hpp"

namespace openmoo2::editor {

enum class VersionKind : std::uint8_t {
    saved,    // the state: what was saved last
    day,      // as a day of work found the campaign
    outside,  // one of two versions that was not chosen
};

using Hashes = std::map<std::string, std::string, std::less<>>;  // name of a file and its SHA-256
[[nodiscard]] Hashes hashes_of(const campaign::PackageFiles& files);

struct KeptVersion {
    campaign::PackageFiles files{};
    VersionKind kind = VersionKind::saved;
    std::string time{};     // Moment::text()
    std::string program{};  // the version that wrote it
    // Of a state: false = the files of the folder are being replaced; `before` = what lay there until then.
    bool done = true;
    Hashes before{};
};

enum class Unread : std::uint8_t {
    missing,
    held,     // it is there and cannot be read just now
    newer,    // a newer program has written it
    damaged,  // it was read, and is not what was written
};
[[nodiscard]] Expected<KeptVersion, Unread> read_version(const std::filesystem::path& file);
// Whole or not at all, in one step. Without `ready` it is a new file, and FileProblem::held means that somebody has its
// name; else it replaces the one that is there (core/replace_file_when).
[[nodiscard]] std::optional<FileProblem> write_version(const std::filesystem::path& file, const KeptVersion& version,
                                                       const std::function<bool()>& ready = {});

// For tests only: as long as one lives, `step` is called before everything the editor does on the disk while it saves.
// It throws where the program is to be stopped.
class BeforeEachStep {
public:
    explicit BeforeEachStep(std::function<void()> step);
    ~BeforeEachStep();
    BeforeEachStep(const BeforeEachStep&) = delete;
    BeforeEachStep& operator=(const BeforeEachStep&) = delete;
    BeforeEachStep(BeforeEachStep&&) = delete;
    BeforeEachStep& operator=(BeforeEachStep&&) = delete;
    static void now();

private:
    std::function<void()> step_;
};

}  // namespace openmoo2::editor
