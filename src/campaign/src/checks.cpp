// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The checks of a campaign that need the whole file, the keys of its texts, and the rules of a map for the simulation.
#include "checks.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <limits>
#include <map>
#include <set>
#include <utility>

#include "openmoo2/campaign/bag.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/research.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"

namespace openmoo2::campaign {
namespace {

using sim::CampaignOrderKind;
using sim::ConditionKind;

template <class T>
int index_of(const std::vector<T>& list, std::string_view id) noexcept {
    const auto found = std::ranges::find(list, id, &T::id);
    return found == list.end() ? -1 : static_cast<int>(found - list.begin());
}

class Checker {
public:
    Checker(const Campaign& c, std::string_view file, std::vector<Problem>& problems, FilesFrom from)
        : c_(c), file_(file), problems_(problems), saved_(from == FilesFrom::save) {}

    void run() {
        once(c_.variables, {"variable", "die Variable"});
        once(c_.stations, {"station", "die Station"});
        once(c_.scenes, {"scene", "die Szene"});
        for (const Scene& s : c_.scenes) {
            for (const TalkLine& l : s.talk) {
                story(l.when);
            }
            answers(s);
        }
        for (const Station& s : c_.stations) {
            station_ = s.id;
            if (s.kind == StationKind::map) {
                map(s);
            }
            between_maps(s);
        }
        station_.clear();
        never_shown();
        const Station* first = c_.station(c_.start);
        if (first == nullptr) {
            problem(c_.start_line, Fault::no_such_station, {c_.start});
        }
        for (const Link& way : c_.start_ways) {
            if (c_.station(way.to) == nullptr) {
                problem(way.line, Fault::no_such_station, {way.to});
            }
        }
        if (problems_.empty() || std::ranges::all_of(problems_, &Problem::warning)) {
            chart();
            bring_from_nowhere();
        }
        if (std::ranges::all_of(problems_, &Problem::warning)) {
            // Strict for a save, too (#1410): these parts are as old as their checks, so no older save can hold them.
            check_start(c_, file_, problems_, saved_ ? FilesFrom::save : FilesFrom::author);
        }
    }

private:
    // Only somebody who writes the file by hand can make this one.
    void both(std::uint32_t line, std::string en, std::string de) {
        if (room_for(problems_, false)) {
            problems_.push_back({.file = std::string{file_},
                                 .line = line,
                                 .station = station_,
                                 .text = std::move(en),
                                 .text_de = std::move(de)});
        }
    }

    // One that the author can cause in the editor, too: the sentence stands in fault_words.cpp.
    void problem(std::uint32_t line, Fault fault, std::vector<std::string> values, bool warning = false) {
        if (room_for(problems_, warning)) {
            problems_.push_back(numbered(fault, std::move(values), std::string{file_}, line, station_, warning));
        }
    }

    template <class T>
    void once(const std::vector<T>& list, What what) {
        std::set<std::string_view> seen;
        for (const T& e : list) {
            if (!seen.insert(e.id).second) {
                both(e.line, std::format("there are two of the {} {}: every \"id\" stands only once", what.en, e.id),
                     std::format("{} {} gibt es zweimal: Jede \"id\" steht nur einmal da", what.de, e.id));
            }
        }
    }

    // What holds for the answers of a scene wherever it is shown: the talk ends.
    void answers(const Scene& s) {
        once(s.answers, {"answer", "die Antwort"});
        const auto later = [&](const std::string& id, std::uint32_t line) {
            if (const Scene* const next = c_.scene(id); next == nullptr) {
                problem(line, Fault::no_such_scene, {id});
            } else if (next <= &s) {  // they stand in one list
                problem(line, Fault::answer_goes_back, {s.id, id});
            }
        };
        for (const SceneAnswer& a : s.answers) {
            for (const TalkLine& l : a.reply) {
                story(l.when);
            }
            if (!a.to.empty()) {
                later(a.to, a.line);
            }
            for (const Effect& e : a.then) {
                if (e.kind == CampaignOrderKind::show_scene) {
                    later(e.ref, e.line);
                }
            }
        }
        if (!s.answers.empty() &&
            std::ranges::none_of(s.answers, [](const SceneAnswer& a) { return a.needs.empty() && !a.again; })) {
            problem(s.line, Fault::no_last_answer, {s.id});
        }
    }

    // ---- names inside a map ----
    void empire(const Map& m, const std::string& id, std::uint32_t line) {
        if (index_of(m.empires, id) < 0) {
            problem(line, Fault::no_such_empire, {id});
        }
    }
    void place(const Map& m, const std::string& id, std::uint32_t line) {
        if (index_of(m.places, id) < 0) {
            problem(line, Fault::no_such_place, {id});
        }
    }
    void goal(const Map& m, const std::string& id, std::uint32_t line) {
        if (index_of(m.goals, id) < 0) {
            problem(line, Fault::no_such_goal, {id});
        }
    }
    void variable(const std::string& id, bool counter, std::uint32_t line) {
        const int at = index_of(c_.variables, id);
        if (at < 0) {
            problem(line, Fault::no_such_variable, {id});
        } else if (c_.variables[static_cast<std::size_t>(at)].counter != counter) {
            both(line,
                 std::format("the variable {} is a {}, not a {}", id, counter ? "flag" : "counter",
                             counter ? "counter" : "flag"),
                 std::format("die Variable {} ist {}, nicht {}", id,
                             counter ? "ein Schalter (\"flag\")" : "ein Zähler (\"counter\")",
                             counter ? "ein Zähler (\"counter\")" : "ein Schalter (\"flag\")"));
        }
    }

    void ship_group(const std::string& id, std::uint32_t line) {
        if (std::ranges::find(groups_, id) == groups_.end()) {
            problem(line, Fault::no_such_group, {id});
        }
    }
    // Who sends a raid instead of an empire (#2928). An empire of an older campaign may have the word as its id.
    static bool raiders(const Map& m, std::string_view who) {
        return (who == kInvaders || who == kMonsters) && index_of(m.empires, who) < 0;
    }
    // Ships for an empire or of a raid: the design, and who may be held.
    void ships(const Map& m, const Effect& e) {
        if (const int design = index_of(m.designs, e.design); design < 0) {
            problem(e.line, Fault::no_such_design, {e.design});
        } else {
            using Kind = sim::CampaignDesign::Kind;
            const Kind kind = m.designs[static_cast<std::size_t>(design)].parts.kind;
            const bool raid = raiders(m, e.who);
            if (raid ? kind != (e.who == kInvaders ? Kind::invader : Kind::beast)
                     : kind == Kind::invader || kind == Kind::beast) {
                problem(e.line, Fault::raid_side, {e.design});
            }
        }
        if (e.hold && e.ref.empty()) {
            both(e.line, "\"hold\" needs a \"group\": the order \"free\" names it",
                 "\"hold\" braucht eine \"group\": Der Befehl \"free\" nennt sie");
        }
        if (e.hold && empire_number(m, e.who) == 0) {
            problem(e.line, Fault::hold_of_human, {});
        }
    }
    // The empires of the computer: no race and no banner twice. What the player may choose himself is looked at in
    // start_checks.cpp.
    void given_empires(const Map& m) {
        std::set<int> races, banners;
        if (const Open& race = c_.open.at(StartOption::race); race.values.size() == 1 && !race.allows(kOwnRace)) {
            races.insert(c_.race);
        }
        if (!c_.open.at(StartOption::banner).asked()) {
            banners.insert(c_.banner);
        }
        for (const Empire& e : m.empires) {
            if (e.id == kInvaders || e.id == kMonsters) {
                problem(e.line, Fault::empire_word, {e.id}, saved_);  // there it stays an empire
            }
            if (e.race >= 0 && !races.insert(e.race).second) {
                problem(e.line, Fault::race_taken, {std::to_string(e.race), e.id});
            }
            if (e.banner >= 0 && !banners.insert(e.banner).second) {
                problem(e.line, Fault::banner_taken, {std::to_string(e.banner), e.id});
            }
        }
    }

    // A required goal that waits for a technology which is locked by name, and which nothing on the map frees or gives.
    void locked_technologies(const Map& m) {
        const ResearchLimits limits = research_on(c_, m);
        const auto human = std::ranges::find(m.empires, true, &Empire::human);
        std::set<int> comes;  // freed or given by something, or known at the start
        const auto look = [&](const std::vector<Effect>& list) {
            for (const Effect& e : list) {
                if ((e.kind == CampaignOrderKind::lock_technology && !e.hold) ||
                    e.kind == CampaignOrderKind::give_technology) {
                    comes.insert(e.number);
                }
            }
        };
        look(m.at_start);
        look(m.answer_effects);
        for (const Goal& g : m.goals) {
            look(g.then);
        }
        for (const Trigger& t : m.triggers) {
            look(t.then);
        }
        if (human == m.empires.end() || !c_.script.empty() || (m.bring.technologies && !limits.locked)) {
            return;
        }
        comes.insert(human->knows.begin(), human->knows.end());
        for (const Goal& g : m.goals) {
            const Condition& when = g.when;
            if (g.required && when.asks == Asks::game && when.kind == ConditionKind::technology &&
                when.who == human->id && locked_by_name(limits, when.number) && !comes.contains(when.number) &&
                room_for(problems_, true)) {
                problems_.push_back(
                    {.warning = true,
                     .file = std::string{file_},
                     .line = g.line,
                     .station = station_,
                     .text = std::format(
                         "the goal {} waits for the technology {}, which is locked here, and nothing frees it "
                         "(\"allow\") or gives it",
                         g.id, when.number),
                     .text_de = std::format(
                         "das Ziel {} wartet auf die Technologie {}, die hier gesperrt ist, und nichts gibt sie "
                         "frei (\"allow\") oder her",
                         g.id, when.number)});
            }
        }
    }

    // One star is one place, else it would need two names.
    void stars_once(const Map& m) {
        std::map<int, std::string_view> taken;
        for (const Place& p : m.places) {
            if (const auto [at, fresh] = taken.emplace(p.star, p.id); !fresh) {
                problem(p.line, Fault::star_taken, {p.id, std::to_string(p.star), std::string{at->second}},
                        saved_);  // the last name stays
            }
        }
    }

    void condition(const Map& m, const Condition& c) {
        if (c.asks != Asks::game) {
            return;  // start_checks.cpp
        }
        if (!c.who.empty()) {
            empire(m, c.who, c.line);
        }
        if (!c.whom.empty()) {
            empire(m, c.whom, c.line);
            if (c.whom == c.who) {
                problem(c.line, Fault::same_empire_twice, {c.who});
            }
        }
        if (!c.place.empty()) {
            place(m, c.place, c.line);
        }
        const bool group = c.kind == ConditionKind::group_alive || c.kind == ConditionKind::group_lost ||
                           c.kind == ConditionKind::group_at;
        if (group) {
            ship_group(c.ref, c.line);
        } else if (c.kind == ConditionKind::goal || c.kind == ConditionKind::since_goal) {
            goal(m, c.ref, c.line);
        } else if (c.kind == ConditionKind::since_event && index_of(m.triggers, c.ref) < 0) {
            problem(c.line, Fault::no_such_event, {c.ref});
        } else if (c.kind == ConditionKind::since_scene && c_.scene(c.ref) == nullptr) {
            problem(c.line, Fault::no_such_scene, {c.ref});
        } else if (c.kind == ConditionKind::since_scene && c_.script.empty() && !shown_here_.contains(c.ref)) {
            problem(c.line, Fault::scene_not_here, {c.ref}, true);  // a script could show it
        } else if (c.kind == ConditionKind::asked_for && index_of(m.empires, c.who) >= 0 &&
                   empire_number(m, c.who) != 0) {
            both(c.line, "\"asked_for\" is about whom the player talks to: \"who\" is the player's own empire",
                 "\"asked_for\" fragt, mit wem der Spieler spricht: \"who\" ist das Reich des Spielers");
        } else if (c.kind == ConditionKind::flag || c.kind == ConditionKind::counter) {
            variable(c.ref, c.kind == ConditionKind::counter, c.line);
        }
        for (const Condition& part : c.parts) {
            condition(m, part);
        }
    }

    void effects(const Map& m, const std::vector<Effect>& list) {
        for (const Effect& e : list) {
            if (!e.who.empty() && !(e.kind == CampaignOrderKind::create_ships && raiders(m, e.who))) {
                empire(m, e.who, e.line);
            }
            if (!e.whom.empty()) {
                empire(m, e.whom, e.line);
                if (e.whom == e.who) {
                    problem(e.line, Fault::same_empire_twice, {e.who});
                }
            }
            if (!e.place.empty()) {
                place(m, e.place, e.line);
            }
            switch (e.kind) {
                case CampaignOrderKind::create_ships:
                    ships(m, e);
                    break;
                case CampaignOrderKind::show_scene:
                    if (c_.scene(e.ref) == nullptr) {
                        problem(e.line, Fault::no_such_scene, {e.ref});
                    }
                    break;
                case CampaignOrderKind::remove_group:
                case CampaignOrderKind::hold_group:
                    ship_group(e.ref, e.line);
                    break;
                case CampaignOrderKind::show_goal:
                case CampaignOrderKind::end_goal:
                    goal(m, e.ref, e.line);
                    break;
                case CampaignOrderKind::set_flag:
                case CampaignOrderKind::add:
                    variable(e.ref, e.kind == CampaignOrderKind::add, e.line);
                    break;
                case CampaignOrderKind::end_map:
                    results_.insert(e.text);
                    ends_well_ = ends_well_ || e.text != sim::kMissionLost;
                    break;
                default:
                    break;
            }
        }
    }

    // A scene that is shown on a map, or between two of them (null): every empire that speaks is there, and an answer
    // finds what it asks for and changes.
    void scene(const Map* m, const Scene& s) {
        std::set<std::string_view> told;
        const auto speak = [&](const std::vector<TalkLine>& lines) {
            for (const TalkLine& l : lines) {
                if (!l.by.empire.empty() && (m == nullptr || index_of(m->empires, l.by.empire) < 0) &&
                    told.insert(l.by.empire).second) {
                    problem(l.line, m == nullptr ? Fault::speaker_between_maps : Fault::speaker_not_on_map,
                            {l.by.empire, s.id});
                }
            }
        };
        speak(s.talk);
        for (const SceneAnswer& a : s.answers) {
            speak(a.reply);
            if (m != nullptr) {
                for (const Condition& c : a.needs) {
                    condition(*m, c);
                }
                effects(*m, a.then);
                continue;
            }
            story(a.needs);
            changes(a.then);
            const bool map_only =
                std::ranges::any_of(a.needs, asks_map) || std::ranges::any_of(a.then, [](const Effect& e) {
                    return e.kind != CampaignOrderKind::set_flag && e.kind != CampaignOrderKind::add;
                });
            if (map_only) {
                problem(a.line, Fault::answer_between_maps, {s.id});
            }
        }
    }
    // Whether the condition can be answered only while a map runs.
    static bool asks_map(const Condition& c) {
        using enum ConditionKind;
        if (c.asks != Asks::game || c.kind == flag || c.kind == counter || c.kind == difficulty) {
            return false;
        }
        const bool group = c.kind == all || c.kind == any || c.kind == negation || c.kind == some;
        return !group || std::ranges::any_of(c.parts, asks_map);
    }
    // Whether it comes true only when the player talks to somebody.
    static bool waits_for_talk(const Condition& c) {
        using enum ConditionKind;
        if (c.kind == all) {
            return std::ranges::any_of(c.parts, waits_for_talk);
        }
        return c.kind == any || c.kind == some ? !c.parts.empty() && std::ranges::all_of(c.parts, waits_for_talk)
                                               : c.asks == Asks::game && c.kind == asked_for;
    }
    // The only required goal of a map: with it the map is won. Null = there is none, or more than one.
    static const Goal* winning_goal(const Map& m) {
        const auto first = std::ranges::find_if(m.goals, &Goal::required);
        return first != m.goals.end() && std::ranges::count_if(m.goals, &Goal::required) == 1 ? &*first : nullptr;
    }
    // Whether it comes true only some turns after this goal.
    static bool waits_for_goal(const Condition& c, std::string_view id) {
        using enum ConditionKind;
        const auto part = [id](const Condition& p) { return waits_for_goal(p, id); };
        if (c.asks != Asks::game) {
            return false;
        }
        switch (c.kind) {
            case all:
                return std::ranges::any_of(c.parts, part);
            case any:
                return !c.parts.empty() && std::ranges::all_of(c.parts, part);
            case some:  // too few are left without them
                return std::ssize(c.parts) - std::ranges::count_if(c.parts, part) < std::ranges::min(c.amount.values);
            default:
                return c.kind == since_goal && c.ref == id && std::ranges::max(c.amount.values) > 0;
        }
    }
    // Only a warning: who plays on after the victory sees it (#2436).
    void after_victory(const Map& m) {
        const Goal* const wins = winning_goal(m);
        const auto look = [&](const auto& list) {
            for (const auto& part : list) {
                if (wins != nullptr && part.id != wins->id && waits_for_goal(part.when, wins->id)) {
                    problem(part.line, Fault::waits_for_victory, {}, true);
                }
            }
        };
        look(m.goals);
        look(m.failures);
        look(m.triggers);
    }
    // Only a warning: nothing is wrong with the game then.
    void never_shown() {
        std::set<std::size_t> shown;
        for (const Station& s : c_.stations) {
            const std::vector<std::size_t> here = scenes_of(c_, s);
            shown.insert(here.begin(), here.end());
        }
        for (std::size_t i = 0; i < c_.scenes.size(); ++i) {
            if (!shown.contains(i)) {
                problem(c_.scenes[i].line, Fault::scene_never_shown, {c_.scenes[i].id}, true);
            }
        }
    }

    // "No ship lost", or no more than there was at the start: on a level without "hold_turns" that is reached before
    // anything could happen. Only a warning.
    void true_at_once(const std::string& id, std::uint32_t line, const Condition& when, const Number& hold) {
        constexpr std::int64_t kWhole = 100;  // per cent
        bool none = false, enough = false;
        for (std::size_t i = 0; i < kLevels; ++i) {
            const bool at_once = hold.values[i] <= 1;
            none = none || (at_once && only_from_start(when));
            enough = enough || (at_once && when.of_start && when.amount.values[i] <= kWhole);
        }
        if (none || enough) {
            problem(line, none ? Fault::true_at_once : Fault::start_is_enough, {id}, true);
        }
    }

    // Whether `lost` comes true at the latest when the goal `not kept` cannot be reached any more.
    static bool asks_the_same(const Condition& lost, const Condition& kept) {
        if (lost.kind == ConditionKind::any) {
            return std::ranges::any_of(lost.parts, [&](const Condition& part) { return asks_the_same(part, kept); });
        }
        bool in_time = true;
        for (std::size_t i = 0; i < kLevels; ++i) {
            in_time = in_time && lost.amount.values[i] <= kept.amount.values[i];
        }
        return lost.asks == Asks::game && lost.kind == kept.kind && lost.who == kept.who && lost.whom == kept.whom &&
               lost.place == kept.place && lost.hull == kept.hull && in_time;
    }
    // A required goal "lose no ship" that nothing ends after the first loss: the map goes on and cannot be won by it.
    void never_again(const Map& m, const Goal& g) {
        const bool ends = std::ranges::all_of(g.until_turn.values, [](std::int64_t turn) { return turn > 0; });
        if (!g.required || ends || !only_from_start(g.when)) {
            return;
        }
        const Condition& kept = g.when.parts.front();
        const bool lost =
            std::ranges::any_of(m.failures, [&](const Failure& f) { return asks_the_same(f.when, kept); }) ||
            std::ranges::any_of(m.triggers, [&](const Trigger& t) {
                return asks_the_same(t.when, kept) && std::ranges::any_of(t.then, [&](const Effect& e) {
                           return e.kind == CampaignOrderKind::end_map ||
                                  (e.kind == CampaignOrderKind::end_goal && e.ref == g.id);
                       });
            });
        if (!lost) {
            problem(g.line, Fault::never_again, {g.id}, true);
        }
    }

    // A flag, a counter, a goal, the difficulty or time passed since something has no sentence of the game: without
    // "text" the player reads only that there is a condition. Only a warning.
    void without_words(const std::string& id, std::uint32_t line, const std::string& text, const Condition& when) {
        const auto unsaid = [](const auto& self, const Condition& c) -> bool {
            if (c.asks == Asks::game &&
                (c.kind == ConditionKind::flag || c.kind == ConditionKind::counter || c.kind == ConditionKind::goal ||
                 c.kind == ConditionKind::difficulty || c.kind == ConditionKind::since_event ||
                 c.kind == ConditionKind::since_goal || c.kind == ConditionKind::since_scene)) {
                return true;
            }
            return std::ranges::any_of(c.parts, [&](const Condition& part) { return self(self, part); });
        };
        if (text.empty() && unsaid(unsaid, when)) {
            problem(line, Fault::no_own_words, {id}, true);
        }
    }

    // ---- parts of a map that wait for each other ----
    // The events and goals that can come; the names point into the map.
    struct CanCome {
        std::set<std::string_view> events{}, goals{};
    };
    // The event or goal a condition waits for; null = for something else.
    static const std::set<std::string_view>* waits_for(const CanCome& known, const Condition& c) {
        const bool goal = c.kind == ConditionKind::since_goal ||
                          (c.kind == ConditionKind::goal && c.state == sim::GoalState::reached);
        return c.asks != Asks::game                   ? nullptr
               : c.kind == ConditionKind::since_event ? &known.events
               : goal                                 ? &known.goals
                                                      : nullptr;
    }
    // Whether the condition can come true when only these can; in doubt it can.
    static bool can_hold(const CanCome& known, const Condition& c) {
        const auto part = [&](const Condition& p) { return can_hold(known, p); };
        if (c.asks != Asks::game) {
            return true;
        }
        switch (c.kind) {
            case ConditionKind::all:
                return std::ranges::all_of(c.parts, part);
            case ConditionKind::any:
                return c.parts.empty() || std::ranges::any_of(c.parts, part);
            case ConditionKind::some:
                return std::ranges::count_if(c.parts, part) >= std::ranges::min(c.amount.values);
            default: {
                const std::set<std::string_view>* list = waits_for(known, c);
                return list == nullptr || list->contains(c.ref);
            }
        }
    }
    // What the condition waits for and what can never come; behind a "not" nothing is waited for.
    static void blocked_by(const CanCome& known, const Condition& c,
                           std::vector<std::pair<bool, std::string_view>>& out) {
        if (c.kind == ConditionKind::negation) {
            return;
        }
        if (const std::set<std::string_view>* list = waits_for(known, c); list != nullptr && !list->contains(c.ref)) {
            out.emplace_back(list == &known.goals, c.ref);
        }
        for (const Condition& p : c.parts) {
            blocked_by(known, p, out);
        }
    }
    // Only a warning: such a map can be played, but its author waits for something that never comes.
    void circles(const Map& m) {
        CanCome known;
        const bool script = !c_.script.empty();  // it may end any goal
        const auto ends = [&](const std::vector<Effect>& list) {
            for (const Effect& e : list) {
                if (e.kind == CampaignOrderKind::end_goal && e.state == sim::GoalState::reached) {
                    known.goals.insert(e.ref);
                }
            }
        };
        ends(m.at_start);
        for (const std::size_t shown : scenes_on(c_, m)) {
            for (const SceneAnswer& a : c_.scenes[shown].answers) {
                ends(a.then);
            }
        }
        // More and more can come, until nothing new does.
        for (std::size_t before = kMaxConditions + 1; before != known.events.size() + known.goals.size();) {
            before = known.events.size() + known.goals.size();
            for (const Trigger& t : m.triggers) {
                if (!known.events.contains(t.id) && can_hold(known, t.when)) {
                    known.events.insert(t.id);
                    ends(t.then);
                }
            }
            for (const Goal& g : m.goals) {
                if (!known.goals.contains(g.id) && (script || can_hold(known, g.when))) {
                    known.goals.insert(g.id);
                    ends(g.then);
                }
            }
        }
        if (known.events.size() >= m.triggers.size() && known.goals.size() >= m.goals.size()) {
            return;  // the usual case
        }
        using Part = std::pair<bool, std::string_view>;  // whether it is a goal, and its id
        std::map<Part, std::vector<Part>> waits;
        for (const Trigger& t : m.triggers) {
            if (!known.events.contains(t.id)) {
                blocked_by(known, t.when, waits[{false, t.id}]);
            }
        }
        for (const Goal& g : m.goals) {
            if (!known.goals.contains(g.id)) {
                blocked_by(known, g.when, waits[{true, g.id}]);
            }
        }
        // Told where the circle is, not at what only waits for something in it.
        const auto told = [&](const Part& part, std::uint32_t line) {
            std::set<Part> seen;
            std::vector<Part> todo{part};
            while (!todo.empty() && !seen.contains(part)) {
                const Part at = todo.back();
                todo.pop_back();
                const auto next = waits.find(at);
                for (const Part& p : next != waits.end() ? next->second : std::vector<Part>{}) {
                    if (seen.insert(p).second) {
                        todo.push_back(p);
                    }
                }
            }
            if (waits.contains(part) && seen.contains(part)) {
                problem(line, Fault::waits_in_circle, {std::string{part.second}}, true);
            }
        };
        for (const Goal& g : m.goals) {
            told({true, g.id}, g.line);
        }
        for (const Trigger& t : m.triggers) {
            told({false, t.id}, t.line);
        }
    }

    // A goal or an event that ends the map as a defeat. The page behind it has a plain sentence of the game then: what
    // has happened only the author can say, with a line of the page or a word right before it (#3048).
    void untold_defeats(const Map& m) {
        if (std::ranges::any_of(m.result_lines, [](const CardLine& l) { return l.on == sim::kMissionLost; })) {
            return;
        }
        const auto look = [&](const auto& part) {
            const auto is = [&](auto of) { return std::ranges::any_of(part.then, of); };
            if (is([](const Effect& e) {
                    return e.kind == CampaignOrderKind::end_map && e.text == sim::kMissionLost;
                }) &&
                !is([](const Effect& e) {
                    return e.kind == CampaignOrderKind::message || e.kind == CampaignOrderKind::show_scene;
                })) {
                problem(part.line, Fault::defeat_untold, {part.id}, true);
            }
        };
        std::ranges::for_each(m.goals, look);
        std::ranges::for_each(m.triggers, look);
    }

    // Whether the effect ends the map, itself or by a goal it reaches; `seen` = the goals looked at, each once.
    static bool ends_map(const Map& m, const Effect& e, std::set<std::string_view>& seen) {
        if (e.kind != CampaignOrderKind::end_goal) {
            return e.kind == CampaignOrderKind::end_map;
        }
        const int at = index_of(m.goals, e.ref);
        return e.state == sim::GoalState::reached && at >= 0 && seen.insert(e.ref).second &&
               std::ranges::any_of(m.goals[static_cast<std::size_t>(at)].then,
                                   [&](const Effect& next) { return ends_map(m, next, seen); });
    }

    // The names in the steps of the guide.
    void guide(const Map& m) {
        once(m.guide.steps, {"step of the guide", "den Schritt der Anleitung"});
        for (const GuideStep& s : m.guide.steps) {
            for (const GuidePlace& p : s.way) {
                if (!p.place.empty()) {
                    place(m, p.place, p.line);
                }
                if (!p.group.empty()) {
                    ship_group(p.group, p.line);
                }
                if (!p.who.empty()) {
                    empire(m, p.who, p.line);
                }
            }
            for (const std::string& at : {s.place, s.look_at}) {
                if (!at.empty()) {
                    place(m, at, s.line);
                }
            }
            if (!s.group.empty()) {
                ship_group(s.group, s.line);
            }
            if (!s.who.empty()) {
                empire(m, s.who, s.line);
            }
            for (const Condition& c : s.when) {
                condition(m, c);
            }
        }
    }

    // ---- a map and its links ----
    void map(const Station& s) {
        const Map& m = s.map;
        results_ = {std::string{sim::kMissionWon}, std::string{sim::kMissionLost}};
        ends_well_ = false;
        once(m.empires, {"empire", "das Reich"});
        once(m.places, {"place", "den Ort"});
        once(m.goals, {"goal", "das Ziel"});
        once(m.failures, {"failure", "den Eintrag von \"failures\""});
        once(m.triggers, {"event", "das Ereignis"});
        once(m.designs, {"design", "den Entwurf"});
        if (const auto& ships = m.bring.ships; ships && !ships->reserve.empty()) {
            const int d = index_of(m.designs, ships->reserve);
            if (d < 0) {
                problem(ships->reserve_line, Fault::no_such_design, {ships->reserve});
            } else if (m.designs[static_cast<std::size_t>(d)].parts.raids()) {
                problem(ships->reserve_line, Fault::raid_side, {ships->reserve});
            } else if (m.designs[static_cast<std::size_t>(d)].parts.hull > ships->max_hull) {
                both(ships->reserve_line, "the reserve design exceeds max_hull",
                     "Der Reserveentwurf überschreitet max_hull");
            }
        }
        groups_ = ship_groups(m);
        if (groups_.size() > kMaxGroups) {
            both(s.line, std::format("more than {} groups of ships on one map", kMaxGroups),
                 std::format("mehr als {} Gruppen von Schiffen auf einer Karte", kMaxGroups));
        }
        shown_here_.clear();
        for (const std::size_t shown : scenes_on(c_, m)) {
            shown_here_.insert(c_.scenes[shown].id);
        }
        given_empires(m);
        stars_once(m);
        if (const auto humans = std::ranges::count(m.empires, true, &Empire::human); humans != 1) {
            both(s.line, std::format("a map has one empire with \"control\": \"human\", not {}", humans),
                 std::format("eine Karte hat ein Reich mit \"control\": \"human\", nicht {}", humans));
        }
        if (!m.seed && !m.places.empty()) {
            problem(m.places.front().line, Fault::place_without_galaxy, {});
        }
        if (!m.seed && !m.fingerprint.empty()) {
            both(s.line, "a map with \"seed\": \"random\" is another one every time, so it has no \"fingerprint\"",
                 "eine Karte mit \"seed\": \"random\" ist jedes Mal eine andere, darum hat sie kein \"fingerprint\"");
        }
        locked_technologies(m);
        effects(m, m.at_start);
        for (const Effect& e : m.at_start) {
            // Only a warning: a game that was saved with such a campaign goes on.
            if (std::set<std::string_view> seen; ends_map(m, e, seen)) {
                problem(e.line, Fault::ends_at_once, {}, true);
            }
        }
        for (const Goal& g : m.goals) {
            without_words(g.id, g.line, g.text, g.when);  // a hidden one is shown when it is reached
            condition(m, g.when);
            true_at_once(g.id, g.line, g.when, g.hold_turns);
            never_again(m, g);
            effects(m, g.then);
        }
        for (const Failure& f : m.failures) {
            without_words(f.id, f.line, f.text, f.when);
            condition(m, f.when);
            true_at_once(f.id, f.line, f.when, f.hold_turns);
        }
        for (const Trigger& t : m.triggers) {
            condition(m, t.when);
            effects(m, t.then);
            if (waits_for_talk(t.when)) {
                problem(t.line, Fault::asked_for_alone, {}, true);
            }
        }
        circles(m);
        after_victory(m);
        if (!m.first_scene.empty() && c_.scene(m.first_scene) == nullptr) {
            problem(m.first_scene_line, Fault::no_such_scene, {m.first_scene});
        }
        for (const std::size_t shown : scenes_on(c_, m)) {
            scene(&m, c_.scenes[shown]);
        }
        guide(m);
        const bool required = std::ranges::any_of(m.goals, &Goal::required);
        // What a script does cannot be read out of the file: with one these are no mistakes.
        const bool script = !c_.script.empty();
        if (!required && !m.usual_victory_wins && !ends_well_ && !script) {
            problem(s.line, Fault::nothing_wins, {});
        }
        bool won = false;
        for (const Link& l : s.links) {
            won = won || l.on.empty() || l.on == sim::kMissionWon;
            if (!l.on.empty() && !results_.contains(l.on) && !script) {
                problem(l.line, Fault::no_such_result, {l.on});
            }
        }
        for (const CardLine& l : m.result_lines) {
            if (!l.on.empty() && !results_.contains(l.on) && !script) {
                problem(l.line, Fault::line_without_result, {l.on}, true);
            }
        }
        if (!won) {
            problem(s.line, Fault::victory_leads_nowhere, {});
        }
        untold_defeats(m);
        for (const std::string& r : results_) {
            const bool led = std::ranges::any_of(s.links, [&](const Link& l) { return l.on.empty() || l.on == r; });
            if (!led && r != sim::kMissionLost && r != sim::kMissionWon) {
                problem(s.line, Fault::result_leads_nowhere, {r});
            }
        }
    }

    // What stands outside of a map: the variables, and where the ways lead.
    void between_maps(const Station& s) {
        const auto pages = [&](const auto& list) {
            for (const auto& p : list) {
                story(p.when);
            }
        };
        pages(s.map.briefing);
        pages(s.ending.epilogue);
        pages(s.map.result_lines);
        pages(s.ending.card_lines);
        pages(s.sequence.steps);
        for (const Step& step : s.sequence.steps) {
            if (step.kind == StepKind::scene && c_.scene(step.scene) == nullptr) {
                problem(step.line, Fault::no_such_scene, {step.scene});
            }
        }
        if (s.kind == StationKind::sequence) {
            for (const std::size_t shown : scenes_of(c_, s)) {
                scene(nullptr, c_.scenes[shown]);
            }
        }
        changes(s.sequence.then);
        once(s.fork.options, {"option", "die Möglichkeit"});
        for (const ForkOption& o : s.fork.options) {
            changes(o.then);
        }
        for (const Way& way : ways_of(s)) {
            story(*way.when);
            if (c_.station(way.to) == nullptr) {
                problem(way.line, Fault::no_such_station, {std::string{way.to}});
            }
        }
        never_taken(s.links);
    }
    // The variables of conditions that no map answers.
    void story(const std::vector<Condition>& list) {
        for (const Condition& c : list) {
            if (c.asks == Asks::game && (c.kind == ConditionKind::flag || c.kind == ConditionKind::counter)) {
                variable(c.ref, c.kind == ConditionKind::counter, c.line);
            }
            story(c.parts);
        }
    }
    void changes(const std::vector<Effect>& list) {
        for (const Effect& e : list) {
            if (e.kind == CampaignOrderKind::set_flag || e.kind == CampaignOrderKind::add) {
                variable(e.ref, e.kind == CampaignOrderKind::add, e.line);
            }
        }
    }

    // A link behind one that fits whenever it does. Only a warning: the campaign can be played, also a saved one. A
    // link with "when" may be gone for a race, so it hides nothing.
    void never_taken(const std::vector<Link>& links) {
        for (auto l = links.begin(); l != links.end(); ++l) {
            const auto first = std::find_if(links.begin(), l, [&](const Link& e) {
                return e.when.empty() && (e.on == l->on || (e.on.empty() && l->on != sim::kMissionLost));
            });
            if (first != l) {
                problem(l->line, Fault::link_never_taken, {l->to, first->to}, true);
            }
        }
    }

    // ---- the chart: no circle, nothing that is never reached ----
    void chart() {
        std::vector<int> mark(c_.stations.size(), 0);  // 0 not seen, 1 on the way, 2 done
        std::vector<std::vector<Way>> ways;
        for (const Station& s : c_.stations) {
            ways.push_back(ways_of(s));
        }
        std::vector<std::size_t> finished;
        bool round = chart_from(c_.start, ways, mark, finished);
        for (const Link& way : c_.start_ways) {
            round = round || chart_from(way.to, ways, mark, finished);
        }
        if (!round) {
            leader_paths(ways, finished);
        }
        for (std::size_t i = 0; !round && i < mark.size(); ++i) {
            if (mark[i] == 0) {
                station_ = c_.stations[i].id;
                problem(c_.stations[i].line, Fault::never_reached, {c_.stations[i].id}, true);
            }
        }
        station_.clear();
    }

    // Visit each station after its predecessors. Remember one possible earlier map per leader, even across scenes.
    void leader_paths(const std::vector<std::vector<Way>>& ways, const std::vector<std::size_t>& finished) {
        using Earlier = std::array<const Station*, sim::kLeaderSlotCount>;
        std::vector<Earlier> before(c_.stations.size(), Earlier{});
        for (auto it = finished.rbegin(); it != finished.rend(); ++it) {
            const Station& s = c_.stations[*it];
            Earlier& earlier = before[*it];
            if (s.kind == StationKind::map) {
                station_ = s.id;
                const Map& m = s.map;
                std::set<int> held(m.reserved_leaders.begin(), m.reserved_leaders.end());
                std::set<int> story = held;
                const auto look = [&](const std::vector<Effect>& effects, bool start = false) {
                    for (const Effect& e : effects) {
                        if (e.kind == CampaignOrderKind::give_leader) {
                            story.insert(e.number);
                            held.erase(e.number);
                        } else if (e.kind == CampaignOrderKind::lock_leader) {
                            if (!e.hold) {
                                held.erase(e.number);
                            } else {
                                story.insert(e.number);
                                if (start) {
                                    held.insert(e.number);
                                }
                            }
                        }
                    }
                };
                look(m.at_start, true);
                look(m.answer_effects);
                for (const Goal& g : m.goals) {
                    look(g.then);
                }
                for (const Trigger& t : m.triggers) {
                    look(t.then);
                }
                const auto& bring = m.bring.leaders;
                const bool takes = bring && (!bring->choose || std::ranges::max(bring->choose->values) > 0);
                for (std::size_t i = 0; i < earlier.size(); ++i) {
                    const int id = static_cast<int>(i);
                    if (earlier[i] && story.contains(id)) {
                        problem(s.line, Fault::leader_earlier, {std::to_string(id), earlier[i]->id}, true);
                        if (takes) {
                            problem(m.bring.line, Fault::leader_brought, {std::to_string(id)}, true);
                        }
                    }
                    if (!held.contains(id)) {
                        earlier[i] = &s;
                    }
                }
            }
            for (const Way& way : ways[*it]) {
                Earlier& next = before[static_cast<std::size_t>(index_of(c_.stations, way.to))];
                for (std::size_t i = 0; i < earlier.size(); ++i) {
                    if (earlier[i]) {
                        next[i] = earlier[i];
                    }
                }
            }
        }
    }

    // Whether ships come to this map on some level on which neither it nor a later map takes leaders (#2886).
    [[nodiscard]] bool officers_stay(const Station& s) const {
        const Bring& bring = s.map.bring;
        for (std::size_t i = 0; i < kLevels; ++i) {
            const auto level = static_cast<Level>(i);
            const bool leaders = bring.leaders && (!bring.leaders->choose || bring.leaders->choose->at(level) > 0);
            if (c_.open.levels[i] && bring.ships && bring.ships->choose.at(level) > 0 && !leaders &&
                !taken_behind(c_, s.id, level).leaders) {
                return true;
            }
        }
        return false;
    }

    // Something is to come along into a map that no way from another map leads to. Only a warning: the lower bound of
    // the money gives something there all the same.
    void bring_from_nowhere() {
        std::set<std::string_view> behind;  // the stations behind a map
        std::vector<const Station*> open;
        const auto follow = [&](const Station& from) {
            for (const Way& way : ways_of(from)) {
                const Station* const next = c_.station(way.to);
                if (next != nullptr && behind.insert(next->id).second) {
                    open.push_back(next);
                }
            }
        };
        for (const Station& s : c_.stations) {
            if (s.kind == StationKind::map) {
                follow(s);
            }
        }
        while (!open.empty()) {
            const Station& s = *open.back();
            open.pop_back();
            follow(s);
        }
        for (const Station& s : c_.stations) {
            const auto& ships = s.map.bring.ships;
            const bool reserve = ships && std::ranges::any_of(ships->at_least.values, [](auto n) { return n > 0; });
            if (!s.map.bring.nothing() && !behind.contains(s.id) && !reserve) {
                station_ = s.id;
                problem(s.map.bring.line, Fault::nothing_to_bring, {}, true);
            } else if (ships && c_.open.levels[static_cast<std::size_t>(Level::hard)] &&
                       ships->choose.at(Level::hard) > 0 && !ships->at_least.at(Level::hard)) {
                station_ = s.id;
                problem(s.map.bring.line, Fault::no_reserve, {}, true);
            }
            if (ships && behind.contains(s.id) && officers_stay(s)) {
                station_ = s.id;
                problem(s.map.bring.line, Fault::officers_stay, {}, true);
            }
        }
        station_.clear();
    }

    // Everything that is reached from a first station; true = a circle was found.
    bool chart_from(const std::string& start, const std::vector<std::vector<Way>>& ways, std::vector<int>& mark,
                    std::vector<std::size_t>& finished) {
        // An own stack instead of recursion: the number of links to follow.
        std::vector<std::pair<int, std::size_t>> way{{index_of(c_.stations, start), 0}};
        int& first = mark[static_cast<std::size_t>(way.front().first)];
        if (first != 0) {
            return false;
        }
        first = 1;
        while (!way.empty()) {
            const int at = way.back().first;
            const std::vector<Way>& links = ways[static_cast<std::size_t>(at)];
            if (way.back().second >= links.size()) {
                mark[static_cast<std::size_t>(at)] = 2;
                finished.push_back(static_cast<std::size_t>(at));
                way.pop_back();
                continue;
            }
            const Way& link = links[way.back().second++];
            const int next = index_of(c_.stations, link.to);
            int& seen = mark[static_cast<std::size_t>(next)];
            if (seen == 1) {
                station_ = c_.stations[static_cast<std::size_t>(at)].id;
                problem(link.line, Fault::circle, {std::string{link.to}});
                station_.clear();
                return true;
            }
            if (seen == 0) {
                seen = 1;
                way.emplace_back(next, 0);
            }
        }
        return false;
    }

    const Campaign& c_;
    std::string_view file_;
    std::vector<Problem>& problems_;
    bool saved_;  // the files of a saved game (FilesFrom)
    std::string station_{};
    std::set<std::string> results_{};  // of the map that is checked
    bool ends_well_ = false;           // an effect "end_map" of it gives another result than "lost"
    std::vector<std::string> groups_{};
    std::set<std::string, std::less<>> shown_here_{};  // the scenes of the map that is looked at
};

// ---- the rules of a map ----

class Resolver {
public:
    Resolver(const Campaign& c, const Map& m, Level level) : c_(c), m_(m), level_(level), groups_(ship_groups(m)) {
        for (const Goal& g : m.goals) {
            keep_base(g.when);
        }
        for (const Failure& f : m.failures) {
            keep_base(f.when);
        }
        for (const Trigger& t : m.triggers) {
            keep_base(t.when);
        }
        for (const GuideStep& s : m.guide.steps) {
            for (const Condition& when : s.when) {
                keep_base(when);
            }
        }
        for (const std::size_t scene : scenes_on(c, m)) {
            for (const SceneAnswer& a : c.scenes[scene].answers) {
                for (const Condition& needed : a.needs) {
                    keep_base(needed);
                }
            }
        }
    }

    sim::Mission mission() const {
        sim::Mission out;
        out.human = 0;
        out.difficulty = static_cast<int>(level_);
        out.usual_victory_wins = m_.usual_victory_wins;
        for (const Variable& v : c_.variables) {
            out.variables.push_back({.min = v.min, .max = v.max});
        }
        out.groups = static_cast<int>(groups_.size());
        if (const auto& ships = m_.bring.ships) {
            out.arrival_group = group(ships->group);
            out.reserve_design = index_of(m_.designs, ships->reserve);
        }
        out.scenes = static_cast<int>(c_.scenes.size());
        for (const Design& d : m_.designs) {
            out.designs.push_back(d.parts);
        }
        out.at_start = orders(m_.at_start);
        for (const Goal& g : m_.goals) {
            out.goals.push_back({.required = g.required,
                                 .hidden = g.hidden,
                                 .when = condition(g.when),
                                 .hold_turns = g.hold_turns.at(level_),
                                 .until_turn = g.until_turn.at(level_),
                                 .points = g.points.at(level_),
                                 .then = orders(g.then)});
        }
        for (const Failure& f : m_.failures) {
            out.failures.push_back({.when = condition(f.when), .hold_turns = f.hold_turns.at(level_)});
        }
        for (const Trigger& t : m_.triggers) {
            out.triggers.push_back(
                {.when = condition(t.when), .repeat_every = t.repeat_every.at(level_), .then = orders(t.then)});
        }
        out.bases = bases_;
        out.counts = counts_;
        out.turns_kept = turns_kept_;
        out.asks_kept = asks_kept_;
        out.may_play_on = m_.play_on.value_or(c_.play_on);
        out.first_scene = m_.first_scene.empty() ? -1 : index_of(c_.scenes, m_.first_scene);
        for (const std::size_t scene : scenes_on(c_, m_)) {
            if (!c_.scenes[scene].answers.empty()) {
                out.talks.resize(c_.scenes.size());
                out.talks[scene] = talk(c_.scenes[scene]);
            }
        }
        return out;
    }

    sim::MissionCondition condition(const Condition& c) const {
        sim::MissionCondition out;
        if (c.asks != Asks::game) {
            // Decided at the start: an empty group is never true for the simulation, and "not" of it always.
            if (c.asks == Asks::always) {
                out.kind = ConditionKind::negation;
                out.parts.emplace_back();
            }
            return out;
        }
        out.kind = c.kind;
        out.who = empire_number(m_, c.who);
        out.whom = empire_number(m_, c.whom);
        out.star = place_star(m_, c.place);
        out.number = c.number;
        out.also = c.also;
        out.hull = c.hull;
        out.index = c.kind == ConditionKind::goal || c.kind == ConditionKind::since_goal ? index_of(m_.goals, c.ref)
                    : c.kind == ConditionKind::since_event                               ? index_of(m_.triggers, c.ref)
                    : c.kind == ConditionKind::since_scene                               ? index_of(c_.scenes, c.ref)
                    : c.kind == ConditionKind::group_alive || c.kind == ConditionKind::group_lost ||
                            c.kind == ConditionKind::group_at
                        ? group(c.ref)
                        : index_of(c_.variables, c.ref);
        out.amount = c.amount.at(level_);
        out.of_start = c.of_start;
        out.since_start = c.since_start;
        out.base = c.of_start || c.since_start ? base_of(out) : -1;
        out.state = c.state;
        out.treaty = c.treaty;
        for (const Condition& part : c.parts) {
            out.parts.push_back(condition(part));
        }
        return out;
    }

private:
    // The numbers of the start that conditions of the map ask for, each once; and whether one asks for the counts.
    [[nodiscard]] int base_of(const sim::MissionCondition& c) const {
        const auto found = std::ranges::find_if(bases_, [&c](const sim::MissionCondition& b) {
            return b.kind == c.kind && b.who == c.who && b.star == c.star;
        });
        return found == bases_.end() ? -1 : static_cast<int>(found - bases_.begin());
    }
    void keep_base(const Condition& c) {
        for (const Condition& part : c.parts) {
            keep_base(part);
        }
        counts_ = counts_ || (c.asks == Asks::game && sim::counts_from_start(c.kind));
        turns_kept_ = turns_kept_ || (c.asks == Asks::game &&
                                      (c.kind == ConditionKind::since_goal || c.kind == ConditionKind::since_scene));
        asks_kept_ = asks_kept_ || (c.asks == Asks::game && c.kind == ConditionKind::asked_for);
        if (c.of_start || c.since_start) {
            const sim::MissionCondition asked = condition(c);
            if (asked.base < 0) {
                bases_.push_back({.kind = asked.kind, .who = asked.who, .star = asked.star});
            }
        }
    }

    std::vector<sim::CampaignOrder> orders(const std::vector<Effect>& list) const {
        std::vector<sim::CampaignOrder> out;
        for (const Effect& e : list) {
            const bool of_goal = e.kind == CampaignOrderKind::show_goal || e.kind == CampaignOrderKind::end_goal;
            if (of_goal && std::ranges::find(m_.left_out_goals, e.ref) != m_.left_out_goals.end()) {
                continue;  // an answer of a scene names a goal that is not for this race
            }
            const bool of_group = e.kind == CampaignOrderKind::create_ships ||
                                  e.kind == CampaignOrderKind::remove_group || e.kind == CampaignOrderKind::hold_group;
            out.push_back(
                {.kind = e.kind,
                 .who = empire_number(m_, e.who),
                 .whom = empire_number(m_, e.whom),
                 .star = place_star(m_, e.place),
                 .orbit = e.orbit,
                 .index = of_goal                                      ? index_of(m_.goals, e.ref)
                          : of_group                                   ? group(e.ref)
                          : e.kind == CampaignOrderKind::show_scene    ? index_of(c_.scenes, e.ref)
                          : e.kind == CampaignOrderKind::change_planet ? e.size
                                                                       : index_of(c_.variables, e.ref),
                 .number = e.kind == CampaignOrderKind::create_ships ? index_of(m_.designs, e.design) : e.number,
                 .amount = e.amount.at(level_),
                 .hold = e.hold,
                 .state = e.state,
                 .treaty = e.treaty,
                 .text = e.text});
        }
        return out;
    }

    // The answers of a scene, and the empires that speak in it.
    sim::MissionTalk talk(const Scene& s) const {
        sim::MissionTalk out;
        for (const TalkLine& l : s.talk) {
            const int empire = l.by.empire.empty() ? -1 : empire_number(m_, l.by.empire);
            if (empire >= 0 && std::ranges::find(out.speakers, empire) == out.speakers.end()) {
                out.speakers.push_back(empire);
            }
        }
        for (const SceneAnswer& a : s.answers) {
            sim::MissionAnswer answer{
                .again = a.again, .to = a.to.empty() ? -1 : index_of(c_.scenes, a.to), .then = orders(a.then)};
            for (const Condition& needed : a.needs) {
                answer.needs.push_back(condition(needed));
            }
            out.answers.push_back(std::move(answer));
        }
        return out;
    }

    int group(const std::string& id) const {
        const auto found = std::ranges::find(groups_, id);
        return found == groups_.end() ? -1 : static_cast<int>(found - groups_.begin());
    }

    const Campaign& c_;
    const Map& m_;
    Level level_;
    std::vector<std::string> groups_;
    std::vector<sim::MissionCondition> bases_{};
    bool counts_ = false, turns_kept_ = false, asks_kept_ = false;
};

}  // namespace

namespace {
thread_local int every_problem = 0;  // how many EveryProblem live
}  // namespace

EveryProblem::EveryProblem() noexcept {
    ++every_problem;
}
EveryProblem::~EveryProblem() {
    --every_problem;
}

bool room_for(const std::vector<Problem>& problems, bool warning) noexcept {
    if (every_problem > 0) {
        return problems.size() < EveryProblem::most;
    }
    return static_cast<std::size_t>(std::ranges::count(problems, warning, &Problem::warning)) < kMaxProblems;
}

namespace {
thread_local std::size_t compared = 0;  // names_compared()
}  // namespace

std::size_t names_compared() noexcept {
    return compared;
}

std::string_view nearest(std::string_view wrong, std::span<const std::string_view> names) {
    constexpr std::size_t kLongest = 40, kShort = 6;
    if (wrong.empty() || wrong.size() > kLongest) {
        return {};
    }
    std::size_t least = wrong.size() < kShort ? 2 : 3;  // fewer letters than this must be wrong
    std::string_view out;
    for (const std::string_view name : names) {
        if (name.size() + least <= wrong.size() || wrong.size() + least <= name.size()) {
            continue;  // more letters too many or too few than may be wrong
        }
        ++compared;
        // How many letters are to be changed, put in, taken away or changed with their neighbour: one row of the usual
        // table at a time, and the one before it.
        std::vector<std::size_t> row(name.size() + 1), before;
        for (std::size_t k = 0; k < row.size(); ++k) {
            row[k] = k;
        }
        for (std::size_t i = 0; i < wrong.size(); ++i) {
            std::vector<std::size_t> next(row.size(), i + 1);
            for (std::size_t k = 0; k < name.size(); ++k) {
                next[k + 1] = std::min(
                    {row[k] + (wrong[i] == name[k] ? std::size_t{0} : std::size_t{1}), row[k + 1] + 1, next[k] + 1});
                if (i > 0 && k > 0 && wrong[i] == name[k - 1] && wrong[i - 1] == name[k]) {
                    next[k + 1] = std::min(next[k + 1], before[k - 1] + 1);
                }
            }
            before = std::exchange(row, std::move(next));
        }
        if (row.back() < least) {
            least = row.back();
            out = name;
        }
    }
    return out;
}

void check_campaign(const Campaign& campaign, std::string_view file, std::vector<Problem>& problems, FilesFrom from) {
    Checker{campaign, file, problems, from}.run();
}

std::string lua_code(std::string_view script) {
    std::string out{script};
    const auto blank = [&out](std::size_t from, std::size_t to) {
        for (std::size_t i = from; i < to && i < out.size(); ++i) {
            out[i] = out[i] == '\n' ? '\n' : ' ';
        }
    };
    // Behind "[[" or "[==[" at `at`: the end of the long comment or text, 0 = none begins there.
    const auto long_end = [&script](std::size_t at) {
        std::size_t i = at + 1;
        while (i < script.size() && script[i] == '=') {
            ++i;
        }
        if (at >= script.size() || script[at] != '[' || i >= script.size() || script[i] != '[') {
            return std::size_t{0};
        }
        const std::string close = "]" + std::string(i - at - 1, '=') + "]";
        const std::size_t end = script.find(close, i + 1);
        return end == std::string_view::npos ? script.size() : end + close.size();
    };
    for (std::size_t i = 0; i < script.size();) {
        const char c = script[i];
        std::size_t end = i + 1;
        if (c == '-' && i + 1 < script.size() && script[i + 1] == '-') {
            end = long_end(i + 2);
            end = end != 0 ? end : std::min(script.find('\n', i), script.size());
            blank(i, end);
        } else if (c == '"' || c == '\'') {
            while (end < script.size() && script[end] != c && script[end] != '\n') {
                end += script[end] == '\\' ? std::size_t{2} : std::size_t{1};
            }
            blank(i + 1, end);
            ++end;
        } else if (const std::size_t past = long_end(i); past != 0) {
            blank(i, past);
            end = past;
        }
        i = end;
    }
    return out;
}

std::set<std::string, std::less<>> script_strings(std::string_view script) {
    std::set<std::string, std::less<>> out;
    for (std::size_t i = 0; i < script.size(); ++i) {
        const char quote = script[i];
        if (quote != '"' && quote != '\'') {
            continue;
        }
        const std::size_t from = i + 1;
        std::size_t end = from;
        while (end < script.size() && script[end] != quote && script[end] != '\n') {
            end += script[end] == '\\' ? std::size_t{2} : std::size_t{1};
        }
        if (end < script.size() && script[end] == quote) {
            out.emplace(script.substr(from, end - from));
            i = end;
        }
    }
    return out;
}

namespace {
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

// The first turn end at which the condition can be true on this level, as far as turns and counters tell: 1 when
// nothing tells, kNever when a counter does not get so far.
std::int64_t first_turn(const Campaign& c, const Condition& when, std::size_t level) {
    if (when.asks != Asks::game) {
        return 1;
    }
    const std::int64_t amount = when.amount.values[level];
    switch (when.kind) {
        case ConditionKind::turn_reached:
            return std::max<std::int64_t>(amount, 1);
        case ConditionKind::counter: {
            const int at = index_of(c.variables, when.ref);
            return at >= 0 && amount > c.variables[static_cast<std::size_t>(at)].max ? kNever : 1;
        }
        case ConditionKind::all:
        case ConditionKind::any:
        case ConditionKind::some: {
            std::vector<std::int64_t> parts;
            for (const Condition& part : when.parts) {
                parts.push_back(first_turn(c, part, level));
            }
            if (parts.empty()) {
                return 1;
            }
            std::ranges::sort(parts);
            const std::size_t needed = when.kind == ConditionKind::all ? parts.size()
                                       : when.kind == ConditionKind::any
                                           ? 1
                                           : static_cast<std::size_t>(std::clamp<std::int64_t>(
                                                 amount, 1, static_cast<std::int64_t>(parts.size())));
            return parts[needed - 1];
        }
        default:
            return 1;
    }
}

// The turn end at which the condition is true at the latest, whatever happens; kNever when nobody can say.
std::int64_t sure_turn(const Condition& when, std::size_t level) {
    if (when.asks != Asks::game) {
        return kNever;
    }
    if (when.kind == ConditionKind::turn_reached) {
        return std::max<std::int64_t>(when.amount.values[level], 1);
    }
    const bool all = when.kind == ConditionKind::all;
    if ((!all && when.kind != ConditionKind::any) || when.parts.empty()) {
        return kNever;
    }
    std::int64_t out = all ? 1 : kNever;
    for (const Condition& part : when.parts) {
        const std::int64_t turn = sure_turn(part, level);
        out = all ? std::max(out, turn) : std::min(out, turn);
    }
    return out;
}

// The last turn at whose end the map can still be won: behind it a defeat that waits for nothing but its turn has
// ended it. An event counts before the goals of its turn, an entry of "failures" behind them (evaluate_mission).
std::int64_t last_chance(const Map& m, std::size_t level) {
    std::int64_t out = kNever;
    const auto defeat = [&](const auto& part, std::int64_t more) {
        const std::int64_t turn = part.only_if.empty() ? sure_turn(part.when, level) : kNever;
        out = std::min(out, turn == kNever ? kNever : turn + more);
    };
    for (const Failure& f : m.failures) {
        defeat(f, std::max<std::int64_t>(f.hold_turns.values[level], 1) - 1);
    }
    for (const Trigger& t : m.triggers) {
        if (std::ranges::any_of(t.then, [](const Effect& e) {
                return e.kind == CampaignOrderKind::end_map && e.text == sim::kMissionLost;
            })) {
            defeat(t, -1);
        }
    }
    return out;
}

// Every list of effects of a map.
template <class F>
void each_effects(const Map& m, F&& use) {
    use(m.at_start);
    for (const Goal& g : m.goals) {
        use(g.then);
    }
    for (const Trigger& t : m.triggers) {
        use(t.then);
    }
    use(m.answer_effects);
}
}  // namespace

void check_ends(const Campaign& campaign, const std::string* script, std::string_view file,
                std::vector<Problem>& problems) {
    const std::set<std::string, std::less<>> words =
        script != nullptr ? script_strings(*script) : std::set<std::string, std::less<>>{};
    const auto warn = [&](Problem p) {
        if (room_for(problems, true)) {
            problems.push_back(std::move(p));
        }
    };
    for (const Station& s : campaign.stations) {
        if (s.kind != StationKind::map) {
            continue;
        }
        const Map& m = s.map;
        std::set<std::string_view> results{sim::kMissionWon, sim::kMissionLost};
        std::set<std::string_view> ended;  // goals that an effect reaches, whatever their "when" says
        bool ends_well = false;
        each_effects(m, [&](const std::vector<Effect>& list) {
            for (const Effect& e : list) {
                if (e.kind == CampaignOrderKind::end_map) {
                    results.insert(e.text);
                    ends_well = ends_well || e.text != sim::kMissionLost;
                } else if (e.kind == CampaignOrderKind::end_goal && e.state == sim::GoalState::reached) {
                    ended.insert(e.ref);
                }
            }
        });
        for (const Goal& g : m.goals) {
            if (ended.contains(g.id) || (script != nullptr && words.contains(g.id))) {
                continue;
            }
            struct Levels {  // on which it cannot be reached, for one reason
                std::string en{}, de{};
                void add(std::size_t level) {
                    constexpr std::array<std::string_view, kLevels> kNames{"Easy", "Normal", "Hard"};
                    constexpr std::array<std::string_view, kLevels> kGerman{"Leicht", "Normal", "Schwer"};
                    en += (en.empty() ? "" : ", ") + std::string{kNames[level]};
                    de += (de.empty() ? "" : ", ") + std::string{kGerman[level]};
                }
            };
            Levels late, high, lost;
            for (std::size_t i = 0; i < kLevels; ++i) {
                if (!campaign.open.levels[i]) {
                    continue;
                }
                const std::int64_t first = first_turn(campaign, g.when, i);
                const std::int64_t until = g.until_turn.values[i];
                const std::int64_t hold = std::max<std::int64_t>(g.hold_turns.values[i], 1);
                if (first == kNever) {
                    high.add(i);
                } else if (until > 0 && first + hold - 1 > until) {
                    late.add(i);
                } else if (script == nullptr && g.required && g.only_if.empty() && !ends_well &&
                           !m.usual_victory_wins && first + hold - 1 > last_chance(m, i)) {
                    lost.add(i);
                }
            }
            for (const auto& [fault, levels] :
                 {std::pair{Fault::goal_too_high, &high}, std::pair{Fault::goal_too_late, &late},
                  std::pair{Fault::goal_lost_before, &lost}}) {
                if (!levels->en.empty()) {
                    warn(numbered(fault, {g.id, levels->en, levels->de}, std::string{file}, g.line, s.id, true));
                }
            }
        }
        // Without a script check_campaign() tells these two as mistakes.
        if (script == nullptr) {
            continue;
        }
        const bool required = std::ranges::any_of(m.goals, &Goal::required);
        if (!required && !m.usual_victory_wins && !ends_well &&
            lua_code(*script).find("end_map") == std::string::npos) {
            warn(numbered(Fault::nothing_wins, {}, std::string{file}, s.line, s.id, true));
        }
        for (const Link& l : s.links) {
            if (!l.on.empty() && !results.contains(l.on) && !words.contains(l.on)) {
                warn(numbered(Fault::no_such_result, {l.on}, std::string{file}, l.line, s.id, true));
            }
        }
    }
}

namespace {
// Calls `use(key, line)` for the text of every message in the list.
template <class F>
void each_message(const std::vector<Effect>& list, F&& use) {
    for (const Effect& e : list) {
        if (e.kind == CampaignOrderKind::message) {
            use(e.text, e.line);
        }
    }
}

// Calls `use(key, line)` for every text of the station, in the order of the file; a key may come more than once.
template <class F>
void each_text(const Station& s, F&& use) {
    const auto of_effects = [&](const std::vector<Effect>& list) { each_message(list, use); };
    use(s.title, s.line);
    const Map& m = s.map;
    for (const Page& page : m.briefing) {
        use(page.text, s.line);
    }
    for (const Place& p : m.places) {
        use(p.name, p.line);
    }
    for (const Empire& e : m.empires) {
        use(e.ruler, e.line);
    }
    for (const Design& d : m.designs) {
        use(d.name, d.line);
    }
    of_effects(m.at_start);
    for (const Goal& g : m.goals) {
        use(g.text, g.line);
        of_effects(g.then);
    }
    for (const Failure& f : m.failures) {
        use(f.text, f.line);
    }
    for (const Trigger& t : m.triggers) {
        of_effects(t.then);
    }
    for (const GuideStep& step : m.guide.steps) {
        for (const std::string& page : step.pages) {
            use(page, step.line);
        }
        for (const GuidePlace& p : step.way) {
            use(p.text, p.line);
        }
    }
    for (const Page& page : s.ending.epilogue) {
        use(page.text, s.line);
    }
    for (const auto* lines : {&m.result_lines, &s.ending.card_lines}) {
        for (const CardLine& l : *lines) {
            use(l.text, l.line);
        }
    }
    for (const Step& step : s.sequence.steps) {
        use(step.text, step.line);
        use(step.by.name, step.line);
    }
    use(s.fork.text, s.line);
    for (const ForkOption& o : s.fork.options) {
        use(o.text, o.line);
        use(o.needs_text, o.line);
    }
}

// The same for a scene.
template <class F>
void each_text(const Scene& s, F&& use) {
    const auto lines = [&](const std::vector<TalkLine>& talk) {
        for (const TalkLine& l : talk) {
            use(l.by.name, l.line);
            use(l.text, l.line);
        }
    };
    lines(s.talk);
    for (const SceneAnswer& a : s.answers) {
        use(a.text, a.line);
        use(a.needs_text, a.line);
        lines(a.reply);
        each_message(a.then, use);
    }
}

// Collects keys, each once, with the station of the first use.
class Uses {
public:
    void add(const std::string& key, std::uint32_t line, const std::string& station) {
        if (!key.empty() && seen_.insert(key).second) {
            out.push_back({key, line, station});
        }
    }
    std::vector<TextUse> out{};

private:
    std::set<std::string> seen_{};
};
}  // namespace

std::vector<TextUse> used_texts(const Campaign& campaign) {
    Uses uses;
    for (const std::string* key : {&campaign.title, &campaign.summary, &campaign.ruler}) {
        uses.add(*key, 0, {});
    }
    for (const Variable& v : campaign.variables) {  // the names of the counters the player sees
        uses.add(v.show, v.line, {});
    }
    for (const Rank& rank : campaign.ranks) {
        uses.add(rank.name, rank.line, {});
    }
    // Each scene is read for the first station that shows it only: 200 maps may show the same 200 long ones.
    std::vector<bool> read(campaign.scenes.size(), false);
    for (const Station& s : campaign.stations) {
        const auto add = [&](const std::string& key, std::uint32_t line) { uses.add(key, line, s.id); };
        each_text(s, add);
        for (const std::size_t scene : scenes_of(campaign, s)) {
            if (!read[scene]) {
                read[scene] = true;
                each_text(campaign.scenes[scene], add);
            }
        }
    }
    for (std::size_t scene = 0; scene < campaign.scenes.size(); ++scene) {
        if (!read[scene]) {  // nothing shows it
            each_text(campaign.scenes[scene],
                      [&](const std::string& key, std::uint32_t line) { uses.add(key, line, {}); });
        }
    }
    return std::move(uses.out);
}

std::vector<TextUse> station_texts(const Station& station) {
    Uses uses;
    each_text(station, [&](const std::string& key, std::uint32_t line) { uses.add(key, line, station.id); });
    return std::move(uses.out);
}

std::vector<TextUse> scene_texts(const Scene& scene) {
    Uses uses;
    each_text(scene, [&](const std::string& key, std::uint32_t line) { uses.add(key, line, {}); });
    return std::move(uses.out);
}

namespace {
// Scenes of a campaign, each once, and those a talk in them leads to.
class SceneList {
public:
    explicit SceneList(const Campaign& campaign) : c_(campaign), seen_(campaign.scenes.size(), false) {}
    void add(std::string_view id) {
        const int at = index_of(c_.scenes, id);
        if (at >= 0 && !seen_[static_cast<std::size_t>(at)]) {
            seen_[static_cast<std::size_t>(at)] = true;
            out_.push_back(static_cast<std::size_t>(at));
        }
    }
    void effects(const std::vector<Effect>& list) {
        for (const Effect& e : list) {
            if (e.kind == CampaignOrderKind::show_scene) {
                add(e.ref);
            }
        }
    }
    std::vector<std::size_t> all() && {
        for (std::size_t i = 0; i < out_.size(); ++i) {  // it grows on the way
            for (const SceneAnswer& a : c_.scenes[out_[i]].answers) {
                add(a.to);
                effects(a.then);
            }
        }
        return std::move(out_);
    }

private:
    const Campaign& c_;
    std::vector<bool> seen_;
    std::vector<std::size_t> out_{};
};
}  // namespace

std::vector<std::size_t> scenes_on(const Campaign& campaign, const Map& map) {
    SceneList out{campaign};
    out.add(map.first_scene);
    out.effects(map.at_start);
    for (const Goal& g : map.goals) {
        out.effects(g.then);
    }
    for (const Trigger& t : map.triggers) {
        out.effects(t.then);
    }
    return std::move(out).all();
}

std::vector<std::size_t> scenes_of(const Campaign& campaign, const Station& station) {
    SceneList out{campaign};
    // Every kind by its name and no default: the limits for strangers' files count what this gives, so a new kind has
    // to say here what it shows, and in the table of design section 13 what it costs.
    switch (station.kind) {
        case StationKind::map:
            return scenes_on(campaign, station.map);
        case StationKind::sequence:
            for (const Step& step : station.sequence.steps) {
                if (step.kind == StepKind::scene) {
                    out.add(step.scene);
                }
            }
            break;
        case StationKind::ending:  // its epilogue is only its own
        case StationKind::fork:    // and so are the options
            break;
    }
    return std::move(out).all();
}

TooManyEffects fill_answer_effects(Campaign& campaign) {
    TooManyEffects over;
    std::size_t together = 0;
    for (std::size_t n = 0; n < campaign.stations.size(); ++n) {
        const Station& station = campaign.stations[n];
        Map& map = campaign.stations[n].map;
        map.answer_effects.clear();
        // Many maps can show the same scenes: without a limit a small file of a stranger costs gigabytes. Between two
        // maps nothing is kept, but the checks look through every effect once for each sequence, so they count, too.
        bool full = false;
        for (const std::size_t scene : scenes_of(campaign, station)) {
            for (const SceneAnswer& a : campaign.scenes[scene].answers) {
                if (station.kind != StationKind::map) {
                    together += a.then.size();
                    continue;
                }
                full = full || map.answer_effects.size() + a.then.size() > kMaxAnswerEffects;
                if (!full) {
                    map.answer_effects.insert(map.answer_effects.end(), a.then.begin(), a.then.end());
                }
            }
        }
        if (full) {
            over.maps.push_back(n);
        }
        together += map.answer_effects.size();
        if (together > kMaxAllAnswerEffects) {
            over.together = over.together.value_or(n);
            map.answer_effects = {};
        }
    }
    return over;
}

namespace {
std::size_t with_parts(const std::vector<Condition>& list) {
    std::size_t out = list.size();
    for (const Condition& c : list) {
        out += with_parts(c.parts);
    }
    return out;
}
}  // namespace

AnswerConditions answer_conditions(const Campaign& campaign) {
    std::vector<std::size_t> of_scene;  // counted once, for many stations can show the same scenes
    for (const Scene& scene : campaign.scenes) {
        std::size_t& n = of_scene.emplace_back(0);
        for (const SceneAnswer& a : scene.answers) {
            n += with_parts(a.needs);
        }
    }
    AnswerConditions out;
    for (std::size_t n = 0; n < campaign.stations.size(); ++n) {
        for (const std::size_t scene : scenes_of(campaign, campaign.stations[n])) {
            out.together += of_scene[scene];
        }
        if (!out.over && out.together > kMaxAllAnswerConditions) {
            out.over = n;
        }
    }
    return out;
}

std::vector<Way> ways_of(const Station& station) {
    std::vector<Way> out;
    for (const Link& l : station.links) {
        out.push_back({.to = l.to, .line = l.line, .when = &l.when});
    }
    for (const ForkOption& o : station.fork.options) {
        if (std::ranges::find(o.needs, Asks::never, &Condition::asks) != o.needs.end()) {
            continue;
        }
        out.push_back({.to = o.to, .line = o.line, .when = &o.needs});
    }
    return out;
}

std::vector<const Station*> first_maps(const Campaign& campaign, std::string_view from, const KnownAnswers& known) {
    std::vector<const Station*> out;
    std::set<std::string_view> seen{from};
    std::vector<std::string_view> open{from};
    for (std::size_t i = 0; i < open.size(); ++i) {
        const Station* const s = campaign.station(open[i]);
        if (s == nullptr || s->kind == StationKind::map) {
            if (s != nullptr) {
                out.push_back(s);
            }
            continue;
        }
        for (const Way& way : ways_of(*s)) {
            if (truth_of(campaign, *way.when, known) != Truth::no && seen.insert(way.to).second) {
                open.push_back(way.to);
            }
        }
    }
    return out;
}

int empire_number(const Map& map, std::string_view id) noexcept {
    int next = 1;
    for (const Empire& e : map.empires) {
        const int number = e.human ? 0 : next++;
        if (e.id == id) {
            return number;
        }
    }
    return -1;
}

int place_star(const Map& map, std::string_view id) noexcept {
    const int at = index_of(map.places, id);
    return at < 0 ? -1 : map.places[static_cast<std::size_t>(at)].star;
}

namespace {
// Calls `f(effect)` for every effect of the map that makes a group of ships, in the order of the file's lists.
template <class F>
void each_group_maker(const Map& map, F&& f) {
    const auto look = [&f](const std::vector<Effect>& effects) {
        for (const Effect& e : effects) {
            if (e.kind == CampaignOrderKind::create_ships && !e.ref.empty()) {
                f(e);
            }
        }
    };
    look(map.at_start);
    for (const Goal& g : map.goals) {
        look(g.then);
    }
    for (const Trigger& t : map.triggers) {
        look(t.then);
    }
    look(map.answer_effects);
}
}  // namespace

std::vector<std::string> ship_groups(const Map& map) {
    std::vector<std::string> out;
    if (map.bring.ships && !map.bring.ships->group.empty()) {
        out.push_back(map.bring.ships->group);
    }
    each_group_maker(map, [&out](const Effect& e) {
        // One more than allowed is enough for the check that refuses them.
        if (out.size() <= kMaxGroups && std::ranges::find(out, e.ref) == out.end()) {
            out.push_back(e.ref);
        }
    });
    return out;
}

const Effect* group_maker(const Map& map, std::string_view group) noexcept {
    const Effect* out = nullptr;
    each_group_maker(map, [&](const Effect& e) { out = out == nullptr && e.ref == group ? &e : out; });
    return out;
}

sim::Mission make_mission(const Campaign& campaign, const Map& map, Level level) {
    return Resolver{campaign, map, level}.mission();
}

sim::MissionCondition resolve_condition(const Campaign& campaign, const Map& map, Level level,
                                        const Condition& condition) {
    return Resolver{campaign, map, level}.condition(condition);
}

std::string check_places(const Map& map, int stars, bool german) {
    for (const Place& p : map.places) {
        if (p.star >= stars) {
            return german ? std::format("der Ort {} ist Stern {}, aber diese Galaxie hat nur die Sterne 0 bis {}", p.id,
                                        p.star, stars - 1)
                          : std::format("the place {} is star {}, but this galaxy has the stars 0 to {}", p.id, p.star,
                                        stars - 1);
        }
    }
    return {};
}

namespace {

// What "recommended" means for the generator in a map with a fixed seed, format 1.0. This list never changes: a map
// with one more or less is another galaxy. A repair that comes later is written down in
// tests/campaign/options_test.cpp, and a new version of the format may get a list of its own.
constexpr std::array<std::string_view, 7> kGeneratorRepairs{
    "fix.galaxy.generator_quirks",      "fix.galaxy.home_planet_minimum", "fix.galaxy.lone_wormhole",
    "fix.galaxy.nebula_kind_repeat",    "fix.galaxy.nebula_mark",         "fix.galaxy.neighbour_promise",
    "fix.newgame.advanced_start_lists",
};

constexpr std::string_view kSecondKind = "2-";    // before the digits of a fingerprint with wormholes and nebulae
constexpr std::string_view kWithoutHomes = "3-";  // the same without the home planets

}  // namespace

std::string map_fingerprint(const sim::TurnState& game, FingerprintKind kind) {
    constexpr int kX = 0x0F, kY = 0x11, kSize = 0x13, kClass = 0x16, kWormhole = 0x29, kOrbits = 0x4A, kNebula = 0x6F;
    constexpr int kOrbitCount = 5;
    constexpr int kPlanetFields = 0x11;  // the whole planet record without its colony
    constexpr int kHome = 0x29;          // of a player's record: the home planet
    std::set<int> homes;
    for (int p = 0; kind == FingerprintKind::without_homes && p < game.num_players; ++p) {
        homes.insert(game.players.u16(p, kHome));
    }
    Sha256 sha;
    std::string line;
    for (int s = 0; s < game.num_stars; ++s) {
        line = std::format("s {} {} {} {}", game.stars.u16(s, kX), game.stars.u16(s, kY), game.stars.u8(s, kSize),
                           game.stars.u8(s, kClass));
        if (kind != FingerprintKind::first) {
            line += std::format(" {} {}", game.stars.u8(s, kWormhole), game.stars.u8(s, kNebula));
        }
        line += '\n';
        sha.update(std::string_view{line});
        for (int o = 0; o < kOrbitCount; ++o) {
            const int planet = game.stars.i16(s, kOrbits + 2 * o);
            if (planet < 0 || planet >= game.planets.count()) {
                continue;
            }
            line = std::format("p {}", o);
            const bool home = homes.contains(planet);
            line += home ? " home" : "";
            for (int b = 2; b < kPlanetFields && !home; ++b) {
                line += std::format(" {}", game.planets.u8(planet, b));
            }
            line += '\n';
            sha.update(std::string_view{line});
        }
    }
    return std::string{kind == FingerprintKind::second          ? kSecondKind
                       : kind == FingerprintKind::without_homes ? kWithoutHomes
                                                                : std::string_view{}} +
           to_hex(sha.finish());
}

bool has_fingerprint(const sim::TurnState& game, std::string_view fingerprint) {
    return fingerprint == map_fingerprint(game, fingerprint_kind(fingerprint));
}

FingerprintKind fingerprint_kind(std::string_view text) noexcept {
    return text.starts_with(kSecondKind)     ? FingerprintKind::second
           : text.starts_with(kWithoutHomes) ? FingerprintKind::without_homes
                                             : FingerprintKind::first;
}

bool is_fingerprint(std::string_view text) noexcept {
    if (fingerprint_kind(text) != FingerprintKind::first) {
        text.remove_prefix(kSecondKind.size());
    }
    return text.size() == 64 &&
           std::ranges::all_of(text, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::span<const std::string_view> generator_repairs() noexcept {
    return kGeneratorRepairs;
}

bool changes_galaxy(std::string_view option) {
    return sim::galaxy_options_from({std::string{option}}).any();
}

std::vector<std::string> options_for(const Campaign& campaign, const Map& map) {
    if (!map.seed || !campaign.recommended_rules) {
        return campaign.rule_options;
    }
    std::vector<std::string> out = campaign.rule_options;
    std::erase_if(out, [](const std::string& id) { return changes_galaxy(id); });
    out.insert(out.end(), kGeneratorRepairs.begin(), kGeneratorRepairs.end());
    out.insert(out.end(), campaign.options_on.begin(), campaign.options_on.end());
    std::erase_if(out, [&](const std::string& id) { return std::ranges::count(campaign.options_off, id) != 0; });
    std::ranges::sort(out);
    out.erase(std::ranges::unique(out).begin(), out.end());
    return out;
}

}  // namespace openmoo2::campaign
