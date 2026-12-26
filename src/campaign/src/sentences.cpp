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
        if (c.asks != Asks::game) {
            return story();  // decided at the start, nothing of the map is in it
        }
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
        return story();
    }

    // The condition as something that has come true ("The empire X is destroyed"), for what loses a map; `yes` = false
    // says the opposite, so a "not" needs no sentence of its own.
    std::string fact(const Condition& c, bool yes = true) const {
        if (c.asks != Asks::game) {
            return story();
        }
        const Side who = side(c.who);
        const std::int64_t n = c.amount.at(c_.level);
        // "at least 3" and its opposite "fewer than 3"; `less` is the word for what is not counted in pieces.
        const bool none = !yes && n == 1;  // "no star system"
        const std::string pieces_en = none ? "no" : std::format("{} {}", yes ? "at least" : "fewer than", n);
        const std::string less_en = std::format("{} {}", yes ? "at least" : "less than", n);
        const std::string much_de = std::format("{} {}", yes ? "mindestens" : "weniger als", n);
        const std::string_view no = yes ? "" : " nicht";
        const bool one = n == 1;
        switch (c.kind) {
            case ConditionKind::all:
                return parts(c, yes, yes);
            case ConditionKind::any:
                return parts(c, !yes, yes);
            case ConditionKind::negation:
                return c.parts.empty() ? std::string{} : fact(c.parts.front(), !yes);
            case ConditionKind::turn_reached: {
                const std::string date = stardate_text(n, c_.date_separator);
                return pick(std::format("The stardate {} is {}reached", date, yes ? "" : "not "),
                            std::format("Die Sternzeit {} ist{} erreicht", date, no));
            }
            case ConditionKind::owns_star:
                return pick(std::format("{} the system {}", who.does("hold", "holds", yes), place(c)),
                            std::format("{} das System {}{}", who.tut("hältst", "hält"), place(c), no));
            case ConditionKind::owns_systems:
                return pick(std::format("{} {} star system{}", who.does("hold", "holds"), pieces_en, one ? "" : "s"),
                            std::format("{} {} Sternsystem{}", who.tut("hältst", "hält"), none ? "kein" : much_de,
                                        one ? "" : "e"));
            case ConditionKind::colonies:
                return pick(
                    std::format("{} {} colon{}", who.does("have", "has"), pieces_en, one ? "y" : "ies"),
                    std::format("{} {} Kolonie{}", who.tut("hast", "hat"), none ? "keine" : much_de, one ? "" : "n"));
            case ConditionKind::population:
                return pick(std::format("{} a population of {}", who.does("have", "has"), less_en),
                            std::format("{} eine Bevölkerung von {}", who.tut("hast", "hat"), much_de));
            case ConditionKind::building: {
                const std::string what = data(names().building, c.number);
                const std::string at_en = c.place.empty() ? "" : std::format(" in the system {}", place(c));
                const std::string at_de = c.place.empty() ? "" : std::format(" im System {}", place(c));
                return one ? pick(std::format("{} the building {}{}", who.does("have", "has", yes), what, at_en),
                                  std::format("{} das Gebäude {}{}{}", who.tut("hast", "hat"), what, at_de, no))
                           : pick(std::format("{} {} x {}{}", who.does("have", "has"), pieces_en, what, at_en),
                                  std::format("{} {} x {}{}", who.tut("hast", "hat"), much_de, what, at_de));
            }
            case ConditionKind::treasury:
                return pick(std::format("{} {} {}", who.does("have", "has"), less_en, c_.money_unit),
                            std::format("{} {} {}", who.tut("hast", "hat"), much_de, c_.money_unit));
            case ConditionKind::income:
                return pick(
                    std::format("{} {} {} per turn", who.does("earn", "earns"), less_en, c_.money_unit),
                    std::format("{} {} {} je Spielzug ein", who.tut("nimmst", "nimmt"), much_de, c_.money_unit));
            case ConditionKind::technology: {
                const std::string what = data(names().technology, c.number);
                return pick(std::format("{} the technology {}", who.does("know", "knows", yes), what),
                            std::format("{} die Technologie {}{}", who.tut("besitzt", "besitzt"), what, no));
            }
            case ConditionKind::ships_at:
                return pick(std::format("{} {}{} in the system {}", who.does("have", "has"),
                                        one ? (yes ? "a ship" : "no ship") : std::format("{} ships", pieces_en),
                                        hull(c), place(c)),
                            std::format("{} {}{} im System {}", who.tut("hast", "hat"),
                                        one ? (yes ? "ein Schiff" : "kein Schiff") : std::format("{} Schiffe", much_de),
                                        hull(c), place(c)));
            case ConditionKind::leader: {
                const std::string what = data(names().leader, c.number);
                return pick(std::format("The leader {} is {}in {}", what, yes ? "" : "not ",
                                        who.you ? "your service" : std::format("the service of {}", who.whom_en())),
                            std::format("Der Anführer {} steht{} im Dienst {}", what, no, who.whose_de()));
            }
            case ConditionKind::contact:
                return pick(
                    std::format("{} {}met {}", who.does("have", "has"), yes ? "" : "not ", side(c.whom).whom_en()),
                    std::format("{} {}{} begegnet", who.tut("bist", "ist"), side(c.whom).whom_de(), no));
            case ConditionKind::treaty:
                return pick(std::format("There is {} between {} and {}", treaty_en(c.treaty, yes), who.whom_en(),
                                        side(c.whom).whom_en()),
                            std::format("Zwischen {} und {} besteht {} {}", who.whom_de(), side(c.whom).whom_de(),
                                        yes ? "ein" : "kein", treaty(c.treaty)));
            case ConditionKind::war:
                return pick(std::format("{} {}at war with {}", who.does("are", "is"), yes ? "" : "not ",
                                        side(c.whom).whom_en()),
                            std::format("{} {} Krieg mit {}", who.tut("führst", "führt"), yes ? "einen" : "keinen",
                                        side(c.whom).whom_de()));
            case ConditionKind::eliminated:
                return who.you
                           ? pick(yes ? "Your empire is destroyed" : "Your empire still stands",
                                  yes ? "Dein Reich ist vernichtet" : "Dein Reich besteht noch")
                           : pick(std::format("The empire {} {}", who.name, yes ? "is destroyed" : "still stands"),
                                  std::format("Das Reich {} {}", who.name, yes ? "ist vernichtet" : "besteht noch"));
            case ConditionKind::explored:
                return pick(
                    std::format("{} {}explored the system {}", who.does("have", "has"), yes ? "" : "not ", place(c)),
                    std::format("{} das System {}{} erkundet", who.tut("hast", "hat"), place(c), no));
            case ConditionKind::won_council:
                return pick(std::format("{} {}won the vote of the galactic council", who.does("have", "has"),
                                        yes ? "" : "not "),
                            std::format("{} die Wahl im galaktischen Rat{} gewonnen", who.tut("hast", "hat"), no));
            case ConditionKind::beat_guardian:
                return pick(std::format("{} {}defeated the guardian of the forbidden system", who.does("have", "has"),
                                        yes ? "" : "not "),
                            std::format("{} den Wächter des verbotenen Systems{} besiegt", who.tut("hast", "hat"), no));
            case ConditionKind::beat_invaders:
                return pick(
                    std::format("{} {}taken the home of the invaders", who.does("have", "has"), yes ? "" : "not "),
                    std::format("{} die Heimat der Invasoren{} erobert", who.tut("hast", "hat"), no));
            case ConditionKind::group_alive:
            case ConditionKind::group_lost:
            case ConditionKind::group_at:
                return group_fact(c, yes);
            case ConditionKind::flag:
            case ConditionKind::counter:
            case ConditionKind::goal:
            case ConditionKind::difficulty:
                break;
        }
        return story();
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
    // An empire in a sentence: the player is spoken to, another one is named.
    struct Side {
        bool you = true;
        std::string name{};
        // "You hold", "The empire X does not hold". A `yes` of false only for verbs with "do".
        [[nodiscard]] std::string does(std::string_view yours, std::string_view theirs, bool yes = true) const {
            const std::string head = you ? "You" : std::format("The empire {}", name);
            return yes ? std::format("{} {}", head, you ? yours : theirs)
                       : std::format("{} {} not {}", head, you ? "do" : "does", yours);
        }
        [[nodiscard]] std::string tut(std::string_view yours, std::string_view theirs) const {
            return you ? std::format("Du {}", yours) : std::format("Das Reich {} {}", name, theirs);
        }
        [[nodiscard]] std::string whom_en() const { return you ? "you" : std::format("the empire {}", name); }
        [[nodiscard]] std::string whom_de() const { return you ? "dir" : std::format("dem Reich {}", name); }
        [[nodiscard]] std::string whose_de() const {
            return you ? "deines Reiches" : std::format("des Reiches {}", name);
        }
    };
    Side side(const std::string& id) const {
        const bool you = id.empty() || c_.map == nullptr || empire_number(*c_.map, id) == 0;
        return {.you = you, .name = you ? std::string{} : empire(id)};
    }
    // The parts of an "all" or "any" as facts; inside a sentence they begin with a small letter.
    std::string parts(const Condition& c, bool together, bool yes) const {
        std::string out;
        for (const Condition& part : c.parts) {
            std::string one = fact(part, yes);
            if (!out.empty()) {
                out += together ? pick(" and ", " und ") : pick(" or ", " oder ");
                if (!one.empty() && one.front() >= 'A' && one.front() <= 'Z') {
                    one.front() = static_cast<char>(one.front() - 'A' + 'a');
                }
            }
            out += one;
        }
        return out;
    }
    // States of the story itself: only the author can put them into words.
    std::string story() const { return pick("A condition of the story", "Eine Bedingung der Geschichte"); }
    // What has become of a ship group.
    std::string group_fact(const Condition& c, bool yes) const {
        const Effect* made = c_.map != nullptr ? group_maker(*c_.map, c.ref) : nullptr;
        const Side who = side(made != nullptr ? made->who : std::string{});
        const std::string ships_en = who.you ? "the ships entrusted to you" : "the ships of " + who.whom_en();
        const std::string ships_de = who.you ? "der dir anvertrauten Schiffe" : "der Schiffe " + who.whose_de();
        if (c.kind == ConditionKind::group_lost) {
            return pick(std::format("{} of {} are lost", yes ? "All" : "Not all", ships_en),
                        std::format("{} {} sind verloren", yes ? "Alle" : "Nicht alle",
                                    who.you ? "dir anvertrauten Schiffe" : "Schiffe " + who.whose_de()));
        }
        const std::int64_t n = c.amount.at(c_.level);
        const bool at = c.kind == ConditionKind::group_at;
        const std::string_view are_en = yes && n == 1 ? "is" : "are", are_de = yes && n == 1 ? "ist" : "sind";
        return pick(std::format("{} {} of {} {} {}", yes ? "At least" : "Fewer than", n, ships_en, are_en,
                                at ? std::format("in the system {}", place(c)) : std::string{"left"}),
                    std::format("{} {} {} {} {}", yes ? "Mindestens" : "Weniger als", n, ships_de, are_de,
                                at ? std::format("im System {}", place(c)) : std::string{"übrig"}));
    }
    // "a trade treaty", "no trade treaty".
    std::string treaty_en(sim::TreatyKind kind, bool yes) const {
        switch (kind) {
            case sim::TreatyKind::non_aggression:
                return yes ? "a non-aggression pact" : "no non-aggression pact";
            case sim::TreatyKind::alliance:
                return yes ? "an alliance" : "no alliance";
            case sim::TreatyKind::trade:
                return yes ? "a trade treaty" : "no trade treaty";
            case sim::TreatyKind::research:
                return yes ? "a research treaty" : "no research treaty";
            case sim::TreatyKind::none:
                break;
        }
        return {};
    }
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
    return failure.text.empty() ? write.fact(failure.when) + write.held(failure.hold_turns)
                                : say(texts, failure.text, context);
}

}  // namespace openmoo2::campaign
