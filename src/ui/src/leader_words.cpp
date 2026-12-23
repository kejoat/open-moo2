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
std::string words(std::uint8_t skill, const SkillHolder& holder, std::int32_t value, Language language) {
    const bool de = language == Language::german;
    const bool improved = skill % 2 != 0;
    const std::int32_t level = std::clamp(holder.level, 0, 5);
    switch (static_cast<Pair>(skill / 2)) {
        case spy_hunt:
            if (!improved) {  // only the improved skill hunts; the plain one is asked for in the mind control rule
                return de ? "Telepathen können dort keine Kolonie übernehmen"
                          : "telepaths cannot take over a colony there";
            }
            return de ? std::format("je Runde {}% Aussicht, einen Spion zu fassen", value)
                      : std::format("{}% chance a turn to catch a spy", value);
        case commando:
            if (holder.kind == 0) {
                const std::int32_t landing = improved ? (level * 15 + 16) / 2 : (level + 1) * 5;
                return de ? std::format("gelandete Truppen +{}, beim Entern +{}", landing, value)
                          : std::format("landing troops +{}, boarding +{}", landing, value);
            }
            return de ? std::format("Bodentruppen +{} bei der Verteidigung", value)
                      : std::format("ground troops +{} in defence", value);
        case diplomacy:
            return de ? std::format("andere Reiche stimmen eher zu (+{})", value)
                      : std::format("other empires agree more easily (+{})", value);
        case engineer:
            return de ? std::format("repariert im Kampf je Runde {}% an jedem Schiff der Flotte", value)
                      : std::format("repairs {}% of every ship of the fleet each combat turn", value);
        case environment:
            return de ? std::format("{}% weniger Verschmutzung", value) : std::format("{}% less pollution", value);
        case famous:
            return de ? std::format("neue Anführer kosten {} {} weniger und kommen öfter", value, holder.unit)
                      : std::format("new leaders cost {} {} less and come more often", value, holder.unit);
        case farming:
            return de ? std::format("{}% mehr Nahrung", value) : std::format("{}% more food", value);
        case fighters:
            return de ? std::format("Jäger der Flotte: Angriff und Abwehr +{}", value)
                      : std::format("fighters of the fleet: attack and defence +{}", value);
        case finance:
            return de ? std::format("{}% mehr Steuern", value) : std::format("{}% more taxes", value);
        case lore:
            return de ? std::format("zeigt die ganze Galaxis; Strahlwaffen der Flotte +{} gegen Monster", value)
                      : std::format("shows the whole galaxy; beams of the fleet +{} against monsters", value);
        case helm:
            return de ? std::format("Flotte: Abwehr +{} gegen Strahlen, +{} gegen Raketen", value, value / 2)
                      : std::format("fleet: defence +{} against beams, +{} against missiles", value, value / 2);
        case instructor:
            return de ? std::format("jedes Schiff gewinnt je Runde {} Erfahrung mehr", value)
                      : std::format("every ship gains {} more experience a turn", value);
        case industry:
            return de ? std::format("{}% mehr Industrie", value) : std::format("{}% more industry", value);
        case growth:
            return de ? std::format("Bevölkerung wächst um {}% schneller", value)
                      : std::format("population grows {}% faster", value);
        case wealth:
            return de ? std::format("bringt je Runde {} {} und kostet keinen Unterhalt", improved ? 15 : 10,
                                    holder.unit)
                      : std::format("brings {} {} every turn and costs no upkeep", improved ? 15 : 10, holder.unit);
        case navigation: {
            const std::int32_t speed = improved ? level / 3 + 1 : level / 4 + 1;
            return de ? std::format("Flotte fliegt {} Parsec je Runde weiter", speed)
                      : std::format("the fleet flies {} parsec{} a turn farther", speed, speed == 1 ? "" : "s");
        }
        case command:
            return de ? std::format("{} Kommandopunkte mehr", value) : std::format("{} more command points", value);
        case ordnance:
            return de ? std::format("Raketen, Torpedos und Bomben der Flotte: {}% mehr Schaden", value)
                      : std::format("missiles, torpedoes, bombs of the fleet: {}% more damage", value);
        case research_points:
            return de ? std::format("{} Forschungspunkte je Runde", value)
                      : std::format("{} research points every turn", value);
        case science:
            return de ? std::format("{}% mehr Forschung", value) : std::format("{}% more research", value);
        case security:
            return de ? std::format("Verteidiger +{}, wenn Schiffe geentert werden", value)
                      : std::format("defenders +{} when ships are boarded", value);
        case morale: {
            const std::int32_t percent = (improved ? (level * 3 + 4) / 2 : level + 1) * 5;
            return de ? std::format("{}% mehr Moral", percent) : std::format("{}% more morale", percent);
        }
        case spies:
            return de ? std::format("eigene Spione +{}", value) : std::format("our own spies +{}", value);
        case spy_defence: {
            const std::int32_t defence = level * (improved ? 3 : 2);
            if (defence == 0) {
                return de ? "Abwehr von Spionen, erst ab der nächsten Stufe"
                          : "defence against spies, from the next level on";
            }
            return de ? std::format("Abwehr fremder Spione +{}", defence)
                      : std::format("defence against spies +{}", defence);
        }
        case trade:
            return de ? std::format("Handelsverträge bringen {}% mehr", value)
                      : std::format("trade treaties bring {}% more", value);
        case unknown:  // no rule that uses it was found (docs/re/leaders.md)
            return de ? "keine Wirkung im Spiel bekannt" : "no effect in the game is known";
        case weapons:
            return de ? std::format("Flotte: Strahlwaffen treffen besser (+{})", value)
                      : std::format("fleet: beam weapons hit better (+{})", value);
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
            return skill % 2 == 0;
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
    const std::string text = render::utf8_to_font_text(words(skill, holder, value, language));
    if (!skill_needs_post(rules, skill)) {
        return text;
    }
    if (holder.at_post) {
        return holder.kind == 1 && !holder.star.empty() ? std::string{holder.star} + ": " + text : text;
    }
    const bool de = language == Language::german;
    const char* condition =
        holder.kind == 0 ? (de ? "Auf einem Schiff: " : "On a ship: ") : (de ? "Bei einer Kolonie: " : "At a colony: ");
    return condition + text;
}

std::vector<std::string> card_lines(const render::FontSet& fonts, const render::TextStyle& style, std::string_view text,
                                    std::int32_t width) {
    std::vector<std::string> lines;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find(' '), text.size());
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
