// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/leader_words.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/render/text.hpp"

namespace openmoo2::ui {
namespace {

// The 27 pairs of the skill table, plain and improved (skill / 2).
enum Pair : std::uint8_t {
    spy_hunt,
    commando,
    diplomacy,
    engineer,
    environment,
    famous,
    farming,
    fighters,
    finance,
    lore,
    helm,
    instructor,
    industry,
    growth,
    wealth,
    navigation,
    command,
    ordnance,
    research_points,
    science,
    security,
    morale,
    spies,
    unknown,
    spy_defence,
    trade,
    weapons,
};

// The sentence with its numbers in both languages, UTF-8.
std::string words(const sim::LeaderRules& rules, std::uint8_t skill, const SkillHolder& holder, std::int32_t value,
                  Language language) {
    const bool de = language == Language::german;
    const bool improved = skill % 2 != 0;
    const std::int32_t level = std::clamp(holder.level, 0, 5);
    switch (static_cast<Pair>(skill / 2)) {
        case spy_hunt:
            if (!improved) {
                // In the original only the improved skill hunts, and the plain one is asked for in the mind control
                // rule; the bug fixes change both (#811, #812).
                const bool guards = !rules.fix_mind_reader_guard;
                if (!rules.words_spy_hunter) {
                    return guards ? (de ? "Telepathen können die Kolonie nicht übernehmen"
                                        : "Telepaths cannot take over the colony")
                                  : (de ? "Im Spiel ist keine Wirkung bekannt" : "No effect in the game is known");
                }
                if (guards) {
                    return de ? std::format("Hält Telepathen fern; {} % je Spielzug für einen Spion", value)
                              : std::format("Keeps telepaths off; {}% a turn to catch a spy", value);
                }
            }
            return de ? std::format("In jedem Spielzug {} % Aussicht, einen Spion zu fassen", value)
                      : std::format("{}% chance each turn to catch a spy", value);
        case commando:
            if (holder.kind == 0) {
                const std::int32_t landing = improved ? (level * 15 + 16) / 2 : (level + 1) * 5;
                return de ? std::format("Landetruppen erhalten +{}, Entertrupps +{}", landing, value)
                          : std::format("Landing troops get +{}, boarding parties +{}", landing, value);
            }
            return de ? std::format("Bodentruppen verteidigen mit +{}", value)
                      : std::format("Ground troops defend with +{}", value);
        case diplomacy:
            return de ? std::format("Andere Reiche stimmen leichter zu (+{})", value)
                      : std::format("Other empires agree more easily (+{})", value);
        case engineer:
            return de ? std::format("Repariert jede Kampfrunde {} % an jedem Schiff der Flotte", value)
                      : std::format("Repairs {}% of each ship of the fleet every combat turn", value);
        case environment:
            return de ? std::format("Die Verschmutzung sinkt um {} %", value)
                      : std::format("Pollution is {}% lower", value);
        case famous:
            return de ? std::format("Neue Anführer kosten {} {} weniger und kommen öfter", value, holder.unit)
                      : std::format("New leaders cost {} {} less and come more often", value, holder.unit);
        case farming:
            return de ? std::format("Bringt {} % mehr Nahrung", value)
                      : std::format("Raises food output by {}%", value);
        case fighters:
            return de ? std::format("Jäger der Flotte erhalten +{} auf Angriff und Abwehr", value)
                      : std::format("Fighters of the fleet attack and defend with +{}", value);
        case finance:
            return de ? std::format("Bringt {} % mehr Steuern", value) : std::format("Raises tax income by {}%", value);
        case lore:
            return de ? std::format("Zeigt die ganze Galaxie; Strahlen treffen Monster besser (+{})", value)
                      : std::format("Shows the whole galaxy; beams hit monsters better (+{})", value);
        case helm:
            return de ? std::format("Die Flotte wird seltener getroffen (+{}, Raketen +{})", value, value / 2)
                      : std::format("The fleet evades beams (+{}) and missiles (+{}) better", value, value / 2);
        case instructor:
            return de ? std::format("Jedes Schiff gewinnt je Spielzug {} Erfahrung mehr", value)
                      : std::format("Every ship gains {} more experience each turn", value);
        case industry:
            return de ? std::format("Die Industrie steigt um {} %", value)
                      : std::format("Raises industry by {}%", value);
        case growth:
            return de ? std::format("Die Bevölkerung wächst {} % schneller", value)
                      : std::format("The population grows {}% faster", value);
        case wealth:
            return de ? std::format("Bringt je Spielzug {} {} und kostet keinen Unterhalt", improved ? 15 : 10,
                                    holder.unit)
                      : std::format("Brings {} {} every turn and costs no upkeep", improved ? 15 : 10, holder.unit);
        case navigation: {
            const std::int32_t speed = improved ? level / 3 + 1 : level / 4 + 1;
            return de ? std::format("Die Flotte fliegt je Spielzug {} Parsec weiter", speed)
                      : std::format("The fleet flies {} parsec{} a turn farther", speed, speed == 1 ? "" : "s");
        }
        case command:
            return de ? std::format("Bringt {} Kommandopunkte mehr", value)
                      : std::format("Adds {} command points", value);
        case ordnance:
            if (rules.words_fighters) {
                return de ? std::format("Die Waffen der Flotte und ihrer Jäger wirken {} % stärker", value)
                          : std::format("The weapons of the fleet and its fighters do {}% more damage", value);
            }
            return de ? std::format("Die Waffen der Schiffe wirken {} % stärker", value)
                      : std::format("The weapons of the ships do {}% more damage", value);
        case research_points:
            return de ? std::format("Bringt je Spielzug {} Forschungspunkte", value)
                      : std::format("Adds {} research points every turn", value);
        case science:
            return de ? std::format("Die Forschung steigt um {} %", value)
                      : std::format("Raises research by {}%", value);
        case security:
            return de ? std::format("Verteidigt geenterte Schiffe mit +{}", value)
                      : std::format("Defends boarded ships with +{}", value);
        case morale: {
            const std::int32_t percent = (improved ? (level * 3 + 4) / 2 : level + 1) * 5;
            return de ? std::format("Die Moral steigt um {} %", percent) : std::format("Morale is {}% higher", percent);
        }
        case spies:
            return de ? std::format("Die eigenen Spione erhalten +{}", value)
                      : std::format("Your spies get +{}", value);
        case spy_defence: {
            const std::int32_t defence = (level + (rules.words_mind_reader_level ? 1 : 0)) * (improved ? 3 : 2);
            if (rules.fix_mind_reader_guard && holder.kind == 1) {
                // The colony where the leader serves is safe (#812); the defence against spies counts from the hire on.
                if (!holder.at_post) {
                    if (defence == 0) {
                        return de ? "Hält bei einer Kolonie Telepathen fern"
                                  : "Keeps telepaths off when posted to a colony";
                    }
                    return de ? std::format("Wehrt Spione ab (+{}), bei einer Kolonie auch Telepathen", defence)
                              : std::format("Defends against spies (+{}), at a colony also against telepaths", defence);
                }
                if (defence == 0) {
                    return de ? "Telepathen können die Kolonie nicht übernehmen"
                              : "Telepaths cannot take over the colony";
                }
                return de ? std::format("Wehrt Spione ab (+{}), hält Telepathen von der Kolonie fern", defence)
                          : std::format("Defends against spies (+{}), keeps telepaths off the colony", defence);
            }
            if (defence == 0) {
                return de ? "Wehrt erst ab der nächsten Stufe Spione ab"
                          : "Defends against spies from the next level on";
            }
            return de ? std::format("Wehrt fremde Spione mit +{} ab", defence)
                      : std::format("Defends against foreign spies with +{}", defence);
        }
        case trade:
            return de ? std::format("Handelsverträge bringen {} % mehr ein", value)
                      : std::format("Trade treaties bring {}% more", value);
        case unknown:  // no rule that uses it was found (docs/re/leaders.md)
            return de ? "Im Spiel ist keine Wirkung bekannt" : "No effect in the game is known";
        case weapons:
            return de ? std::format("Die Strahlwaffen der Flotte treffen besser (+{})", value)
                      : std::format("The beam weapons of the fleet hit better (+{})", value);
    }
    return {};
}

}  // namespace

bool skill_needs_post(const sim::LeaderRules& rules, std::uint8_t skill) noexcept {
    if (skill >= sim::kLeaderSkillCount) {
        return false;
    }
    switch (static_cast<Pair>(skill / 2)) {
        case spy_hunt:
            return skill % 2 == 0 && !rules.fix_mind_reader_guard;
        case commando:
            return true;
        case lore:        // the map shows everything from the hire on
        case instructor:  // the best one of the empire counts, wherever the leader is
        case unknown:
            return false;
        default:
            return rules.skills[skill][0] != 0;
    }
}

std::string skill_words(const sim::LeaderRules& rules, std::uint8_t skill, const SkillHolder& holder,
                        Language language) {
    if (skill >= sim::kLeaderSkillCount) {
        return {};
    }
    // The value as the screen prints it (docs/re/leaders-screen.md "Skill lines").
    const auto& row = rules.skills[skill];
    const std::int32_t divisor = std::max(row[3], 1);
    const std::int32_t value = (holder.level + 1 + divisor - 1) / divisor * row[2] / 10;
    // A whole sentence; what works at the post only says so in a second one (#525).
    std::string text = words(rules, skill, holder, value, language) + ".";
    if (skill_needs_post(rules, skill)) {
        const bool de = language == Language::german;
        if (!holder.at_post) {
            text += holder.kind == 0 ? (de ? " Wirkt erst an Bord." : " Takes effect aboard a ship.")
                                     : (de ? " Wirkt erst bei einer Kolonie." : " Takes effect at a colony.");
        }
    }
    text = render::utf8_to_font_text(text);
    if (skill_needs_post(rules, skill) && holder.at_post && holder.kind == 1 && !holder.star.empty()) {
        return std::string{holder.star} + ": " + text;
    }
    return text;
}

std::vector<std::string> card_lines(const render::FontSet& fonts, const render::TextStyle& style, std::string_view text,
                                    std::int32_t width) {
    std::vector<std::string> lines;
    while (!text.empty()) {
        std::size_t end = std::min(text.find(' '), text.size());
        if (text.substr(end).starts_with(" %")) {  // German writes "40 %": never broken apart
            end = std::min(text.find(' ', end + 1), text.size());
        }
        const std::string word{text.substr(0, end)};
        text.remove_prefix(std::min(end + 1, text.size()));
        if (!lines.empty() && render::text_width(fonts, style, lines.back() + " " + word) <= width) {
            lines.back() += " " + word;
        } else {
            lines.push_back(word);
        }
    }
    return lines;
}

}  // namespace openmoo2::ui
