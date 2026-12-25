// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sentences the game writes for goals and failures without a text of the author, in English and German (texts.hpp).
#include <format>
#include <string>
#include <utility>

#include "openmoo2/campaign/texts.hpp"

namespace openmoo2::campaign {
namespace {

using sim::ConditionKind;

// Writes the sentences of one map in one language.
class Sentences {
public:
    Sentences(const Texts& texts, const TextContext& c) : texts_(texts), c_(c), de_(c.language == "de") {}

    std::string condition(const Condition& c) const {
        const bool own = c_.map == nullptr || empire_number(*c_.map, c.who) == 0;
        const std::string who = own ? std::string{} : empire(c.who);
        const std::int64_t n = c.amount.at(c_.level);
        const bool one = n == 1;
        switch (c.kind) {
            case ConditionKind::all:
                return joined(c, pick(" and ", " und "));
            case ConditionKind::any:
                return joined(c, pick(" or ", " oder "));
            case ConditionKind::negation:
                return pick("Not: ", "Nicht: ") + joined(c, " ");
            case ConditionKind::turn_reached: {
                const std::string date = stardate_text(n, c_.date_separator);
                return pick(std::format("Last until stardate {}", date),
                            std::format("Bis Sternzeit {} durchhalten", date));
            }
            case ConditionKind::owns_star:
                return own ? pick(std::format("Hold the system {}", place(c)),
                                  std::format("Das System {} halten", place(c)))
                           : pick(std::format("{}: holds the system {}", who, place(c)),
                                  std::format("{}: hält das System {}", who, place(c)));
            case ConditionKind::owns_systems:
                return own ? pick(std::format("Hold {} star system{}", n, one ? "" : "s"),
                                  std::format("{} Sternsystem{} halten", n, one ? "" : "e"))
                           : pick(std::format("{}: holds {} star system{}", who, n, one ? "" : "s"),
                                  std::format("{}: hält {} Sternsystem{}", who, n, one ? "" : "e"));
            case ConditionKind::colonies:
                return own ? pick(std::format("Have {} colon{}", n, one ? "y" : "ies"),
                                  std::format("{} Kolonie{} besitzen", n, one ? "" : "n"))
                           : pick(std::format("{}: has {} colon{}", who, n, one ? "y" : "ies"),
                                  std::format("{}: besitzt {} Kolonie{}", who, n, one ? "" : "n"));
            case ConditionKind::population:
                return named(who, std::format("Reach a population of {}", n),
                             std::format("Eine Bevölkerung von {} erreichen", n));
            case ConditionKind::building: {
                const std::string what = data(names().building, c.number);
                const std::string times = one ? std::string{} : std::format("{} x ", n);
                const std::string at_en = c.place.empty() ? "" : std::format(" in the system {}", place(c));
                const std::string at_de = c.place.empty() ? "" : std::format(" im System {}", place(c));
                return named(who, std::format("Build {}{}{}", times, what, at_en),
                             std::format("{}{}{} bauen", times, what, at_de));
            }
            case ConditionKind::treasury:
                return named(who, std::format("Save {} {}", n, c_.money_unit),
                             std::format("{} {} ansparen", n, c_.money_unit));
            case ConditionKind::income:
                return named(who, std::format("Earn {} {} per turn", n, c_.money_unit),
                             std::format("{} {} je Spielzug einnehmen", n, c_.money_unit));
            case ConditionKind::technology: {
                const std::string what = data(names().technology, c.number);
                return named(who, std::format("Know the technology {}", what),
                             std::format("Die Technologie {} besitzen", what));
            }
            case ConditionKind::ships_at:
                return named(who,
                             std::format("Bring {}{} to the system {}", one ? "a ship" : std::format("{} ships", n),
                                         hull(c), place(c)),
                             std::format("{}{} ins System {} bringen",
                                         one ? "Ein Schiff" : std::format("{} Schiffe", n), hull(c), place(c)));
            case ConditionKind::leader: {
                const std::string what = data(names().leader, c.number);
                return named(who, std::format("Have the leader {} in service", what),
                             std::format("Den Anführer {} im Dienst haben", what));
            }
            case ConditionKind::contact:
                return named(who, std::format("Meet the empire {}", empire(c.whom)),
                             std::format("Dem Reich {} begegnen", empire(c.whom)));
            case ConditionKind::treaty:
                return named(who, std::format("{} with {}", treaty(c.treaty), empire(c.whom)),
                             std::format("{} mit {}", treaty(c.treaty), empire(c.whom)));
            case ConditionKind::war:
                return named(who, std::format("Be at war with {}", empire(c.whom)),
                             std::format("Krieg mit {} führen", empire(c.whom)));
            case ConditionKind::eliminated:
                return own ? pick("Your empire is destroyed", "Dein Reich ist vernichtet")
                           : pick(std::format("Destroy the empire {}", who),
                                  std::format("Das Reich {} vernichten", who));
            case ConditionKind::explored:
                return named(who, std::format("Explore the system {}", place(c)),
                             std::format("Das System {} erkunden", place(c)));
            case ConditionKind::won_council:
                return named(who, "Win the vote of the galactic council", "Die Wahl im galaktischen Rat gewinnen");
            case ConditionKind::beat_guardian:
                return named(who, "Defeat the guardian of the forbidden system",
                             "Den Wächter des verbotenen Systems besiegen");
            case ConditionKind::beat_invaders:
                return named(who, "Take the home of the invaders", "Die Heimat der Invasoren erobern");
            case ConditionKind::group_alive:
            case ConditionKind::group_lost:
            case ConditionKind::group_at:
                return group(c);
            case ConditionKind::flag:
            case ConditionKind::counter:
            case ConditionKind::goal:
            case ConditionKind::difficulty:
                break;
        }
        // States of the story itself: only the author can put them into words.
        return pick("A condition of the story", "Eine Bedingung der Geschichte");
    }

    // " , 5 turns in a row", or nothing.
    std::string held(const Number& turns) const {
        const std::int64_t n = turns.at(c_.level);
        return n > 1 ? pick(std::format(", {} turns in a row", n), std::format(", {} Spielzüge hintereinander", n))
                     : std::string{};
    }
    std::string until(const Number& turn) const {
        const std::int64_t n = turn.at(c_.level);
        const std::string date = stardate_text(n, c_.date_separator);
        return n > 0 ? pick(std::format(", by stardate {}", date), std::format(", bis Sternzeit {}", date))
                     : std::string{};
    }

private:
    // A ship group by whose it is and, when it is held, where it lies.
    std::string group(const Condition& c) const {
        const Effect* made = c_.map != nullptr ? group_maker(*c_.map, c.ref) : nullptr;
        const bool own = made == nullptr || empire_number(*c_.map, made->who) == 0;
        const std::string who = own ? std::string{} : empire(made->who);
        const std::string at = own || !made->hold ? std::string{} : place_name(texts_, made->place, c_);
        const std::string where_en = at.empty() ? at : std::format(" in the system {}", at);
        const std::string where_de = at.empty() ? at : std::format(" im System {}", at);
        const std::int64_t n = c.amount.at(c_.level);
        if (c.kind == ConditionKind::group_lost) {
            return own ? pick("The ships entrusted to you are lost", "Die dir anvertrauten Schiffe sind verloren")
                       : pick(std::format("Destroy the ships of {}{}", who, where_en),
                              std::format("Die Schiffe von {}{} zerstören", who, where_de));
        }
        const std::string goal_en = c.kind == ConditionKind::group_at ? std::format(" to the system {}", place(c)) : "";
        const std::string goal_de = c.kind == ConditionKind::group_at ? std::format(" ins System {}", place(c)) : "";
        if (c.kind == ConditionKind::group_at) {
            return own ? pick(std::format("Bring the ships entrusted to you{} ({})", goal_en, n),
                              std::format("Die dir anvertrauten Schiffe{} bringen ({})", goal_de, n))
                       : pick(std::format("{}: brings ships{} ({})", who, goal_en, n),
                              std::format("{}: bringt Schiffe{} ({})", who, goal_de, n));
        }
        return own ? pick(std::format("Keep the ships entrusted to you safe ({})", n),
                          std::format("Die dir anvertrauten Schiffe erhalten ({})", n))
                   : pick(std::format("{}: still has ships{} ({})", who, where_en, n),
                          std::format("{}: hat noch Schiffe{} ({})", who, where_de, n));
    }
    std::string pick(std::string en, std::string de) const { return de_ ? de : en; }
    // The sentence, with the empire in front when it is not the player's.
    std::string named(const std::string& who, std::string en, std::string de) const {
        const std::string text = pick(std::move(en), std::move(de));
        return who.empty() ? text : std::format("{}: {}", who, text);
    }
    std::string joined(const Condition& c, std::string_view between) const {
        std::string out;
        for (const Condition& part : c.parts) {
            out += out.empty() ? std::string{} : std::string{between};
            out += condition(part);
        }
        return out;
    }
    const NameSource& names() const {
        static const NameSource kNobody{};
        return c_.names != nullptr ? *c_.names : kNobody;
    }
    // The name of a thing of the game, else its number.
    static std::string data(const std::function<std::string(int)>& name, int number) {
        std::string out = name ? name(number) : std::string{};
        return out.empty() ? std::to_string(number) : out;
    }
    std::string empire(const std::string& id) const {
        const int number = c_.map != nullptr ? empire_number(*c_.map, id) : -1;
        std::string out = number >= 0 && names().empire ? names().empire(number) : std::string{};
        return out.empty() ? id : out;
    }
    std::string place(const Condition& c) const { return place_name(texts_, c.place, c_); }
    std::string hull(const Condition& c) const {
        if (c.hull < 0) {
            return {};
        }
        const std::string name = data(names().hull, c.hull);
        return pick(std::format(" (class {} or larger)", name), std::format(" (Klasse {} oder größer)", name));
    }
    std::string treaty(sim::TreatyKind kind) const {
        switch (kind) {
            case sim::TreatyKind::non_aggression:
                return pick("Non-aggression pact", "Nichtangriffspakt");
            case sim::TreatyKind::alliance:
                return pick("Alliance", "Bündnis");
            case sim::TreatyKind::trade:
                return pick("Trade treaty", "Handelsvertrag");
            case sim::TreatyKind::research:
                return pick("Research treaty", "Forschungsvertrag");
            case sim::TreatyKind::none:
                break;
        }
        return {};
    }

    const Texts& texts_;
    const TextContext& c_;
    bool de_;
};

}  // namespace

std::string stardate_text(std::int64_t turn, char separator) {
    constexpr std::int64_t kStart = 35000, kTenths = 10;
    const std::int64_t date = kStart + turn;
    return std::format("{}{}{}", date / kTenths, separator, date % kTenths);
}

std::string condition_sentence(const Texts& texts, const Condition& condition, const TextContext& context) {
    return Sentences{texts, context}.condition(condition);
}

std::string goal_sentence(const Texts& texts, const Goal& goal, const TextContext& context) {
    const Sentences write{texts, context};
    return goal.text.empty() ? write.condition(goal.when) + write.held(goal.hold_turns) + write.until(goal.until_turn)
                             : say(texts, goal.text, context);
}

std::string failure_sentence(const Texts& texts, const Failure& failure, const TextContext& context) {
    const Sentences write{texts, context};
    return failure.text.empty() ? write.condition(failure.when) + write.held(failure.hold_turns)
                                : say(texts, failure.text, context);
}

}  // namespace openmoo2::campaign
