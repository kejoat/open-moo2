// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Read-only access to the imported data folder for the game (#61): a flat folder of *.LBX files (ADR 0001 import
// layout; an installed game folder works too). Names are matched case-insensitively; archives are read on first use
// and kept, since a screen draws from the same few archives all the time. Never writes into the folder.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/content/data_language.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/lbx.hpp"

namespace openmoo2::content {

// The data folder's archives by name, loaded once.
class DataFiles {
public:
    // Lists `dir`. A folder that cannot be read or holds no archive gives error() (and every lookup fails with it).
    explicit DataFiles(std::filesystem::path dir);

    // The folder, why it cannot be used ("" = it can) and how many archives it lists.
    [[nodiscard]] const std::filesystem::path& dir() const noexcept { return dir_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    [[nodiscard]] std::size_t archive_count() const noexcept { return paths_.size(); }

    // The archive "NAME.LBX" (any letter case). Videos and broken files are errors; the message names the file. A file
    // the system does not let us read (another program holds it) is tried once more after a short pause.
    [[nodiscard]] Expected<std::shared_ptr<const formats::LbxArchive>, std::string> archive(std::string_view name);
    // The file "NAME.LBX" (any letter case) as a path, for files that are not LBX archives in the strict sense (the
    // video clips are Smacker streams with the extension .LBX); nullopt when it is not in the folder.
    [[nodiscard]] std::optional<std::filesystem::path> file_path(std::string_view name) const;
    // The language the texts are shown in (never `automatic`; data_language.hpp has the rule), and why. The answer is
    // found once and stays: files that come or go while the game runs do not change it.
    [[nodiscard]] DataLanguage language() const;
    [[nodiscard]] LanguageReason language_reason() const;
    // The player's choice; before the first text is read. A language the data do not have counts as `automatic`.
    void choose_language(DataLanguage chosen);
    // Those the player can choose among.
    [[nodiscard]] std::vector<DataLanguage> languages() const;
    // Looks for an archive that was missing when the folder was opened; true = it is known now.
    bool look_again(std::string_view name);
    // Bytes of one entry; valid as long as this object lives, or until its archive is let go.
    [[nodiscard]] Expected<std::span<const std::uint8_t>, std::string> entry(std::string_view archive,
                                                                             std::size_t index);
    // Whether an archive is in memory, and letting go of one that is needed only for a moment.
    [[nodiscard]] bool is_open(std::string_view name) const;
    void let_go(std::string_view name);

private:
    [[nodiscard]] const LanguageAnswer& language_answer() const;
    [[nodiscard]] HasFile has_file() const;
    DataLanguage chosen_language_ = DataLanguage::automatic;
    mutable std::optional<LanguageAnswer> language_;
    [[nodiscard]] bool may_wait(const std::string& name);  // whether a second try may pause now
    std::filesystem::path dir_;
    std::string error_;
    std::map<std::string, std::filesystem::path, std::less<>> paths_;  // upper-case name -> file
    std::map<std::string, std::shared_ptr<const formats::LbxArchive>, std::less<>> open_;
    std::map<std::string, std::chrono::steady_clock::time_point, std::less<>> waited_;  // the last pause per archive
};

}  // namespace openmoo2::content
