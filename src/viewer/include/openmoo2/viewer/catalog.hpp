// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The imported data folder as the viewer sees it: a flat folder of *.LBX files (ADR 0001 import layout). Archives are
// read on demand and kept in a small cache; nothing is ever written. Names are matched case-insensitively.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/lbx.hpp"
#include "openmoo2/formats/palette_entry.hpp"

namespace openmoo2::viewer {

struct ArchiveInfo {
    std::string name{};  // upper-case file name, e.g. "MAINMENU.LBX"
    std::uintmax_t size = 0;
    std::filesystem::path path{};  // the real file
};

// An archive with its file name (for messages and the status line).
struct OpenArchive {
    std::string name{};
    formats::LbxFile file{};
};
using ArchiveHandle = std::shared_ptr<const OpenArchive>;

class Catalog {
public:
    // Scans `dir` for *.LBX files (sorted by name). A folder that cannot be read gives an empty list and error().
    explicit Catalog(std::filesystem::path dir);

    [[nodiscard]] const std::filesystem::path& dir() const noexcept { return dir_; }
    [[nodiscard]] const std::vector<ArchiveInfo>& archives() const noexcept { return archives_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    [[nodiscard]] std::optional<std::size_t> find(std::string_view name) const;
    // Up to `max` archive names that look like `name` (same prefix or a small edit distance on the part before
    // ".LBX"), best first; empty if nothing is close.
    [[nodiscard]] std::vector<std::string> similar_names(std::string_view name, std::size_t max) const;

    // Reads (or takes from the cache) one archive; the message names the file and the problem. Video LBX files give
    // an OpenArchive whose file.kind is video.
    [[nodiscard]] Expected<ArchiveHandle, std::string> open(std::string_view name);

    // One word for the list: "245 entries", "video" or "not an archive" (reads only the first bytes; cached).
    [[nodiscard]] std::string summary(std::size_t index);

    // Palette n of the font archive (entry n + 1 of FONTS.LBX, docs/re/formats/lbx-palettes.md).
    [[nodiscard]] Expected<formats::PaletteEntry, std::string> font_palette(std::size_t n);
    // Number of palettes in FONTS.LBX (0 if the archive is missing).
    [[nodiscard]] std::size_t font_palette_count();
    // Font file of FONTS.LBX (entry 0).
    [[nodiscard]] Expected<formats::FontFile, std::string> fonts(std::string_view archive = "FONTS.LBX");

private:
    std::filesystem::path dir_;
    std::vector<ArchiveInfo> archives_;
    std::string error_;
    std::list<ArchiveHandle> cache_;  // most recently used first
    std::vector<std::string> summaries_;
};

[[nodiscard]] std::string upper_ascii(std::string_view text);
// "1 entry", "2 entries": the count with the matching noun form.
[[nodiscard]] std::string counted(std::size_t n, std::string_view singular, std::string_view plural);
// "; did you mean A, B or C?" for a message, empty for no names.
[[nodiscard]] std::string did_you_mean(const std::vector<std::string>& names);

}  // namespace openmoo2::viewer
