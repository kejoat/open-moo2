// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// German words on the race choice (#1439, Remake). The original's buttons and its two titles are painted, in English in
// every edition. With German data the word is wiped off each button at run time and the people's German name written on
// the metal in our own lettering (lettering.hpp). Nothing of the pictures is stored here; Classic and the other
// languages keep them as they are.
#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/new_game_screens.hpp"

namespace openmoo2::ui {

// What is written, UTF-8. A word that is empty, has a letter without a drawing or is wider than the metal keeps
// its painted picture.
struct RaceWords {
    std::array<std::string, kRaceButtons> buttons{};  // the peoples, then the race of one's own
    std::string last_race{};                          // the button for the custom race used last
    std::string title{};
    std::string picture_title{};
};

// The German words: the peoples as the data's lists name them (with the natural names if they are on), the rest is
// ours.
[[nodiscard]] Expected<RaceWords, std::string> german_race_words(Assets& assets);

// The letters of the buttons at a softness (kLetterSoftness); the hard ones are those from before #1682.
[[nodiscard]] LetterStyle name_letters(std::int32_t softness = kLetterSoftness);

// The width of the letters a word gets on a button (LetterStyle's tiers): ordinary ones where they keep clear of the
// ends of the metal, else the widest that have room. 0 to kNarrowestName look like the painted ones, more are squeezed.
inline constexpr std::size_t kNarrowestName = 2;
[[nodiscard]] std::size_t race_name_tier(std::string_view utf8, std::int32_t softness = kLetterSoftness);

// The metal of each button without its word, from the buttons of the same column: where the lit picture shows another
// colour, there is the word; under it the others show the bare plate, else the nearest bare pixel of the row counts.
// Empty when a picture is missing, the sizes differ or a lit picture shows no word.
[[nodiscard]] std::array<PixelImage, kRaceButtons> bare_race_buttons(const RaceSelectArt& art);

// The same screen with these words.
[[nodiscard]] std::shared_ptr<const RaceSelectArt> with_race_words(std::shared_ptr<const RaceSelectArt> art,
                                                                   const RaceWords& words,
                                                                   std::int32_t softness = kLetterSoftness);

}  // namespace openmoo2::ui
