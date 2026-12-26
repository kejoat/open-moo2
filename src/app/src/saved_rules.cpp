// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Whether a saved game goes on with the rules it was played with (saved_rules.hpp).
#include "openmoo2/app/saved_rules.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <string_view>
#include <vector>

#include "openmoo2/core/version.hpp"
#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::app {
namespace {

// "a", "a, b" or "a, b, c and 7 more": a list from a stranger's file must fit into a box.
std::string few_of(const std::vector<std::string>& names, bool german) {
    constexpr std::size_t kNamed = 3, kLetters = 40;
    std::string out;
    for (std::size_t i = 0; i < names.size() && i < kNamed; ++i) {
        out += (i == 0 ? "" : ", ") + names[i].substr(0, kLetters) + (names[i].size() > kLetters ? "..." : "");
    }
    if (names.size() > kNamed) {
        out += std::format("{} {} {}", german ? " und" : " and", names.size() - kNamed, german ? "weitere" : "more");
    }
    return out;
}

// "major.minor.patch" as numbers; what is no number counts as 0.
std::array<int, 3> numbers(std::string_view version) {
    std::array<int, 3> out{};
    for (int& part : out) {
        const std::size_t dot = std::min(version.find('.'), version.size());
        std::from_chars(version.data(), version.data() + dot, part);
        version.remove_prefix(std::min(dot + 1, version.size()));
    }
    return out;
}

// What the save needs and this program cannot give: another rule set, an overlay set or a mod.
std::string needed(const save::Sidecar& sc, bool german) {
    std::vector<std::string> sets = sc.overlays;
    if (sc.ruleset != save::kClassicRulesetId) {
        sets.insert(sets.begin(), sc.ruleset);
    }
    std::vector<std::string> mods;
    if (sc.kept) {
        for (const save::RemakeMod& mod : sc.kept->mods) {
            mods.push_back(std::format("{} {}", mod.id, mod.version));
        }
    }
    const auto part = [german](const std::vector<std::string>& names, std::string_view one, std::string_view many) {
        return names.empty() ? std::string{}
                             : std::format("{} {}", names.size() == 1 ? one : many, few_of(names, german));
    };
    const std::string a =
        german ? part(sets, "den Regelsatz", "die Regelsätze") : part(sets, "the rule set", "the rule sets");
    const std::string b = german ? part(mods, "den Mod", "die Mods") : part(mods, "the mod", "the mods");
    return a.empty() || b.empty() ? a + b : std::format("{} {} {}", a, german ? "und" : "and", b);
}

}  // namespace

bool written_by_newer(const save::Sidecar& sidecar) {
    const Version own = version();
    return numbers(sidecar.remake_version) > std::array{own.major, own.minor, own.patch};
}

SavedRules check_saved_rules(const save::LoadedSave& loaded, const RulesOfGame& rules, Language language,
                             bool classic) {
    if (!loaded.sidecar) {
        return {};
    }
    const save::Sidecar& sc = *loaded.sidecar;
    const bool german = language == Language::german;
    if (const std::string what = needed(sc, german); !what.empty()) {
        return {.answer = RulesAnswer::refuse,
                .log = std::format("refused, the game needs {}", needed(sc, false)),
                .text = german ? std::format("Dieses Spiel braucht {}. Diese Version von OpenMOO2 hat das nicht, und "
                                             "ohne ginge es mit anderen Regeln weiter. Der Spielstand bleibt, wie er "
                                             "ist.",
                                             what)
                               : std::format("This game needs {}. This version of OpenMOO2 does not have that, and "
                                             "without it the game would go on with other rules. The saved game stays "
                                             "as it is.",
                                             what)};
    }
    // The numbers of the game's mods stand in the save (#158). Tables of another program may have other places.
    if (const std::string fault = rules ? rules.fault(sc.rule_changes) : std::string{}; !fault.empty()) {
        return {.answer = RulesAnswer::refuse,
                .log = std::format("refused, its {} changed numbers do not fit the rule tables: {}",
                                   sc.rule_changes.lines().size(), fault),
                .text = german ? "Dieses Spiel hat eigene Zahlen von Mods, die zu den Regeltabellen dieser Version von "
                                 "OpenMOO2 nicht passen. Der Spielstand bleibt, wie er ist."
                               : "This game has numbers of its own from mods, which do not fit the rule tables of this "
                                 "version of OpenMOO2. The saved game stays as it is."};
    }
    const std::string here = rules ? rules.identity(sc.rule_changes).rules_hash : std::string{};
    // Switches this program has no more, or not yet. They stay in the save. One with a minus is off (#1030): without it
    // the game is the same.
    std::vector<std::string> strange;
    for (const std::string& id : sc.options) {
        if (!id.starts_with('-') && sim::find_rule_option(sim::rule_option_registry(), id) == nullptr) {
            strange.push_back(id);
        }
    }
    const bool other = rules && !sc.rules_hash.empty() && sc.rules_hash != here;
    const Version own = version();
    const bool newer = written_by_newer(sc);
    if (!other && strange.empty()) {
        return {};
    }
    SavedRules out{.answer = RulesAnswer::log};
    if (other) {
        out.log = std::format("saved with the rules {:.16}{} by version {}, this program has {:.16}{}", sc.rules_hash,
                              sc.own_rules ? " (own tables)" : "", sc.remake_version, here,
                              rules.identity().own ? " (own tables)" : "");
    }
    if (!strange.empty()) {
        out.log += std::format("{}rule switches unknown here: {}", other ? "; " : "", few_of(strange, false));
    }
    // An ordinary update ends here: own tables on either side, a newer version with other rules and switches this
    // program does not know are what a player should hear of.
    if (classic) {
        return out;
    }
    if (other && rules.identity().own) {
        out.once = "own tables now";  // he started them himself
        out.text = german
                       ? "OpenMOO2 läuft mit eigenen Regeltabellen. Dieses Spiel wurde mit anderen Regeln "
                         "gespeichert. Es geht mit deinen Tabellen weiter."
                       : "OpenMOO2 is running with rule tables of your own. This game was saved with other rules. It "
                         "goes on with your tables.";
    } else if (other && sc.own_rules) {
        out.once = sc.rules_hash;
        out.text = german
                       ? "Dieses Spiel wurde mit eigenen Regeltabellen gespielt, die jetzt nicht im Einsatz sind. Es "
                         "geht mit den Regeln von OpenMOO2 weiter. Soll alles bleiben wie bisher, starte das "
                         "Programm mit diesen Tabellen (--rules ORDNER) und lade das Spiel noch einmal."
                       : "This game was played with rule tables of its own, which are not in use now. It goes on with "
                         "the rules of OpenMOO2. To go on as before, start the program with those tables (--rules "
                         "FOLDER) and load the game again.";
    } else if (other && newer) {
        out.once = std::format("{} {}", sc.remake_version, sc.rules_hash);
        out.text = german ? std::format(
                                "Dieses Spiel wurde von der neueren Version {} mit anderen Regeln gespeichert. "
                                "Es geht mit den Regeln dieser Version ({}.{}.{}) weiter.",
                                sc.remake_version, own.major, own.minor, own.patch)
                          : std::format(
                                "This game was saved by the newer version {} with other rules. It goes on with "
                                "the rules of this version ({}.{}.{}).",
                                sc.remake_version, own.major, own.minor, own.patch);
    }
    if (!strange.empty()) {
        // Whatever the version number says: two builds of one version can differ.
        const std::string names = few_of(strange, german);
        out.once += " " + names;
        out.text +=
            (out.text.empty() ? "" : " ") +
            (german ? std::format("Dieses Spiel nutzt Regelschalter, die diese Version von OpenMOO2 nicht kennt: "
                                  "{}. Es geht ohne sie weiter. Im Spielstand bleiben sie stehen.",
                                  names)
                    : std::format("This game uses rule switches this version of OpenMOO2 does not know: {}. It "
                                  "goes on without them. They stay in the saved game.",
                                  names));
    }
    if (!out.text.empty()) {
        out.answer = RulesAnswer::tell;
    }
    return out;
}

}  // namespace openmoo2::app
