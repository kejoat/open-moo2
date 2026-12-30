// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The files of a campaign: read from a folder of an author or from the one file somebody gives away
// (docs/design/campaign.md section 28), kept together inside a save, and turned into the campaign with its texts.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/package/archive.hpp"

namespace openmoo2::campaign {

inline constexpr std::size_t kMaxPackedSize = std::size_t{4} * 1024 * 1024;  // of all files together, also in a save

// The files a run needs, by their names inside the package ("campaign.json", "text/en.json"), sorted.
struct PackageFiles {
    std::vector<std::pair<std::string, std::string>> files{};
    // Names of files in the folder that look like a part of the campaign and are none ("text/en.json.txt"), for a
    // warning. They are not read, not packed and not in the check number.
    std::vector<std::string> passed_over{};
    // SHA-256 of the one file they came from, as it lies on the disk; empty for a folder and for a save.
    std::string file_sha256{};
    [[nodiscard]] const std::string* find(std::string_view name) const noexcept;
};

// A campaign that can be played.
struct Package {
    Campaign campaign{};
    Texts texts{};
    PackageFiles files{};
    std::string sha256{};  // over the packed files
    std::vector<Problem> warnings{};
};

// One line per problem.
[[nodiscard]] std::string sentences_of(const std::vector<Problem>& problems, bool german = false);

// "text/en.json" for "en"; empty when that is no language.
[[nodiscard]] std::string text_file_name(std::string_view language);
// Whether a link stands there instead of a file or a folder, whatever it leads to.
[[nodiscard]] bool is_link(const std::filesystem::path& path);
// Why read_folder would not take these files (a name, a size, their number), whatever they hold; empty = it does. Who
// writes a campaign asks before, so nothing is written that cannot be opened again.
[[nodiscard]] std::string fault_of_files(const PackageFiles& files, bool german = false);

// Reads campaign.json and text/*.json of a folder; `path` may also name the campaign.json itself. Other files are
// left alone. No link in the folder is followed: campaign.json or the folder of the texts as a link is an error. A
// file another program holds is waited for (kPatience). `german`: the language of the error.
[[nodiscard]] Expected<PackageFiles, std::string> read_folder(const std::filesystem::path& path, bool german = false);
// The same of a folder in which files may be missing, campaign.json too: those that are there.
[[nodiscard]] Expected<PackageFiles, std::string> read_parts(const std::filesystem::path& folder, bool german = false);

// ---- a campaign as one file (#465) ----

// What may be in an archive `.omcampaign`: campaign.json, text/<language>.json, script/main.lua, and a readme and a
// licence for people, which the program does not read.
[[nodiscard]] const package::Format& campaign_format() noexcept;
// Whether the path is that of one file and not of a folder: a file with another name than campaign.json.
[[nodiscard]] bool is_packed(const std::filesystem::path& path);
// The files the game reads out of an archive that was opened with campaign_format(). It is a stranger's: their number
// and size are looked at before one of them is unpacked. Nothing is ever written to the disk.
[[nodiscard]] Expected<PackageFiles, std::string> files_of(const package::Archive& archive, bool german = false);
// A campaign by its path, whether it is a folder, its campaign.json or one file.
[[nodiscard]] Expected<PackageFiles, std::string> read_files(const std::filesystem::path& path, bool german = false);

// As long as one lives, open_package() on this thread does not stop at kMaxProblems but tells everything, up to `most`
// of both kinds together: for comparing two states of a campaign, not for showing.
class EveryProblem {
public:
    static constexpr std::size_t most = 100'000;
    EveryProblem() noexcept;
    ~EveryProblem();
    EveryProblem(const EveryProblem&) = delete;
    EveryProblem& operator=(const EveryProblem&) = delete;
    EveryProblem(EveryProblem&&) = delete;
    EveryProblem& operator=(EveryProblem&&) = delete;
};

// The title the author gave, in `language` or else the campaign's own, also of a campaign that cannot be played
// (#2035); empty when the files do not tell it.
[[nodiscard]] std::string title_of(const PackageFiles& files, std::string_view language);

// Reads and checks the files; the error names every mistake.
[[nodiscard]] Expected<std::shared_ptr<const Package>, std::vector<Problem>> open_package(
    PackageFiles files, FilesFrom from = FilesFrom::author);

// The files as one block of bytes for the save (section CDEF) and back; unpacking checks every length.
[[nodiscard]] std::vector<std::uint8_t> pack_files(const PackageFiles& files);
[[nodiscard]] Expected<PackageFiles, std::string> unpack_files(std::span<const std::uint8_t> bytes);

}  // namespace openmoo2::campaign
