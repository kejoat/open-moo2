// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Names of the player's data inside finished texts, with those of a mod in their place (#2503, Remake only). Only for
// the screen, and only once for a text: a mod may let two things swap their names. Works on the bytes of the game's
// texts and on UTF-8.
#include <array>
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

class OwnWords {
public:
    struct Word {
        std::string name{};   // as the data have it
        std::string shown{};  // the same = it keeps it
    };
    OwnWords() = default;
    // Every name of the data, also of things that keep theirs: a longer name is never taken for a shorter one in it. A
    // name of several things that are not all called the same now stays as it is, for a text does not say which it
    // means.
    explicit OwnWords(std::vector<Word> words);

    [[nodiscard]] bool empty() const noexcept { return !changes_; }
    // The names in it as whole words. A stretch that is equal to one of `keep` (names the players typed) stays.
    [[nodiscard]] std::string in_text(std::string_view text, std::span<const std::string> keep = {}) const;

private:
    std::vector<Word> words_{};                          // each name once
    std::array<std::vector<std::size_t>, 256> first_{};  // places in it by the first byte, the longest name first
    bool changes_ = false;
};

}  // namespace openmoo2
