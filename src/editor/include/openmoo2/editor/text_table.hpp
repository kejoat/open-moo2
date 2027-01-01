// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The texts of a campaign with two languages side by side (#2515), and the same as a table in a file for whoever
// translates outside of the program. The file comes back from a stranger: it is checked as a whole before anything is
// changed, it can only give words to texts the campaign has, and a line that is not taken is told with its number.
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/editor/chart.hpp"
#include "openmoo2/editor/document.hpp"
#include "openmoo2/editor/storage.hpp"

namespace openmoo2::editor {

// ---- the texts ----

struct TextRow {
    std::string key{};      // its name in the files of the languages
    Path named{};           // where campaign.json names it; empty = nowhere, only a script may show it
    std::string station{};  // "" = of the campaign or of a scene
    std::string title{};    // of that station, else its id
    Words where{};          // "page 2", "answer 1", "goal" ...
    std::string words{};    // in the main language
    std::string other{};    // in the other one
    bool there = false;     // it has a version in the other language
    bool star = false;      // it is the name of a star somewhere, perhaps beside something else
    bool optional = false;  // the player misses nothing without it: the second text of a guide's page
};
// The same words for the place in campaign.json that names a text.
[[nodiscard]] Words where_words(const Path& named);
struct TextTable {
    std::string campaign{};       // its id
    std::string main{}, other{};  // languages; `other` "" = there is only one
    // The campaign's own first, then the stations in the order of the way, and at the end what only a script may show.
    std::vector<TextRow> rows{};
    [[nodiscard]] std::size_t missing() const noexcept;
};
// `other`: a language of the campaign, "" or one it does not have = its second one.
[[nodiscard]] TextTable read_text_table(const Document& document, const Chart& chart, std::string_view other = {});
// The names of all texts that table has.
[[nodiscard]] std::set<std::string> keys_of_table(const Document& document);

// The languages of a campaign in words: "German", "Deutsch"; one without a name keeps its letters ("pl").
[[nodiscard]] Words language_name(std::string_view language);
// What the editor offers as a second language: English to a German campaign, German to every other; "" = it is there.
[[nodiscard]] std::string language_to_begin(const Document& document);
// The campaign offers this language, too. Its file is empty at first; the player reads the main language meanwhile.
[[nodiscard]] std::vector<Command> begin_language(const Document& document, std::string_view language);

// How long the words of a text may be, and whether they may have several lines.
struct TextLimit {
    std::size_t letters = 0;
    bool lines = false;
    bool star = false;   // the name of a star: only the letters of the game's fonts
    bool title = false;  // counted in letters, not in bytes
};
// `main`: in the main language a text that two parts share is changed for the one it stands for in the table only.
[[nodiscard]] TextLimit limit_of(const TextRow& row, bool main = false) noexcept;
[[nodiscard]] bool names_a_star(const Document& document, std::string_view key);

// What gives the text these words in a language other than the main one; without words it has no version there. A new
// one stands where the main language has it, so the two files can be read side by side.
[[nodiscard]] std::vector<Command> translate(const Document& document, std::string_view key, std::string_view language,
                                             const std::string& words);

// ---- the file ----

// The bytes of the table as CSV (RFC 4180, UTF-8 with its mark): a line for each text, every cell between quotation
// marks. What a spreadsheet program would take for a formula gets an apostrophe in front, which reading takes off.
[[nodiscard]] std::string table_file(const TextTable& table, char separator, bool german);
inline constexpr std::size_t kMostTableBytes = std::size_t{8} * 1024 * 1024;

// What a file has for a campaign, and what of it was passed over.
struct TableTaken {
    std::vector<Command> commands{};                          // one step ...
    std::set<std::pair<std::string, std::string>> written{};  // ... and the texts it writes: file and name
    std::size_t texts = 0;                                    // so many get other words
    std::size_t same = 0;                                     // so many have them already
    std::size_t older = 0;     // of the first: their words in the main language are others by now
    std::size_t replaced = 0;  // of the first: they had another translation, which may be a newer one
    // So many have another translation and keep it: the table was not written for this campaign, or for other words.
    std::size_t asked = 0;
    struct LeftOut {
        std::uint32_t line = 0;  // in the file
        Words why{};
    };
    std::vector<LeftOut> left_out{};  // the first ones ...
    std::size_t left = 0;             // ... of so many
};
inline constexpr std::size_t kMostLeftOut = 20;
// The main language is never changed by it, and an empty cell leaves the text as it is. `over`: what would be asked is
// written over. The error: why the whole file cannot be taken.
[[nodiscard]] Expected<TableTaken, Words> read_table_file(const Document& document, std::string_view bytes,
                                                          bool over = false);

}  // namespace openmoo2::editor
