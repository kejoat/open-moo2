// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The file with the names of the playthroughs (playthrough_names.hpp): a line for each, "<mark> <name>", UTF-8.
#include "openmoo2/app/playthrough_names.hpp"

#include <algorithm>
#include <format>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/utf8.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;
namespace {

constexpr std::string_view kHead =
    "# OpenMOO2: the names of your playthroughs on the page Load. Without this file they have the names of the "
    "rulers.\n";
constexpr std::size_t kMarkLetters = 16;

using Line = std::pair<std::string, std::string>;  // mark, name

// The lines of the file in their order. What is no line of ours is left out; `strange`: there was something like that.
std::vector<Line> lines_of(std::string_view text, bool& strange) {
    std::vector<Line> out;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        if (line.ends_with('\r')) {
            line.remove_suffix(1);
        }
        if (line.empty() || line.starts_with('#')) {
            continue;
        }
        const std::string_view mark = line.substr(0, kMarkLetters);
        const bool good = line.size() > kMarkLetters + 1 && line[kMarkLetters] == ' ' &&
                          mark.find_first_not_of("0123456789abcdef") == std::string_view::npos;
        if (good) {
            out.emplace_back(mark, line.substr(kMarkLetters + 1));
        }
        strange = strange || !good;
    }
    return out;
}

// One line, no sign that would break it, and not longer than a name may be.
std::string plain_name(std::string_view name) {
    std::string out;
    std::size_t letters = 0;
    for (const char c : name) {
        const auto byte = static_cast<unsigned char>(c);
        const bool begins = (byte & 0xC0) != 0x80;  // not one of the further bytes of a letter
        if (begins && ++letters > kNameLetters) {
            break;
        }
        out += byte < ' ' || byte == 0x7F ? ' ' : c;
    }
    const std::size_t from = out.find_first_not_of(' ');
    return from == std::string::npos ? std::string{} : out.substr(from, out.find_last_not_of(' ') - from + 1);
}

}  // namespace

PlaythroughNames read_playthrough_names(const fs::path& dir) {
    PlaythroughNames out;
    if (dir.empty()) {
        return out;
    }
    const auto text = read_file_text(dir / kNamesFile, kSmallFile);
    if (!text) {
        if (text.error().why != ReadError::Why::missing) {
            OPENMOO2_LOG_WARN("app", "the names of the playthroughs are not known now: {}: {}",
                              log::path_str(dir / kNamesFile), text.error().text());
        }
        return out;
    }
    bool strange = false;
    for (auto& [mark, name] : lines_of(*text, strange)) {
        if (std::string plain = plain_name(name); !plain.empty()) {  // blanks alone are no name
            out[std::move(mark)] = std::move(plain);
        }
    }
    return out;
}

std::optional<FileProblem> name_playthrough(const fs::path& dir, const GameIdentity& game, std::string_view name) {
    const fs::path file = dir / kNamesFile;
    const FolderLock lock(dir);  // no other program changes the file between reading and writing
    if (lock.busy()) {
        return FileProblem::held;
    }
    const auto before = read_file_text(file, kSmallFile, kPatience);
    if (!before && before.error().why != ReadError::Why::missing) {
        return before.error().why == ReadError::Why::too_large ? FileProblem::write : FileProblem::held;
    }
    bool strange = false;
    std::vector<Line> lines = before ? lines_of(*before, strange) : std::vector<Line>{};
    const std::string mark = game_mark(game);
    std::erase_if(lines, [&mark](const Line& line) { return line.first == mark; });
    if (std::string plain = plain_name(name); !plain.empty()) {
        lines.emplace_back(mark, std::move(plain));
    }
    if (lines.size() > kMostNamedGames) {
        lines.erase(lines.begin(), lines.end() - static_cast<std::ptrdiff_t>(kMostNamedGames));
    }
    std::string text{kHead};
    for (const auto& [of, is] : lines) {
        text += std::format("{} {}\n", of, is);
    }
    // A file somebody has filled with something else is not written over without a copy (docs/design/held-files.md).
    const auto problem = replace_known_file(file, before && !strange ? std::optional{bytes_of(*before)} : std::nullopt,
                                            bytes_of(text), kPatience);
    if (problem) {
        OPENMOO2_LOG_ERROR("app", "the name of playthrough {} is not written: {}", mark,
                           file_problem_text(*problem, text.size()));
    } else {
        OPENMOO2_LOG_INFO("app", "playthrough {} has {} now, {} names in the file", mark,
                          name.empty() ? "the name of its ruler" : "a name of its own", lines.size());
    }
    return problem;
}

}  // namespace openmoo2::app
