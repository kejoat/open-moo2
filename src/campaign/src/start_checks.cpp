// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The checks of what a campaign leaves open at its start (docs/design/campaign-start.md section 7, #994): what the
// player can choose must fit the maps, and every race must have a way to an ending. Each sentence in English and
// German.
#include <algorithm>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "checks.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::campaign {
namespace {

thread_local std::size_t worked_out = 0;  // links_worked_out()

// The goals and events of a map that never come for these answers, by their ids.
struct NeverComes {
    std::set<std::string> goals{}, events{};
};

// What the answers in the talks of a map can order, with what is known: an answer that nobody of this race can give
// orders nothing, and a talk that only such an answer, or a goal or an event for somebody else, shows is never heard.
// `heard`, if asked for, gets the ids of all the others.
std::vector<const Effect*> answer_orders(const Campaign& c, const Map& map, const KnownAnswers& known,
                                         const NeverComes& never = {}, std::set<std::string>* heard = nullptr) {
    std::vector<const Effect*> out;
    if (map.answer_effects.empty() && heard == nullptr) {
        return out;
    }
    std::vector<bool> seen(c.scenes.size(), false);
    std::vector<const Scene*> open;
    const auto show = [&](std::string_view id) {
        const auto found = std::ranges::find(c.scenes, id, &Scene::id);
        if (found != c.scenes.end() && !seen[static_cast<std::size_t>(found - c.scenes.begin())]) {
            seen[static_cast<std::size_t>(found - c.scenes.begin())] = true;
            open.push_back(&*found);
            if (heard != nullptr) {
                heard->insert(found->id);
            }
        }
    };
    const auto shown_by = [&](const std::vector<Effect>& list) {
        for (const Effect& e : list) {
            if (e.kind == sim::CampaignOrderKind::show_scene) {
                show(e.ref);
            }
        }
    };
    show(map.first_scene);
    shown_by(map.at_start);
    for (const Goal& g : map.goals) {
        if (truth_of(c, g.only_if, known) != Truth::no && !never.goals.contains(g.id)) {
            shown_by(g.then);
        }
    }
    for (const Trigger& t : map.triggers) {
        if (t.when.asks != Asks::never && truth_of(c, t.only_if, known) != Truth::no &&
            truth_of(c, t.when, known) != Truth::no && !never.events.contains(t.id)) {
            shown_by(t.then);
        }
    }
    while (!open.empty()) {
        const Scene& scene = *open.back();
        open.pop_back();
        for (const SceneAnswer& a : scene.answers) {
            if (truth_of(c, a.needs, known) == Truth::no) {
                continue;
            }
            show(a.to);
            shown_by(a.then);
            for (const Effect& e : a.then) {
                out.push_back(&e);
            }
        }
    }
    return out;
}

// What can win a map: all required goals that are there, the usual victory, or an order that ends it. "No" = whatever
// the player does, "unknown" = it hangs on picks or on another answer. What the game decides counts as possible.
class WaysToWin {
public:
    WaysToWin(const Campaign& c, const Map& map, const KnownAnswers& known)
        : c_(c), map_(map), known_(known), answers_(answer_orders(c, map, known, {}, &heard_)) {
        for (const Goal& g : map.goals) {
            if (there(g) == Truth::no) {
                gone_.insert(g.id);
            }
        }
        never_.goals = gone_;
        for (bool more = true; more;) {  // a goal, an event or a talk may ask for another one
            const auto known_now = [&] { return std::tuple{never_.goals.size(), never_.events.size(), heard_.size()}; };
            const auto before = known_now();
            for (const Goal& g : map.goals) {
                if (reached(g) == Truth::no) {
                    never_.goals.insert(g.id);
                }
            }
            for (const Trigger& t : map.triggers) {
                if (there(t) == Truth::no || can(t.when) == Truth::no) {
                    never_.events.insert(t.id);
                }
            }
            heard_.clear();
            answers_ = answer_orders(c, map, known, never_, &heard_);
            more = known_now() != before;
        }
        if (map.usual_victory_wins || ends_well(map.at_start)) {
            order = Truth::yes;
        }
        if (std::ranges::any_of(answers_, [](const Effect* e) { return wins(*e); })) {
            or_else(Truth::unknown, Truth::yes);  // whether the player gives that answer nobody knows
        }
        for (const Goal& g : map.goals) {
            const Truth is = there(g), t = reached(g);
            if (is == Truth::no) {
                continue;
            }
            if (ends_well(g.then)) {
                or_else(is, t);
            }
            if (g.required) {
                required = required || is == Truth::yes;
                perhaps = perhaps || (is == Truth::unknown && t != Truth::no);
                sure = sure && t == Truth::yes;
                closed = is == Truth::yes && t == Truth::no && closed == nullptr ? &g : closed;
            }
        }
        for (const Trigger& t : map.triggers) {
            if (ends_well(t.then)) {
                or_else(there(t), can(t.when));
            }
        }
    }

    bool required = false;         // a required goal is there
    bool perhaps = false;          // or may be, with other answers
    bool sure = true;              // all of them can be reached
    const Goal* closed = nullptr;  // the first one that is there and cannot
    Truth order = Truth::no;       // something else wins

    [[nodiscard]] bool lost() const noexcept {
        return order == Truth::no && (closed != nullptr || (!required && !perhaps));
    }

private:
    template <class T>
    [[nodiscard]] Truth there(const T& e) const {
        return truth_of(c_, e.only_if, known_);
    }
    // One more way: it is there, and it can come true.
    void or_else(Truth is, Truth can_be) {
        const Truth both = is == Truth::no || can_be == Truth::no             ? Truth::no
                           : is == Truth::unknown || can_be == Truth::unknown ? Truth::unknown
                                                                              : Truth::yes;
        order = order == Truth::no || both == Truth::yes ? both : order;
    }
    [[nodiscard]] Truth can(const Condition& c, bool negated = false) const {
        const auto turned = [&](bool yes) { return yes != negated ? Truth::yes : Truth::no; };
        if (c.asks != Asks::game || c.kind == sim::ConditionKind::difficulty) {
            const Truth t = truth_of(c_, c, known_);
            return t == Truth::unknown ? t : turned(t == Truth::yes);
        }
        if (c.kind == sim::ConditionKind::negation) {
            return c.parts.empty() ? Truth::no : can(c.parts.front(), !negated);
        }
        if (c.kind == sim::ConditionKind::goal &&
            (c.state == sim::GoalState::reached ? never_.goals : gone_).contains(c.ref)) {
            return turned(false);
        }
        if ((c.kind == sim::ConditionKind::since_goal && never_.goals.contains(c.ref)) ||
            (c.kind == sim::ConditionKind::since_event && never_.events.contains(c.ref)) ||
            (c.kind == sim::ConditionKind::since_scene && !heard_.contains(c.ref))) {
            return turned(false);
        }
        if (c.kind == sim::ConditionKind::some) {
            // "Not 2 of 3" is "2 of 3 not".
            const auto parts = static_cast<std::int64_t>(c.parts.size());
            const std::int64_t asked = c.amount.at(known_.level.value_or(Level::normal));
            const std::int64_t least = negated ? parts - asked + 1 : asked;
            std::int64_t yes = 0, open = 0;
            for (const Condition& part : c.parts) {
                const Truth t = can(part, negated);
                yes += t == Truth::yes ? 1 : 0;
                open += t == Truth::unknown ? 1 : 0;
            }
            return yes >= least ? Truth::yes : yes + open < least ? Truth::no : Truth::unknown;
        }
        if (c.kind != sim::ConditionKind::all && c.kind != sim::ConditionKind::any) {
            return Truth::yes;
        }
        if (c.parts.empty()) {
            return turned(false);
        }
        // "Not all" is "one of them not", and the other way round.
        const bool any = (c.kind == sim::ConditionKind::any) != negated;
        const Truth decides = any ? Truth::yes : Truth::no;
        Truth out = any ? Truth::no : Truth::yes;
        for (const Condition& part : c.parts) {
            const Truth t = can(part, negated);
            if (t == decides) {
                return decides;
            }
            out = t == Truth::unknown ? t : out;
        }
        return out;
    }
    // Whether an order of the map gives the goal as reached: one of a goal or an event that is there for these answers
    // and can come.
    [[nodiscard]] bool given(const std::string& goal) const {
        const auto reaches = [&](const Effect& e) {
            return e.kind == sim::CampaignOrderKind::end_goal && e.state == sim::GoalState::reached && e.ref == goal;
        };
        const auto gives = [&](const std::vector<Effect>& list) { return std::ranges::any_of(list, reaches); };
        const auto of_goal = [&](const Goal& g) {
            return gives(g.then) && there(g) != Truth::no && !never_.goals.contains(g.id);
        };
        const auto of_trigger = [&](const Trigger& t) {
            return gives(t.then) && there(t) != Truth::no && can(t.when) != Truth::no;
        };
        return gives(map_.at_start) || std::ranges::any_of(answers_, [&](const Effect* e) { return reaches(*e); }) ||
               std::ranges::any_of(map_.goals, of_goal) || std::ranges::any_of(map_.triggers, of_trigger);
    }
    static bool wins(const Effect& e) {
        return e.kind == sim::CampaignOrderKind::end_map && e.text != sim::kMissionLost;
    }
    static bool ends_well(const std::vector<Effect>& list) { return std::ranges::any_of(list, wins); }
    [[nodiscard]] Truth reached(const Goal& g) const {
        return never_.goals.contains(g.id) ? Truth::no : given(g.id) ? Truth::yes : can(g.when);
    }

    const Campaign& c_;
    const Map& map_;
    KnownAnswers known_;
    std::set<std::string> heard_{};       // the talks that can come
    std::vector<const Effect*> answers_;  // what the answers of them can order
    std::set<std::string> gone_{};        // goals that are not there
    NeverComes never_{};                  // those and the ones that cannot be reached, and the events
};

class StartChecker {
public:
    StartChecker(const Campaign& c, std::string_view file, std::vector<Problem>& problems, FilesFrom from)
        : c_(c), start_(c.open), file_(file), problems_(problems), saved_(from == FilesFrom::save) {}

    void run() {
        own_race();
        for (const Station& s : c_.stations) {
            station_ = s.id;
            for (const auto* pages : {&s.ending.epilogue, &s.map.briefing}) {
                for (const Page& p : *pages) {
                    asked(p.when);
                }
            }
            for (const auto* lines : {&s.map.result_lines, &s.ending.card_lines}) {
                for (const CardLine& l : *lines) {
                    asked(l.when);
                }
            }
            for (const Step& step : s.sequence.steps) {
                asked(step.when);
            }
            for (const Way& way : ways_of(s)) {
                asked(*way.when);
            }
            if (s.kind == StationKind::map) {
                map(s);
            }
        }
        station_.clear();
        for (const Scene& s : c_.scenes) {
            for (const TalkLine& l : s.talk) {
                asked(l.when);
            }
            for (const SceneAnswer& a : s.answers) {
                asked(a.needs);
                for (const TalkLine& l : a.reply) {
                    asked(l.when);
                }
            }
        }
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
        const std::string_view name = to_string(option), field = option == StartOption::players ? "others" : name;
        if (!start_.at(option).said()) {
            tell(s.line, std::format("\"{}\" is \"as_chosen\" here, but \"choices\" has no \"{}\"", field, name),
                 std::format("\"{}\" ist hier \"as_chosen\", aber \"choices\" hat kein \"{}\"", field, name));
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
        const Open& size = start_.at(StartOption::size);
        const std::vector<int> sizes =
            m.as_chosen[static_cast<std::size_t>(StartOption::size)] ? size.values : std::vector<int>{m.size};
        const auto written = sim::galaxy_options_from(options_for(c_, m));
        for (const int one : sizes) {
            const auto galaxy = static_cast<std::uint8_t>(one);
            const int most = sim::most_empires(galaxy, written);
            const int least = m.seed ? most : std::min(most, least_room(galaxy));
            if (fewest > most) {
                tell(s.line,
                     std::format("{} empires do not fit into a galaxy of size {}, it holds {}", fewest, one, most),
                     std::format("{} Reiche passen nicht in eine Galaxie der Größe {}, sie fasst {}", fewest, one,
                                 most));
            } else if (fewest > least) {
                tell(s.line,
                     std::format("{} empires do not fit into a galaxy of size {} with every rule in \"open\": it may "
                                 "hold only {}",
                                 fewest, one, least),
                     std::format("{} Reiche passen nicht mit jeder Regel in \"open\" in eine Galaxie der Größe {}: "
                                 "Sie fasst vielleicht nur {}",
                                 fewest, one, least));
            }
        }
    }
    // The fewest empires a galaxy of this size holds on a map without a seed, whatever open rules the player takes.
    [[nodiscard]] int least_room(std::uint8_t size) {
        if (!room_) {
            std::vector<std::string> rules = c_.rule_options;
            std::erase_if(rules, [](const std::string& id) { return !changes_galaxy(id); });
            const auto holds = [](const std::vector<std::string>& ids) {  // over all sizes
                int sum = 0;
                for (std::uint8_t one = 0; one < sim::kGalaxySizeCount; ++one) {
                    sum += sim::most_empires(one, sim::galaxy_options_from(ids));
                }
                return sum;
            };
            for (const sim::GalaxySetting& setting : sim::galaxy_settings()) {
                const bool open = std::ranges::any_of(setting.steps, [&](const sim::GalaxySettingStep& step) {
                    return !step.id.empty() && rule_is_open(c_, step.id);
                });
                std::vector<std::string> fewest = rules;
                for (std::size_t step = 0; open && step < setting.count; ++step) {
                    if (!setting.steps.at(step).id.empty() && !rule_is_open(c_, setting.steps.at(step).id)) {
                        continue;
                    }
                    std::vector<std::string> other = rules;
                    sim::set_galaxy_setting(other, setting, step);
                    if (holds(other) < holds(fewest)) {
                        fewest = std::move(other);
                    }
                }
                rules = std::move(fewest);
            }
            // Those that are no step of a setting (the dense cluster of stars), on or off.
            for (const sim::RuleOptionDef& d : sim::rule_option_registry()) {
                const std::string id{d.id};
                if (sim::galaxy_setting_of(id) != nullptr || !changes_galaxy(id) || !rule_is_open(c_, id)) {
                    continue;
                }
                std::vector<std::string> other = rules;
                if (std::erase(other, id) == 0) {
                    other.push_back(id);
                }
                if (holds(other) < holds(rules)) {
                    rules = std::move(other);
                }
            }
            room_ = sim::galaxy_options_from(rules);
        }
        return sim::most_empires(size, *room_);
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
                 "with \"3-\" (the log file of the program has it)",
                 "das Volk ist wählbar, und die Heimatplaneten richten sich danach: Diese Karte braucht den "
                 "Fingerabdruck, "
                 "der mit \"3-\" beginnt (er steht in der Logdatei des Programms)");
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
        // The window of the rules takes no two that exclude each other. A save is past that: its rules were taken once.
        if (!saved_ && (start_.open_rules_all || !start_.open_rules.empty())) {
            std::set<std::string> told;
            const auto fits = [&](const std::vector<std::string>& rules) {
                const auto taken =
                    sim::validate_rule_options(sim::rule_option_registry(), sim::RuleMode::remake, rules);
                if (!taken && told.insert(taken.error()).second) {
                    tell(start_.rules_line,
                         std::format("the player may change the rules (\"open\"), so they must fit together: {}",
                                     taken.error()),
                         std::format("der Spieler darf die Regeln ändern (\"open\"), darum müssen sie zusammenpassen: "
                                     "{}",
                                     taken.error()));
                }
            };
            fits(c_.rule_options);
            for (const Station& s : c_.stations) {
                if (s.map.seed) {
                    fits(options_for(c_, s.map));
                }
            }
        }
        const auto fixed = std::ranges::find_if(c_.stations, [](const Station& s) { return s.map.seed.has_value(); });
        if (fixed == c_.stations.end()) {
            return;
        }
        for (const std::string& id : start_.open_rules) {
            if (changes_galaxy(id)) {
                tell(start_.rules_line,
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

    void winnable(const Station& s, int race, const KnownAnswers& known) {
        if (!c_.script.empty()) {
            return;  // a script may reach the goal or end the map
        }
        const WaysToWin ways(c_, s.map, known);
        const std::string en = race_name(race, false), de = race_name(race, true);
        // A saved game plays one race, and it goes on also when another one could not win.
        if (ways.closed != nullptr) {
            tell(ways.closed->line, std::format("{} can never reach the goal {}", en, ways.closed->id),
                 std::format("{} kann das Ziel {} nie erreichen", de, ways.closed->id), saved_ || !ways.lost());
        } else if (ways.lost()) {
            tell(s.line, std::format("{} has no required goal here", en),
                 std::format("{} hat hier kein Ziel, das den Sieg bringt", de), saved_);
        } else if (!(ways.required && ways.sure) && ways.order != Truth::yes) {
            tell(s.line, std::format("whether {} can win here hangs on its picks or on another choice", en),
                 std::format("ob {} hier siegen kann, hängt von den Eigenschaften oder einer anderen Wahl ab", de),
                 true);
        }
    }

    // The results the orders of a map give, but for a defeat.
    std::set<std::string> results_of(const Map& m, const KnownAnswers& known) const {
        std::set<std::string> out;
        const auto take = [&](const Effect& e) {
            if (e.kind == sim::CampaignOrderKind::end_map && e.text != sim::kMissionLost) {
                out.insert(e.text);
            }
        };
        const auto look = [&](const std::vector<Effect>& list) { std::ranges::for_each(list, take); };
        look(m.at_start);
        for (const Effect* const e : answer_orders(c_, m, known)) {
            take(*e);
        }
        for (const Goal& g : m.goals) {
            if (truth_of(c_, g.only_if, known) != Truth::no) {
                look(g.then);
            }
        }
        for (const Trigger& t : m.triggers) {
            if (truth_of(c_, t.only_if, known) != Truth::no) {
                look(t.then);
            }
        }
        return out;
    }

    // A story that stops because no way fits: `result` = after which end of the map.
    void stops(std::uint32_t line, const std::string& result, std::string en, std::string de) {
        const std::size_t before = problems_.size();
        tell(line, std::move(en), std::move(de));
        if (problems_.size() > before) {
            problems_.back().fault = Fault::no_way_fits;
            problems_.back().values = {result};
        }
    }

    // From a map or a sequence a link must lead on whatever happened, for each result that has links at all.
    void leads_on(const Station& s, int race, const KnownAnswers& known) {
        std::set<std::string> results, given;  // `given` = by an order of the map, and named by no link
        if (s.kind == StationKind::map) {
            results.insert(std::string{sim::kMissionWon});
            for (const Link& l : s.links) {
                if (!l.on.empty() && l.on != sim::kMissionLost) {
                    results.insert(l.on);
                }
            }
            for (const std::string& result : results_of(s.map, known)) {
                if (results.insert(result).second) {
                    given.insert(result);
                }
            }
        } else {
            results.insert(std::string{});
        }
        // Whether each link is open and whether that hangs on the story: worked out once, for the answers of a map can
        // give thousands of results.
        std::vector<std::pair<Truth, bool>> fits;
        for (const Link& l : s.links) {
            ++worked_out;
            fits.emplace_back(truth_of(c_, l.when, known), asks_story(l.when));
        }
        for (const std::string& result : results) {
            const Link* open = nullptr;    // the last one that hangs on the story
            const Link* unsure = nullptr;  // the last one that hangs on the difficulty or another answer
            bool led = false;
            for (std::size_t i = 0; i < s.links.size(); ++i) {
                const Link& l = s.links[i];
                if (!l.on.empty() && l.on != result) {
                    continue;
                }
                const auto [t, story] = fits[i];
                led = led || t == Truth::yes;
                open = t == Truth::unknown && story ? &l : open;
                unsure = t == Truth::unknown ? &l : unsure;
            }
            if (led) {
                continue;
            }
            if (open == nullptr && !given.contains(result)) {
                open = unsure;
            }
            if (open != nullptr) {
                if (stops_.insert(open).second) {  // not once more for every race
                    stops(open->line, result,
                          "when no \"when\" of these links is true, the story stops here: put a last link without "
                          "\"when\" behind them",
                          "trifft kein \"when\" dieser Wege zu, hört die Geschichte hier auf: Setze einen letzten Weg "
                          "ohne \"when\" dahinter");
                }
            } else if (given.contains(result) && unsure != nullptr) {
                // Only a warning: such a campaign opened before. A set of its own, so that it hides no mistake.
                if (restarts_.insert(unsure).second) {
                    tell(unsure->line,
                         "when no \"when\" of these links is true, the map starts again: put a last link without "
                         "\"when\" behind them",
                         "trifft kein \"when\" dieser Wege zu, beginnt die Karte von vorn: Setze einen letzten Weg "
                         "ohne \"when\" dahinter",
                         true);
                }
            } else if (given.contains(result)) {
                if (!room_for(problems_, true)) {
                    continue;  // a map can have thousands of results, and each sentence is made of new
                }
                // On the race alone it was never a mistake: older campaigns stay playable.
                tell(s.line,
                     std::format("for {} no link is sure to lead on after the result \"{}\": the map would start again",
                                 race_name(race, false), result),
                     std::format("für {} führt nach dem Ergebnis \"{}\" nicht sicher ein Weg weiter: Die Karte begänne "
                                 "von vorn",
                                 race_name(race, true), result),
                     true);
            } else if (result.empty()) {
                stops(s.line, result, std::format("no link leads on for {}", race_name(race, false)),
                      std::format("für {} führt kein Weg weiter", race_name(race, true)));
            } else {
                stops(s.line, result,
                      std::format("no link leads on for {} after the result \"{}\"", race_name(race, false), result),
                      std::format("für {} führt nach dem Ergebnis \"{}\" kein Weg weiter", race_name(race, true),
                                  result));
            }
        }
    }

    // The way of one race through the chart: on every map something wins, and from there it goes on.
    void walk(int race) {
        const KnownAnswers known{.race = race};
        std::set<std::string> seen;
        std::vector<std::string> open = first_stations(c_, known);
        while (!open.empty()) {
            const std::string at = std::move(open.back());
            open.pop_back();
            const Station* const s = c_.station(at);
            if (!seen.insert(at).second || s == nullptr || s->kind == StationKind::ending) {
                continue;
            }
            station_ = s->id;
            if (s->kind == StationKind::map) {
                winnable(*s, race, known);
            }
            if (s->kind != StationKind::fork) {
                leads_on(*s, race, known);
            }
            for (const Way& way : ways_of(*s)) {
                if (truth_of(c_, *way.when, known) != Truth::no) {
                    open.emplace_back(way.to);
                }
            }
        }
    }

    const Campaign& c_;
    const StartRules& start_;
    std::string_view file_;
    std::vector<Problem>& problems_;
    bool saved_;  // the files of a saved game
    std::string station_{};
    std::set<StartOption> used_{};
    std::set<const Link*> stops_{};             // those told as the end of the story
    std::set<const Link*> restarts_{};          // those told as the map starting again
    std::optional<sim::GalaxyOptions> room_{};  // with the open rules that leave the least room
};

}  // namespace

std::size_t links_worked_out() noexcept {
    return worked_out;
}

std::string lost_map(const Campaign& settled, Level level) {
    if (!settled.script.empty()) {
        return {};  // see winnable()
    }
    std::set<std::string> seen;
    std::vector<std::string> open{settled.start};
    const std::vector<const Station*> first = first_maps(settled, settled.start);
    while (!open.empty()) {
        const Station* const s = settled.station(open.back());
        open.pop_back();
        if (s == nullptr || !seen.insert(s->id).second) {
            continue;
        }
        // The difficulty may be another one on a later map.
        const bool same_level = std::ranges::find(first, s) != first.end() || !settled.level_changes;
        if (s->kind == StationKind::map &&
            WaysToWin(settled, s->map, {.level = same_level ? std::optional{level} : std::nullopt}).lost()) {
            return s->id;
        }
        for (const Way& way : ways_of(*s)) {
            open.emplace_back(way.to);
        }
    }
    return {};
}

void check_start(const Campaign& campaign, std::string_view file, std::vector<Problem>& problems, FilesFrom from) {
    StartChecker{campaign, file, problems, from}.run();
}

}  // namespace openmoo2::campaign
