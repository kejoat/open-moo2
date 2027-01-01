// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The encyclopedia's own sentences about the technologies (#2470, S185): facts of the rules that the text of the
// player's data does not say or says wrongly. Each rests on the code or a verified place of docs/re and was checked by
// a second reader. Numbers stand in no sentence, for mods change them; the page shows those of the running rules.
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"

namespace openmoo2::app {

struct OwnSentence {
    std::string_view
        english;  // {n} = the title of technology n's page in the player's data, {mN} = weapon modification N
    std::string_view german;       // the same
    std::string_view untrue_with;  // the rule option that makes it untrue while it is on; empty = none
    bool of_tables =
        false;  // it rests on a value of the rule tables: not said with changed numbers or tables of the player's own
    // The visible part, before the names of technologies and modifications are filled in.
    [[nodiscard]] std::string words(Language language, bool androids, bool torpedoes) const;
};

// All of them, and those of one technology in the order of its page (at most four).
[[nodiscard]] std::span<const OwnSentence> own_sentences() noexcept;
[[nodiscard]] std::vector<const OwnSentence*> own_sentences_of(int app);

// What the running game is like.
struct OwnTextGame {
    std::function<bool(std::string_view option)> option_on{};
    bool changed_numbers = false;
    std::function<std::string(int app)> name{};             // of a technology, in the codes of the fonts
    std::function<std::string(int number)> modification{};  // of the weapons, from 1, the same
    bool androids = false;
    bool torpedoes = false;
};
// The sentences of a technology that are true in this game, one after the other, in the codes of the fonts; empty when
// there is nothing to add. One that names a technology without a name is left out.
[[nodiscard]] std::string own_text(int app, Language language, const OwnTextGame& game);

}  // namespace openmoo2::app
