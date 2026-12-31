// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Names of the player's data inside finished texts, with those of a mod in their place (#2503, Remake only). Only for
// the screen, and only once for a text: a mod may let two things swap their names. Works on the bytes of the game's
// texts and on UTF-8.
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace openmoo2 {

// Letters of a word: ASCII, digits, the signs in whose place the German fonts keep the umlauts, everything above ASCII.
[[nodiscard]] constexpr bool is_word_letter(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u >= 0x80 ||
           std::string_view{"[]{}|#$"}.find(c) != std::string_view::npos;
}

// How names are compared, everywhere and for things and given names alike (docs/design/message-log.md "Names in a
// line"): without the blanks at their ends, which some names of the data have, and without the marks where a long word
// may be parted. Another sign at an end belongs to the name.
[[nodiscard]] std::string name_key(std::string_view name);

// How many bytes at the start of `rest` are one of the given names in `keep` as a whole word, the longest one; 0 =
// none. A given name may begin with any sign.
[[nodiscard]] std::size_t given_bytes(std::string_view rest, std::span<const std::string> keep);

class OwnWords {
public:
    struct Word {
        std::string name{};    // as the data have it
        std::string shown{};   // the same = it keeps it
        bool literal = false;  // a mod can explicitly choose the same spelling as a German form
    };
    OwnWords() = default;
    // Every name of the data, also of things that keep theirs: a longer name is never taken for a shorter one in it. A
    // name of several things that are not all called the same now stays as it is, for a text does not say which it
    // means.
    explicit OwnWords(std::vector<Word> words);

    [[nodiscard]] bool empty() const noexcept { return !changes_; }
    // The names in it as whole words. One of `keep` (given names: rulers, ships, ...) stays; where a thing and a given
    // name begin at one place, the longer one is meant, of two equal ones the given one.
    // With natural German names, only the original words between replacements can change their form.
    [[nodiscard]] std::string in_text(std::string_view text, std::span<const std::string> keep = {},
                                      bool natural = false) const;

private:
    std::vector<Word> words_{};  // each name once
    // Places in it by the first byte (256, or none without words), the longest name first. Not in the object itself:
    // that were 8 KiB in a debug build, ui::Assets has four of these, and a thread of Windows has 1 MiB of stack
    // (#2149).
    std::vector<std::vector<std::size_t>> first_{};
    bool changes_ = false;
};

}  // namespace openmoo2
