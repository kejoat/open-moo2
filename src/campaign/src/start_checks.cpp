// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The checks of what a campaign leaves open at its start (docs/design/campaign-start.md section 7, #994): what the
// player can choose must fit the maps, and every race must have a way to an ending. Each sentence in English and
// German.
#include <algorithm>
#include <format>
#include <set>
#include <string>
#include <utility>

#include "checks.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/new_game.hpp"

namespace openmoo2::campaign {
namespace {

class StartChecker {
public:
    StartChecker(const Campaign& c, std::string_view file, std::vector<Problem>& problems)
        : c_(c), start_(c.open), file_(file), problems_(problems) {}

    void run() {
        own_race();
        for (const Station& s : c_.stations) {
            station_ = s.id;
            for (const Page& p : s.ending.epilogue) {
                asked(p.when);
            }
            if (s.kind == StationKind::map) {
                map(s);
            }
        }
        station_.clear();
        for (const Link& way : c_.start_ways) {
            asked(way.when);
        }
        unused();
        rules();
        if (c_.unsettled) {
            for (const int race : start_.at(StartOption::race).values) {
                walk(race);
            }
        }
        station_.clear();
    }

private:
    void tell(std::uint32_t line, std::string en, std::string de, bool warning = false) {
        if (room_for(problems_, warning)) {
            problems_.push_back({.warning = warning,
                                 .file = std::string{file_},
                                 .line = line,
                                 .station = station_,
                                 .text = std::move(en),
                                 .text_de = std::move(de)});
        }
    }

    static std::string race_name(int race, bool german) {
        return race == kOwnRace ? (german ? "ein eigenes Volk" : "an own race")
                                : std::format("{} {}", german ? "das Volk" : "the race", race);
    }

    // ---- what the player may be ----
    void own_race() {
        const Open& race = start_.at(StartOption::race);
        if (!race.allows(kOwnRace)) {
            return;
        }
        const OwnRace& own = start_.own;
        const auto closed = [&](int pick, int option) {
            return std::ranges::any_of(own.closed, [&](const ClosedPick& c) {
                return c.pick == pick && (c.option == kWholePick || c.option == option);
            });
        };
        if (closed(0, 0) && closed(0, 1) && closed(0, 2) && closed(0, 3)) {
            tell(own.line, "all four governments are closed, and a race needs one",
                 "alle vier Regierungen sind gesperrt, und ein Volk braucht eine");
        }
        if (own.picks == 0 && own.give_back == 0) {
            tell(own.line, "with 0 picks and nothing to give back only a race without any pick is left",
                 "mit 0 Punkten und nichts zum Zurückgeben bleibt nur ein Volk ohne jede Eigenschaft", true);
        }
    }
    // The races that are taken off the map when the player has them; an own race takes the one of its picture.
    [[nodiscard]] bool player_may_take(int race) const {
        const Open& open = start_.at(StartOption::race);
        return open.allows(race) || (open.allows(kOwnRace) && std::ranges::count(start_.own.pictures, race) != 0);
    }
    [[nodiscard]] bool race_is_open() const {
        const Open& open = start_.at(StartOption::race);
        return open.asked() || open.allows(kOwnRace);
    }

    // ---- conditions that ask for the answers ----
    void asked(const std::vector<Condition>& list) {
        for (const Condition& c : list) {
            asked(c);
        }
    }
    void asked(const Condition& c) {
        asked(c.parts);
        if (c.asks != Asks::chosen) {
            return;
        }
        const auto option = static_cast<StartOption>(c.number);
        used_.insert(option);  // a question of the story, even when no map takes it
        const Open& open = start_.at(option);
        const std::string_view name = to_string(option);
        if (!open.said()) {
            tell(c.line, std::format("the condition \"chosen\" asks for \"{}\", which the campaign does not set", name),
                 std::format("die Bedingung \"chosen\" fragt nach \"{}\", das die Kampagne nicht festlegt", name));
        } else if (std::ranges::none_of(c.values, [&](int v) { return open.allows(v); })) {
            tell(c.line, std::format("none of these values of \"{}\" can be chosen: this is never true", name),
                 std::format("keiner dieser Werte von \"{}\" ist wählbar: Das trifft nie zu", name), true);
        }
    }

    // ---- a map ----
    void map(const Station& s) {
        const Map& m = s.map;
        for (const Goal& g : m.goals) {
            asked(g.only_if);
            asked(g.when);
        }
        for (const Failure& f : m.failures) {
            asked(f.only_if);
            asked(f.when);
        }
        for (const Trigger& t : m.triggers) {
            asked(t.only_if);
            asked(t.when);
        }
        for (const Link& l : m.links) {
            asked(l.when);
        }
        for (const Page& p : m.briefing) {
            asked(p.when);
        }
        for (const GuideStep& step : m.guide.steps) {
            asked(step.when);
        }
        for (std::size_t i = 0; i < kStartOptions; ++i) {
            if (m.as_chosen[i]) {
                takes(s, static_cast<StartOption>(i));
            }
        }
        if (m.others == kOthersAsChosen) {
            takes(s, StartOption::players);
        }
        empires(s);
        if (m.seed) {
            fixed_stars(s);
        }
    }
    void takes(const Station& s, StartOption option) {
        used_.insert(option);
        const std::string_view name = to_string(option);
        if (!start_.at(option).said()) {
            tell(s.line, std::format("\"{}\" is \"as_chosen\" here, but \"choices\" has no \"{}\"", name, name),
                 std::format("\"{}\" ist hier \"as_chosen\", aber \"choices\" hat kein \"{}\"", name, name));
        }
    }

    // The empires of the list and the number of all of them.
    void empires(const Station& s) {
        const Map& m = s.map;
        const int listed = static_cast<int>(m.empires.size());
        std::set<int> races;
        for (const Empire& e : m.empires) {
            races.insert(e.race);
        }
        for (const Empire& e : m.empires) {
            if (e.race < 0) {
                if (e.instead >= 0) {
                    tell(e.line, "\"instead\" needs a \"race\" of the empire",
                         "\"instead\" braucht ein \"race\" des Reiches");
                }
                continue;
            }
            const bool taken = race_is_open() && player_may_take(e.race);
            if (taken && e.instead < 0) {
                tell(e.line,
                     std::format("the player may be race {} himself; say what the empire {} is then: \"instead\"",
                                 e.race, e.id),
                     std::format(
                         "der Spieler kann selbst das Volk {} sein; sage, was das Reich {} dann ist: \"instead\"",
                         e.race, e.id));
            } else if (e.instead >= 0 && races.contains(e.instead)) {
                tell(e.line, std::format("the race {} in \"instead\" is on this map already", e.instead),
                     std::format("das Volk {} in \"instead\" ist schon auf dieser Karte", e.instead));
            } else if (e.instead >= 0 && !taken) {
                tell(e.line, "\"instead\" is never used: the player cannot take this race",
                     "\"instead\" wird nie gebraucht: Der Spieler kann dieses Volk nicht nehmen", true);
            }
        }
        // The fewest empires must fit into every size this map can have.
        const Open& players = start_.at(StartOption::players);
        const bool chosen = m.others == kOthersAsChosen && players.said();
        const int fewest = std::max(listed, m.others > 0 ? m.others : chosen ? fewest_of(players) : 0);
        if (m.others > 0 && m.others < listed) {
            tell(s.line, std::format("\"others\" fills this map up to {} empires, but {} are listed", m.others, listed),
                 std::format("\"others\" füllt diese Karte bis {} Reiche auf, aber {} stehen in der Liste", m.others,
                             listed));
        } else if (chosen && fewest_of(players) < listed) {
            tell(s.line,
                 std::format("{} empires can be chosen (line {}), but this map lists {}", fewest_of(players),
                             players.line, listed),
                 std::format("{} Reiche sind wählbar (Zeile {}), aber diese Karte hat {} in der Liste",
                             fewest_of(players), players.line, listed));
        }
        const auto options = sim::galaxy_options_from(options_for(c_, m));
        const Open& size = start_.at(StartOption::size);
        const std::vector<int> sizes =
            m.as_chosen[static_cast<std::size_t>(StartOption::size)] ? size.values : std::vector<int>{m.size};
        for (const int one : sizes) {
            const int most = sim::most_empires(static_cast<std::uint8_t>(one), options);
            if (fewest > most) {
                tell(s.line,
                     std::format("{} empires do not fit into a galaxy of size {}, it holds {}", fewest, one, most),
                     std::format("{} Reiche passen nicht in eine Galaxie der Größe {}, sie fasst {}", fewest, one,
                                 most));
            }
        }
    }
    static int fewest_of(const Open& players) {
        int out = sim::kMostPlayers;
        for (const int n : players.values) {
            out = n != kByLot ? std::min(out, n) : out;
        }
        return out;
    }

    // A seed of its own: nothing may be open that moves the stars.
    void fixed_stars(const Station& s) {
        const Map& m = s.map;
        const auto refuse = [&](std::string_view what) {
            tell(s.line,
                 std::format("this map has fixed stars (\"seed\": {}), so \"{}\" cannot be chosen: write a value, or "
                             "\"seed\": \"random\"",
                             *m.seed, what),
                 std::format(
                     "diese Karte hat feste Sterne (\"seed\": {}), darum ist \"{}\" nicht wählbar: Schreibe einen "
                     "Wert, oder \"seed\": \"random\"",
                     *m.seed, what));
        };
        for (const StartOption option : {StartOption::size, StartOption::age, StartOption::tech_level}) {
            if (m.as_chosen[static_cast<std::size_t>(option)] && start_.at(option).asked()) {
                refuse(to_string(option));
            }
        }
        const Open& players = start_.at(StartOption::players);
        if (m.others == kOthersAsChosen && (players.asked() || players.drawn)) {
            refuse("others");
        }
        if (!race_is_open()) {
            return;
        }
        if (!m.fingerprint.empty() && fingerprint_kind(m.fingerprint) != FingerprintKind::without_homes) {
            tell(s.line,
                 "the race can be chosen, and the home planets follow it: this map needs the fingerprint that begins "
                 "with \"3-\" (the log of the program has it)",
                 "das Volk ist wählbar, und die Heimatplaneten richten sich danach: Diese Karte braucht den "
                 "Fingerabdruck, "
                 "der mit \"3-\" beginnt (er steht im Protokoll des Programms)");
        } else if (m.fingerprint.empty() && !m.places.empty()) {
            tell(s.line,
                 "the race can be chosen, and some races move stars and planets: with a \"fingerprint\" that begins "
                 "with "
                 "\"3-\" the program notices it",
                 "das Volk ist wählbar, und manche Völker verschieben Sterne und Planeten: Mit einem \"fingerprint\", "
                 "der "
                 "mit \"3-\" beginnt, bemerkt es das Programm",
                 true);
        }
    }

    // ---- the campaign as a whole ----
    void unused() {
        for (std::size_t i = static_cast<std::size_t>(StartOption::size); i < kStartOptions; ++i) {
            const auto option = static_cast<StartOption>(i);
            if (start_.at(option).said() && !used_.contains(option)) {
                const std::string_view name = to_string(option),
                                       field = option == StartOption::players ? "others" : name;
                tell(start_.at(option).line,
                     std::format("\"{}\" stands in \"choices\", but no map takes it (\"{}\": \"as_chosen\")", name,
                                 field),
                     std::format("\"{}\" steht in \"choices\", aber keine Karte nimmt es (\"{}\": \"as_chosen\")", name,
                                 field),
                     true);
            }
        }
    }
    void rules() {
        const auto fixed = std::ranges::find_if(c_.stations, [](const Station& s) { return s.map.seed.has_value(); });
        if (fixed == c_.stations.end()) {
            return;
        }
        for (const std::string& id : start_.open_rules) {
            if (changes_galaxy(id)) {
                tell(0,
                     std::format(
                         "the rule option {} changes the galaxy, but the map {} has fixed stars: it cannot be open", id,
                         fixed->id),
                     std::format(
                         "die Regel {} verändert die Galaxie, aber die Karte {} hat feste Sterne: Sie kann nicht "
                         "offen sein",
                         id, fixed->id));
            }
        }
    }

    // Whether an event ends the map well.
    static bool an_event_wins(const Map& m) {
        return std::ranges::any_of(m.triggers, [](const Trigger& t) {
            return t.only_if.empty() && std::ranges::any_of(t.then, [](const Effect& e) {
                       return e.kind == sim::CampaignOrderKind::end_map && e.text != sim::kMissionLost;
                   });
        });
    }

    // The way of one race through the chart: on every map something wins, and from there it goes on.
    void walk(int race) {
        const KnownAnswers known{.race = race};
        std::set<std::string> seen;
        std::vector<std::string> open;
        for (const Link& way : c_.start_ways) {
            const Truth fits = truth_of(c_, way.when, known);
            if (fits != Truth::no) {
                open.push_back(way.to);
            }
            if (fits == Truth::yes) {
                break;
            }
        }
        if (open.empty() || std::ranges::none_of(c_.start_ways, [&](const Link& way) {
                return truth_of(c_, way.when, known) == Truth::yes;
            })) {
            open.push_back(c_.start);
        }
        while (!open.empty()) {
            const std::string at = std::move(open.back());
            open.pop_back();
            const Station* const s = c_.station(at);
            if (!seen.insert(at).second || s == nullptr || s->kind != StationKind::map) {
                continue;
            }
            station_ = s->id;
            const auto won = [&](const Goal& g) { return g.required && truth_of(c_, g.only_if, known) == Truth::yes; };
            const auto counts = [&](const Goal& g) { return g.required && !g.only_if.empty(); };
            const bool wins =
                s->map.usual_victory_wins || std::ranges::any_of(s->map.goals, won) || an_event_wins(s->map);
            if (!wins && std::ranges::any_of(s->map.goals, counts)) {
                tell(s->line, std::format("{} has no required goal here", race_name(race, false)),
                     std::format("{} hat hier kein Ziel, das den Sieg bringt", race_name(race, true)));
            }
            std::set<std::string> results{std::string{sim::kMissionWon}};
            for (const Link& l : s->map.links) {
                if (l.on.empty() || l.on == sim::kMissionLost) {
                    continue;
                }
                results.insert(l.on);
            }
            for (const std::string& result : results) {
                const bool led = std::ranges::any_of(s->map.links, [&](const Link& l) {
                    return (l.on.empty() || l.on == result) && truth_of(c_, l.when, known) == Truth::yes;
                });
                if (!led) {
                    tell(s->line,
                         std::format("no link leads on for {} after the result \"{}\"", race_name(race, false), result),
                         std::format("für {} führt nach dem Ergebnis \"{}\" kein Weg weiter", race_name(race, true),
                                     result));
                }
            }
            for (const Link& l : s->map.links) {
                if (truth_of(c_, l.when, known) != Truth::no) {
                    open.push_back(l.to);
                }
            }
        }
    }

    const Campaign& c_;
    const StartRules& start_;
    std::string_view file_;
    std::vector<Problem>& problems_;
    std::string station_{};
    std::set<StartOption> used_{};
};

}  // namespace

void check_start(const Campaign& campaign, std::string_view file, std::vector<Problem>& problems) {
    StartChecker{campaign, file, problems}.run();
}

}  // namespace openmoo2::campaign
