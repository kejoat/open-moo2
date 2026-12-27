// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The words of the Remake's help for the minefield (minefield_help.hpp).
#include "openmoo2/ui/minefield_help.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/minefield.hpp"

namespace openmoo2::ui {

std::string minefield_help(const sim::CombatRules& rules, const std::array<std::string, 6>& hulls, Language language) {
    const bool german = language == Language::german;
    std::string chances;
    for (std::size_t hull = 0; hull < hulls.size(); ++hull) {
        const int chance = std::clamp<int>(rules.net_chance[hull], 0, 100);  // drawn with rnd(100)
        if (chance > 0) {
            chances += std::format("{}{} {}{}", chances.empty() ? "" : ", ", hulls[hull], chance, german ? " %" : "%");
        }
    }
    const int least = sim::minefield_blows(sim::kMinefieldPlayed.least);
    const int most = sim::minefield_blows(sim::kMinefieldPlayed.most);
    const auto own = [](const std::string& text) { return render::utf8_to_font_text(text); };
    return own(german ? "Minen im ganzen Sternsystem. Sie treffen angreifende Schiffe einmal, vor dem Kampf. Chance je "
                        "Schiff: "
                      : "Mines all over the star system. They strike attacking ships once, before the battle. Chance "
                        "for each ship: ") +
           chances +
           own(german
                   ? std::format(". Ein Treffer macht in einem selbst gespielten Kampf {} bis {} Schaden in Schlägen "
                                 "zu {}, und der Schild schwächt jeden Schlag. In einem automatischen Kampf sind es "
                                 "{} bis {}, und der Schild hilft nicht.",
                                 least, most, sim::kMinefieldBlow, sim::kMinefieldAutomatic.least,
                                 sim::kMinefieldAutomatic.most)
                   : std::format(". A hit in a battle you play does {} to {} damage in blows of {}, and the shield "
                                 "weakens every blow. In an automatic battle it does {} to {}, and the shield does "
                                 "not help.",
                                 least, most, sim::kMinefieldBlow, sim::kMinefieldAutomatic.least,
                                 sim::kMinefieldAutomatic.most));
}

}  // namespace openmoo2::ui
