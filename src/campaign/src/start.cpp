// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The answers at the start of a campaign and the campaign made from them (start.hpp).
#include "openmoo2/campaign/start.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <iterator>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/custom_race.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::campaign {
namespace {

constexpr std::array<std::string_view, kStartOptions> kNames{
    "race",    "banner",     "game_level",      "size",          "age",
    "players", "tech_level", "tactical_combat", "random_events", "invaders"};
constexpr std::string_view kOwnWord = "own", kLotWord = "lot";

bool is_switch(StartOption option) noexcept {
    return option >= StartOption::tactical_combat;
}
// Whether the player, or the lot, has to say something about the option. A race that can only be an own one is asked
// for, too: its picks are the answer.
bool wants_answer(const Campaign& c, StartOption option) noexcept {
    const Open& open = c.open.at(option);
    return open.asked() || open.drawn || (option == StartOption::race && open.allows(kOwnRace));
}

// A value as the save and the command line write it, and back.
std::string value_text(StartOption option, int value) {
    if (option == StartOption::race && value == kOwnRace) {
        return std::string{kOwnWord};
    }
    if (option == StartOption::players && value == kByLot) {
        return std::string{kLotWord};
    }
    return is_switch(option) ? (value != 0 ? "true" : "false") : std::to_string(value);
}
std::optional<int> number_of(std::string_view text, int low, int high) {
    int out = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
    return text.empty() || error != std::errc{} || end != text.data() + text.size() || out < low || out > high
               ? std::nullopt
               : std::optional{out};
}
std::optional<int> value_from(StartOption option, std::string_view text) {
    if (option == StartOption::race && text == kOwnWord) {
        return kOwnRace;
    }
    if (option == StartOption::players && text == kLotWord) {
        return kByLot;
    }
    if (is_switch(option)) {
        return text == "true" ? std::optional{1} : text == "false" ? std::optional{0} : std::nullopt;
    }
    constexpr int kHighest = 12;  // what is allowed stands in the campaign
    return number_of(text, 0, option == StartOption::players ? static_cast<int>(sim::kMostPlayers) : kHighest);
}

// The 31 numbers of an own race: "2/0/1/...".
std::string picks_text(const RacePicks& picks) {
    std::string out;
    for (const std::int8_t p : picks) {
        out += out.empty() ? std::to_string(p) : std::format("/{}", p);
    }
    return out;
}
std::optional<RacePicks> picks_from(std::string_view text) {
    RacePicks out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        const std::size_t end = std::min(text.find('/'), text.size());
        const auto number = number_of(text.substr(0, end), -1, 6);
        if (!number || (i + 1 < out.size()) != (end < text.size())) {
            return std::nullopt;
        }
        out[i] = static_cast<std::int8_t>(*number);
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return out;
}

// The option a pick has in a race: the government 0 to 3, a group 0 to 3, an ability 0, 1, or -1 for the poor home.
int pick_option(const RacePicks& picks, int pick) noexcept {
    const int value = picks[static_cast<std::size_t>(pick)];
    return pick == 0 ? value / 2 : value;
}
// Whether the campaign closes this option of a pick for own races; kWholePick asks for the pick as a whole.
bool is_closed(const OwnRace& own, int pick, int option) noexcept {
    return std::ranges::any_of(own.closed, [&](const ClosedPick& c) {
        return c.pick == pick && (c.option == kWholePick || c.option == option);
    });
}

bool has(const std::vector<std::string>& list, std::string_view id) {
    return std::ranges::find(list, id) != list.end();
}

// ---- conditions ----

bool contains(const std::vector<int>& values, int value) {
    return std::ranges::find(values, value) != values.end();
}

Truth opposite(Truth t) noexcept {
    return t == Truth::unknown ? t : t == Truth::yes ? Truth::no : Truth::yes;
}
// "All" of them, or with `any` at least one; an empty group is never true, as in a map.
Truth together(const Campaign& c, const std::vector<Condition>& parts, const KnownAnswers& known, bool any) {
    Truth out = any || parts.empty() ? Truth::no : Truth::yes;
    const Truth decides = any ? Truth::yes : Truth::no;
    for (const Condition& part : parts) {
        const Truth t = truth_of(c, part, known);
        if (t == decides) {
            return decides;
        }
        out = t == Truth::unknown ? t : out;
    }
    return out;
}

// At least `amount` of them, with `yes` that are true and `open` nobody knows yet.
Truth enough(std::int64_t yes, std::int64_t open, std::int64_t amount) noexcept {
    return yes >= amount ? Truth::yes : yes + open < amount ? Truth::no : Truth::unknown;
}
Truth some_truth(const Campaign& c, const Condition& condition, const KnownAnswers& known) {
    std::int64_t yes = 0, open = 0;
    for (const Condition& part : condition.parts) {
        const Truth t = truth_of(c, part, known);
        yes += t == Truth::yes ? 1 : 0;
        open += t == Truth::unknown ? 1 : 0;
    }
    if (known.level) {
        return enough(yes, open, condition.amount.at(*known.level));
    }
    const Truth easy = enough(yes, open, condition.amount.at(Level::easy));
    const bool alike = std::ranges::all_of(condition.amount.values,
                                           [&](std::int64_t amount) { return enough(yes, open, amount) == easy; });
    return alike ? easy : Truth::unknown;
}

Truth chosen_truth(const Campaign& c, const Condition& condition, const KnownAnswers& known) {
    const auto option = static_cast<StartOption>(condition.number);
    int value = option == StartOption::race && known.race >= 0 ? known.race : -1;
    if (value < 0) {
        const Choices nothing{};
        value = value_of(c, known.choices != nullptr ? *known.choices : nothing, option);
    }
    if (value < 0 || (option == StartOption::players && value == kByLot)) {
        return Truth::unknown;
    }
    return contains(condition.values, value) ? Truth::yes : Truth::no;
}

Truth pick_truth(const Campaign& c, const Condition& condition, const KnownAnswers& known) {
    const RacePicks* picks = known.picks;
    if (picks == nullptr && known.choices != nullptr && known.choices->picks) {
        picks = &*known.choices->picks;
    }
    if (picks == nullptr) {
        // An own race never has what the campaign closes for it.
        const bool never =
            known.race == kOwnRace && condition.number != 0 && is_closed(c.open.own, condition.number, kWholePick);
        return never ? Truth::no : Truth::unknown;
    }
    const int option = pick_option(*picks, condition.number);
    const bool yes = condition.values.empty() ? option != 0 : contains(condition.values, option);
    return yes ? Truth::yes : Truth::no;
}

// Decides what asks for the answers inside a condition of a map, and takes it out: a goal "for race 5, four systems"
// becomes "four systems". What is always true or never true stays as such at the top only.
void decide(const Campaign& c, Condition& condition, const KnownAnswers& known) {
    using Kind = sim::ConditionKind;
    if (condition.asks == Asks::chosen || condition.asks == Asks::race_pick) {
        const std::uint32_t line = condition.line;
        const bool yes = truth_of(c, condition, known) == Truth::yes;
        condition = Condition{.asks = yes ? Asks::always : Asks::never, .line = line};
        return;
    }
    if (condition.asks != Asks::game || condition.parts.empty()) {
        return;
    }
    const bool negation = condition.kind == Kind::negation;
    for (Condition& part : condition.parts) {
        decide(c, part, known);
    }
    if (negation) {
        Condition& part = condition.parts.front();
        if (part.asks == Asks::always || part.asks == Asks::never) {
            condition =
                Condition{.asks = part.asks == Asks::always ? Asks::never : Asks::always, .line = condition.line};
        }
        return;
    }
    if (condition.kind == Kind::some) {
        // What is always true counts, what is never true does not: the rest must bring what is still missing.
        const auto given = std::ranges::count(condition.parts, Asks::always, &Condition::asks);
        std::erase_if(condition.parts, [](const Condition& part) { return part.asks != Asks::game; });
        for (std::int64_t& amount : condition.amount.values) {
            amount -= given;
        }
        const auto left = static_cast<std::int64_t>(condition.parts.size());
        if (const Truth t = enough(0, left, condition.amount.at(known.level.value_or(Level::normal)));
            t != Truth::unknown) {
            condition = Condition{.asks = t == Truth::yes ? Asks::always : Asks::never, .line = condition.line};
        }
        return;
    }
    const bool any = condition.kind == Kind::any;
    const Asks decides = any ? Asks::always : Asks::never, nothing = any ? Asks::never : Asks::always;
    if (std::ranges::find(condition.parts, decides, &Condition::asks) != condition.parts.end()) {
        condition = Condition{.asks = decides, .line = condition.line};
        return;
    }
    std::erase_if(condition.parts, [&](const Condition& part) { return part.asks == nothing; });
    if (condition.parts.empty()) {
        condition = Condition{.asks = nothing, .line = condition.line};
    } else if (condition.parts.size() == 1) {
        Condition only = std::move(condition.parts.front());
        condition = std::move(only);
    }
}

// ---- the campaign made from the answers ----

class Settler {
public:
    Settler(const Campaign& c, const Choices& choices, Level level)
        : c_(c), choices_(choices), known_{.race = race(), .choices = &choices, .level = level}, level_(level) {}

    Campaign run() {
        Campaign out = c_;
        if (const int race = this->race(); race >= 0) {
            out.race = race == kOwnRace ? choices_.picture : race;
            out.own_picks = race == kOwnRace ? choices_.picks : std::nullopt;
        }
        if (const int banner = value(StartOption::banner); banner >= 0) {
            out.banner = banner;
        }
        if (const int level = value(StartOption::game_level); level >= 0) {
            out.game_levels[static_cast<std::size_t>(level_)] = level;
        }
        rules(out);
        for (const Link& way : c_.start_ways) {
            if (truth_of(c_, way.when, known_) == Truth::yes) {
                out.start = way.to;
                break;
            }
        }
        // A scene stays, also without a line: effects and saves know it by its place.
        for (Scene& s : out.scenes) {
            settle_all(s.talk);
            for (SceneAnswer& a : s.answers) {
                settle_all(a.reply);
                if (!settle(a.needs)) {
                    a.needs = {Condition{.asks = Asks::never, .line = a.line}};
                }
            }
        }
        for (Station& s : out.stations) {
            if (s.kind == StationKind::map) {
                map(out, s.map);
            }
            settle_all(s.ending.epilogue);
            settle_all(s.map.result_lines);
            settle_all(s.ending.card_lines);
            settle_all(s.sequence.steps);
            fork(s.fork);
            settle_all(s.links);
        }
        out.start_ways.clear();
        const Open& players = c_.open.at(StartOption::players);
        out.secret_players = players.drawn || players.allows(kByLot);
        out.open = {};
        out.unsettled = false;
        return out;
    }

private:
    int value(StartOption option) const { return value_of(c_, choices_, option); }
    int race() const { return value_of(c_, choices_, StartOption::race); }

    void rules(Campaign& out) const {
        for (const std::string& id : choices_.rules_on) {
            std::erase(out.options_off, id);
            out.options_on.push_back(id);
        }
        for (const std::string& id : choices_.rules_off) {
            std::erase(out.options_on, id);
            out.options_off.push_back(id);
        }
        out.rule_options = chosen_rules(c_, choices_);
    }

    // Decides what the answers say about a "when" and leaves what asks for the story; false = it is never true.
    bool settle(std::vector<Condition>& when) const {
        if (const Truth all = truth_of(c_, when, known_); all != Truth::unknown) {
            when.clear();
            return all == Truth::yes;
        }
        for (Condition& c : when) {
            decide(c_, c, known_);
        }
        std::erase_if(when, [](const Condition& c) { return c.asks == Asks::always; });
        return std::ranges::find(when, Asks::never, &Condition::asks) == when.end();
    }

    // Pages or links: what is never true is taken away.
    template <class T>
    void settle_all(std::vector<T>& list) const {
        std::vector<T> kept;
        for (T& e : list) {
            if (settle(e.when)) {
                kept.push_back(std::move(e));
            }
        }
        list = std::move(kept);
    }

    // An option that is not for this race stays, closed: the player sees that there is another way.
    void fork(Fork& f) const {
        for (ForkOption& o : f.options) {
            if (!settle(o.needs)) {
                o.needs = {Condition{.asks = Asks::never, .line = o.line}};
            }
        }
    }

    // The size, the empires, and what is not there for this race.
    void map(const Campaign& out, Map& m) const {
        const auto take = [&](StartOption option, auto& field) {
            if (m.as_chosen[static_cast<std::size_t>(option)]) {
                field = static_cast<std::remove_reference_t<decltype(field)>>(value(option));
            }
        };
        take(StartOption::size, m.size);
        take(StartOption::age, m.age);
        take(StartOption::tech_level, m.tech_level);
        take(StartOption::tactical_combat, m.tactical_combat);
        take(StartOption::random_events, m.random_events);
        take(StartOption::invaders, m.invaders);
        m.as_chosen = {};
        for (Empire& e : m.empires) {
            if (!e.human && e.race == out.race && e.instead >= 0) {
                e.race = e.instead;
            }
            e.instead = -1;
        }
        // Nameless empires up to the number; a later, smaller galaxy takes as many as it holds.
        const int wanted = m.others == kOthersAsChosen ? value(StartOption::players) : m.others;
        const int most =
            sim::most_empires(static_cast<std::uint8_t>(m.size), sim::galaxy_options_from(options_for(out, m)));
        for (int n = static_cast<int>(m.empires.size()); n < std::min(wanted, most); ++n) {
            m.empires.push_back({.id = std::format("+{}", n)});  // no id an author can write
        }
        m.others = 0;
        goals(m);
        for (Failure& f : m.failures) {
            decide(c_, f.when, known_);
        }
        std::erase_if(m.failures, [&](const Failure& f) { return truth_of(c_, f.only_if, known_) != Truth::yes; });
        for (Failure& f : m.failures) {
            f.only_if.clear();
        }
        // An event that is not for this race stays and never comes: the ship groups it makes keep their names.
        for (Trigger& t : m.triggers) {
            decide(c_, t.when, known_);
            if (truth_of(c_, t.only_if, known_) != Truth::yes) {
                t.when = Condition{.asks = Asks::never, .line = t.line};
            }
            t.only_if.clear();
        }
        for (GuideStep& step : m.guide.steps) {
            for (Condition& when : step.when) {
                decide(c_, when, known_);
            }
        }
        settle_all(m.briefing);
    }

    // A goal that is not for this race is not there: nobody asks for it, no effect touches it.
    void goals(Map& m) const {
        std::vector<Goal> kept;
        std::vector<std::string> gone;
        for (Goal& g : m.goals) {
            if (truth_of(c_, g.only_if, known_) == Truth::yes) {
                g.only_if.clear();
                decide(c_, g.when, known_);
                kept.push_back(std::move(g));
                continue;
            }
            gone.push_back(g.id);
            if (std::ranges::any_of(g.then,
                                    [](const Effect& e) { return e.kind == sim::CampaignOrderKind::create_ships; })) {
                // Ship groups made here keep their names, as above.
                m.triggers.push_back({.id = "+" + g.id,
                                      .when = Condition{.asks = Asks::never, .line = g.line},
                                      .then = std::move(g.then),
                                      .line = g.line});
            }
        }
        m.goals = std::move(kept);
        m.left_out_goals = gone;
        if (gone.empty()) {
            return;
        }
        const auto forget = [&](std::vector<Effect>& list) {
            std::erase_if(list, [&](const Effect& e) {
                return (e.kind == sim::CampaignOrderKind::show_goal || e.kind == sim::CampaignOrderKind::end_goal) &&
                       has(gone, e.ref);
            });
        };
        const auto drop = [&](auto&& self, Condition& condition) -> void {
            if ((condition.kind == sim::ConditionKind::goal || condition.kind == sim::ConditionKind::since_goal) &&
                has(gone, condition.ref)) {
                condition = Condition{.asks = Asks::never, .line = condition.line};
            }
            for (Condition& part : condition.parts) {
                self(self, part);
            }
        };
        forget(m.at_start);
        for (Goal& g : m.goals) {
            forget(g.then);
            drop(drop, g.when);
            decide(c_, g.when, known_);
        }
        for (Failure& f : m.failures) {
            drop(drop, f.when);
        }
        for (Trigger& t : m.triggers) {
            forget(t.then);
            drop(drop, t.when);
        }
        for (GuideStep& step : m.guide.steps) {
            for (Condition& when : step.when) {
                drop(drop, when);
            }
        }
    }

    const Campaign& c_;
    const Choices& choices_;
    KnownAnswers known_;
    Level level_;
};

}  // namespace

std::string_view to_string(StartOption option) noexcept {
    return kNames[static_cast<std::size_t>(option) % kNames.size()];
}

std::optional<StartOption> parse_start_option(std::string_view name) noexcept {
    const auto found = std::ranges::find(kNames, name);
    return found == kNames.end() ? std::nullopt : std::optional{static_cast<StartOption>(found - kNames.begin())};
}

bool Open::allows(int value) const noexcept {
    return std::ranges::find(values, value) != values.end();
}

// ---- what is asked ----

bool asks_anything(const Campaign& campaign) noexcept {
    for (std::size_t i = 0; i < kStartOptions; ++i) {
        const auto option = static_cast<StartOption>(i);
        if (campaign.open.at(option).asked() || (option == StartOption::race && wants_answer(campaign, option))) {
            return true;
        }
    }
    return campaign.open.open_rules_all || !campaign.open.open_rules.empty();
}

namespace {
bool asks_pick(const Condition& c) noexcept {
    return c.asks == Asks::race_pick || std::ranges::any_of(c.parts, asks_pick);
}
bool any_asks_pick(const std::vector<Condition>& list) noexcept {
    return std::ranges::any_of(list, asks_pick);
}
}  // namespace

bool asks_picks(const Campaign& campaign) noexcept {
    const auto when = [](const auto& e) { return any_asks_pick(e.when); };
    if (std::ranges::any_of(campaign.start_ways, when) || std::ranges::any_of(campaign.scenes, [&](const Scene& s) {
            return std::ranges::any_of(s.talk, when) || std::ranges::any_of(s.answers, [&](const SceneAnswer& a) {
                       return any_asks_pick(a.needs) || std::ranges::any_of(a.reply, when);
                   });
        })) {
        return true;
    }
    return std::ranges::any_of(campaign.stations, [&](const Station& s) {
        const auto rule = [](const auto& e) { return asks_pick(e.when) || any_asks_pick(e.only_if); };
        const auto step = [](const GuideStep& g) { return any_asks_pick(g.when); };
        const auto option = [](const ForkOption& o) { return any_asks_pick(o.needs); };
        return std::ranges::any_of(s.links, when) || std::ranges::any_of(s.sequence.steps, when) ||
               std::ranges::any_of(s.fork.options, option) || std::ranges::any_of(s.map.briefing, when) ||
               std::ranges::any_of(s.ending.epilogue, when) || std::ranges::any_of(s.map.result_lines, when) ||
               std::ranges::any_of(s.ending.card_lines, when) || std::ranges::any_of(s.map.goals, rule) ||
               std::ranges::any_of(s.map.failures, rule) || std::ranges::any_of(s.map.triggers, rule) ||
               std::ranges::any_of(s.map.guide.steps, step);
    });
}

bool has_fixed_stars(const Campaign& campaign) noexcept {
    return std::ranges::any_of(campaign.stations, [](const Station& s) { return s.map.seed.has_value(); });
}

namespace {
// Half or three quarters of the stars (#1693) leave room for fewer empires. The authors of the campaigns before
// 2026-12-27 could not count with that, so an open number of stars does not mean them: the campaign has to name one.
bool fewer_stars(std::string_view id) noexcept {
    return id == "opt.galaxy.half_stars" || id == "opt.galaxy.three_quarter_stars";
}
}  // namespace

bool rule_is_open(const Campaign& campaign, std::string_view id) noexcept {
    if (id.starts_with("opt.newgame.race_picks_")) {
        return false;  // the campaign's author sets the number with the own race
    }
    if (fewer_stars(id) && std::ranges::none_of(campaign.open.open_rules, fewer_stars) &&
        std::ranges::none_of(campaign.rule_options, fewer_stars)) {
        return false;
    }
    if (campaign.open.open_rules_all) {
        return !(has_fixed_stars(campaign) && changes_galaxy(id));
    }
    // The ways of one rule, or the steps of one setting of the galaxy, belong together; so do "No space monsters" and
    // how many there are, which were one setting until 2026-12-27 (#1697).
    const sim::RuleChoice* const choice = sim::rule_choice_of(id);
    const auto monsters = [](const sim::GalaxySetting* s) {
        return s == sim::galaxy_setting_of("opt.galaxy.no_space_monsters") ||
               s == sim::galaxy_setting_of("opt.galaxy.more_space_monsters");
    };
    const sim::GalaxySetting* const setting = sim::galaxy_setting_of(id);
    return std::ranges::any_of(campaign.open.open_rules, [&](const std::string& open) {
        return open == id || (choice != nullptr && sim::rule_choice_of(open) == choice) ||
               (setting != nullptr && (sim::galaxy_setting_of(open) == setting ||
                                       (monsters(setting) && monsters(sim::galaxy_setting_of(open)))));
    });
}

// ---- the answers ----

Choices first_choices(const Campaign& campaign) {
    Choices out;
    for (std::size_t i = 0; i < kStartOptions; ++i) {
        const auto option = static_cast<StartOption>(i);
        if (wants_answer(campaign, option)) {
            out.set(option, campaign.open.at(option).begins);
        }
    }
    if (out.own_race()) {
        sim::CustomRace race;
        for (std::uint8_t g = 0; g < sim::kGovernments; ++g) {
            // The usual one when it is open, else the first that is.
            if (is_closed(campaign.open.own, 0, race.government)) {
                race.government = g;
            }
        }
        out.picture = campaign.open.own.pictures.empty() ? 0 : campaign.open.own.pictures.front();
        out.picks = race.to_picks();
    }
    return out;
}

int value_of(const Campaign& campaign, const Choices& choices, StartOption option) noexcept {
    if (const int chosen = choices.at(option); chosen >= 0) {
        return chosen;
    }
    if (wants_answer(campaign, option)) {
        return -1;
    }
    const Open& open = campaign.open.at(option);
    return open.said() ? open.values.front() : option == StartOption::race ? campaign.race : -1;
}

std::string check_choices(const Campaign& campaign, const Choices& choices) {
    for (std::size_t i = 0; i < kStartOptions; ++i) {
        const auto option = static_cast<StartOption>(i);
        const int value = choices.at(option);
        if (!wants_answer(campaign, option)) {
            if (value != -1) {
                return std::format("the campaign does not ask for {}", to_string(option));
            }
        } else if (const Open& open = campaign.open.at(option);
                   !open.allows(value) && !(open.drawn && value == kByLot)) {  // drawn when the run begins (check_run)
            return value == -1
                       ? std::format("the answer for {} is missing", to_string(option))
                       : std::format("{} cannot be {} in this campaign", to_string(option), value_text(option, value));
        }
    }
    const OwnRace& own = campaign.open.own;
    if (choices.own_race()) {
        if (!contains(own.pictures, choices.picture)) {
            return std::format("an own race cannot have the picture of race {} in this campaign", choices.picture);
        }
        if (!choices.picks) {
            return "the picks of the own race are missing";
        }
    } else if (choices.picture != -1) {
        return "a picture is only chosen for an own race";
    }
    if (choices.picks) {
        // Only what the window of the own race can give is one.
        if (choices.own_race() && sim::CustomRace::from_picks(*choices.picks).to_picks() != *choices.picks) {
            return "the picks of the own race are not possible";
        }
        for (int pick = 0; choices.own_race() && pick < static_cast<int>(sim::kPickBytes); ++pick) {
            const int option = pick_option(*choices.picks, pick);
            if ((pick == 0 || option != 0) && is_closed(own, pick, option)) {
                return std::format("the pick {} ({}) is closed in this campaign", pick, option);
            }
        }
    }
    const auto registry = sim::rule_option_registry();
    for (const auto* list : {&choices.rules_on, &choices.rules_off}) {
        for (const std::string& id : *list) {
            // One that a later program no longer offers is no damage: it is left out, as in every save.
            if (sim::classic_only(id) || sim::find_rule_option(registry, id) == nullptr) {
                continue;
            }
            if (!rule_is_open(campaign, id)) {
                return std::format("the rule option {} is set by the campaign", log::untrusted(id, 80));
            }
        }
    }
    return {};
}

// Only among these the check of the chart has looked for a circle: a run that stands beside them could be told for
// ever.
StationsOfStory stations_of_story(const Campaign& c) {
    std::vector<std::string_view> open{c.start};
    for (const Link& way : c.start_ways) {
        open.push_back(way.to);
    }
    StationsOfStory seen(open.begin(), open.end());
    for (std::size_t i = 0; i < open.size(); ++i) {
        const Station* const here = c.station(open[i]);
        for (const Way& way : here != nullptr ? ways_of(*here) : std::vector<Way>{}) {
            if (seen.insert(way.to).second) {
                open.push_back(way.to);
            }
        }
    }
    return seen;
}

std::string check_run(const Package& package, const Run& run) {
    return check_run(package, run, stations_of_story(package.campaign));
}

std::string check_run(const Package& package, const Run& run, const StationsOfStory& story) {
    if (run.sha256 != package.sha256 || run.variables.size() != package.campaign.variables.size()) {
        return "the run does not belong to the files";
    }
    if (!run.bag.empty() && !fills_bag(package.campaign)) {
        return "the run has a bag, but the campaign takes nothing along";
    }
    if (!run.bag.ships.empty() && std::ranges::none_of(package.campaign.stations, [](const Station& s) {
            return s.map.bring.ships.has_value();
        })) {
        return "the campaign takes no ships along";
    }
    if (!run.bag.designs.empty() &&
        std::ranges::none_of(package.campaign.stations, [](const Station& s) { return s.map.bring.designs; })) {
        return "the campaign takes no designs along";
    }
    for (const Decision& d : run.decisions) {
        const Station* const fork = package.campaign.station(d.station);
        if (fork == nullptr || fork->kind != StationKind::fork ||
            std::ranges::find(fork->fork.options, d.option, &ForkOption::id) == fork->fork.options.end()) {
            return std::format("the campaign has no choice {} with an option {}", log::untrusted(d.station, 80),
                               log::untrusted(d.option, 80));
        }
    }
    if (package.campaign.station(run.station) == nullptr) {
        return std::format("the campaign has no station {}", log::untrusted(run.station, 80));
    }
    if (!story.contains(run.station)) {
        return std::format("no way of the campaign leads to the station {}", log::untrusted(run.station, 80));
    }
    if (std::string error = check_choices(package.campaign, run.choices); !error.empty()) {
        return error;
    }
    return run.choices.at(StartOption::players) == kByLot ? "the number of empires was never drawn" : std::string{};
}

namespace {
// Why no window would give these changes of the rules; empty = one would.
std::string check_new_rules(const Campaign& campaign, const Choices& choices) {
    const auto registry = sim::rule_option_registry();
    for (const auto* list : {&choices.rules_on, &choices.rules_off}) {
        for (const std::string& id : *list) {
            const sim::RuleOptionDef* const def = sim::find_rule_option(registry, id);
            if (def == nullptr || !sim::selectable_in(*def, sim::RuleMode::remake)) {
                return std::format("there is no rule option {} to choose", log::untrusted(id, 80));
            }
        }
    }
    if (choices.rules_on.empty()) {
        return {};
    }
    // Two that exclude each other.
    const auto rules = sim::validate_rule_options(registry, sim::RuleMode::remake, chosen_rules(campaign, choices));
    return rules ? std::string{} : rules.error();
}
}  // namespace

std::string check_new_run(const Package& package, const Run& run) {
    if (std::string error = check_run(package, run); !error.empty()) {
        return error;
    }
    // The way of a save: written and read again it must be the same run.
    const auto back = parse_run(run_lines(run));
    if (!back || !(*back == run)) {
        return std::format("the run could not be saved: {}", back ? "its lines say something else" : back.error());
    }
    return check_new_rules(package.campaign, run.choices);
}

std::vector<std::string> chosen_rules(const Campaign& campaign, const Choices& choices) {
    std::vector<std::string> out = campaign.rule_options;
    const auto registry = sim::rule_option_registry();
    for (const std::string& id : choices.rules_on) {
        // One that a later version of the program no longer has is left out, as in every save.
        if (sim::find_rule_option(registry, id) != nullptr && !sim::classic_only(id)) {
            out.push_back(id);
        }
    }
    std::erase_if(out, [&](const std::string& id) { return has(choices.rules_off, id); });
    std::ranges::sort(out);
    out.erase(std::ranges::unique(out).begin(), out.end());
    return out;
}

void note_rules(std::vector<std::string> before, std::vector<std::string> chosen, Choices& choices) {
    std::ranges::sort(before);
    std::ranges::sort(chosen);
    choices.rules_on.clear();
    choices.rules_off.clear();
    std::ranges::set_difference(chosen, before, std::back_inserter(choices.rules_on));
    std::ranges::set_difference(before, chosen, std::back_inserter(choices.rules_off));
}

int fewest_players(const Campaign& campaign) noexcept {
    int out = sim::kMostPlayers;
    const std::vector<int>& values = campaign.open.at(StartOption::players).values;
    for (const int n : values) {
        out = n != kByLot ? std::min(out, n) : out;
    }
    return values.empty() ? int{sim::kMinPlayers} : out;
}

int room_at_start(const Campaign& campaign, const Choices& choices, Level level) {
    const Campaign now = settled(campaign, choices, level);
    int out = sim::kMostPlayers;
    for (const Station* const first : first_maps(now, now.start)) {  // a story before it may lead to several
        const Station* const written = campaign.station(first->id);
        if (written != nullptr && written->map.others == kOthersAsChosen) {
            out = std::min(out, sim::most_empires(static_cast<std::uint8_t>(first->map.size),
                                                  sim::galaxy_options_from(options_for(now, first->map))));
        }
    }
    return out;
}

Level level_of(const Choices& choices, Level list) noexcept {
    const int chosen = choices.at(StartOption::game_level);
    return chosen < 0 ? list : chosen < 2 ? Level::easy : chosen > 2 ? Level::hard : Level::normal;
}

std::array<bool, kStartOptions> set_by_the_way(const Campaign& campaign) {
    std::array<std::vector<int>, kStartOptions> seen{};
    const Open& races = campaign.open.at(StartOption::race);
    for (const int race : races.said() ? races.values : std::vector<int>{campaign.race}) {
        std::vector<const Station*> maps;
        const KnownAnswers known{.race = race};
        for (const std::string& id : first_stations(campaign, known)) {
            std::ranges::copy(first_maps(campaign, id, known), std::back_inserter(maps));
        }
        for (const Station* const s : maps) {
            const Map& m = s->map;
            const auto note = [&](StartOption option, bool as_chosen, int own) {
                std::vector<int>& values = seen[static_cast<std::size_t>(option)];
                const int value = as_chosen ? value_of(campaign, Choices{}, option) : own;
                if (!contains(values, value)) {
                    values.push_back(value);
                }
            };
            const auto field = [&](StartOption option, int own) {
                note(option, m.as_chosen[static_cast<std::size_t>(option)], own);
            };
            field(StartOption::size, m.size);
            field(StartOption::age, m.age);
            field(StartOption::tech_level, m.tech_level);
            field(StartOption::tactical_combat, m.tactical_combat ? 1 : 0);
            field(StartOption::random_events, m.random_events ? 1 : 0);
            field(StartOption::invaders, m.invaders ? 1 : 0);
            note(StartOption::players, m.others == kOthersAsChosen,
                 std::max(static_cast<int>(m.empires.size()), m.others));
        }
    }
    std::array<bool, kStartOptions> out{};
    for (std::size_t i = 0; i < kStartOptions; ++i) {
        out[i] = seen[i].size() > 1 && !campaign.open.options[i].asked();
    }
    return out;
}

void draw_by_lot(const Campaign& campaign, Choices& choices, Level level, std::uint32_t seed) {
    const Open& open = campaign.open.at(StartOption::players);
    if (!open.drawn && choices.at(StartOption::players) != kByLot) {
        return;
    }
    std::vector<int> numbers = open.values;
    std::erase_if(numbers, [most = room_at_start(campaign, choices, level)](int n) { return n == kByLot || n > most; });
    if (numbers.empty()) {
        numbers = {fewest_players(campaign)};
    }
    const std::uint8_t at = sim::draw_players(seed, 1, static_cast<std::uint8_t>(numbers.size()));
    choices.set(StartOption::players, numbers[std::min<std::size_t>(at, numbers.size()) - 1U]);
}

// ---- the campaign made from them ----

Campaign settled(const Campaign& campaign, const Choices& choices, Level level) {
    return Settler{campaign, choices, level}.run();
}

std::shared_ptr<const Package> settled(const std::shared_ptr<const Package>& package, const Run& run) {
    if (!package->campaign.unsettled) {
        return package;
    }
    auto out = std::make_shared<Package>(*package);
    out->campaign = settled(package->campaign, run.choices, run.level);
    std::string answers;
    for (const std::string& line : choice_lines(run.choices)) {
        if (out->campaign.secret_players && line.starts_with("players ")) {
            continue;  // as in every new game (#1263)
        }
        answers += answers.empty() ? line : ", " + line;
    }
    OPENMOO2_LOG_INFO("campaign", "campaign {}: starts at {} with [{}]", out->campaign.id, out->campaign.start,
                      answers);
    return out;
}

// ---- as text ----

std::vector<std::string> choice_lines(const Choices& choices) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < kStartOptions; ++i) {
        const auto option = static_cast<StartOption>(i);
        if (choices.at(option) >= 0) {
            out.push_back(std::format("{} {}", to_string(option), value_text(option, choices.at(option))));
        }
    }
    if (choices.picture >= 0) {
        out.push_back(std::format("picture {}", choices.picture));
    }
    if (choices.picks) {
        out.push_back("picks " + picks_text(*choices.picks));
    }
    for (const std::string& id : choices.rules_on) {
        out.push_back("rule +" + id);
    }
    for (const std::string& id : choices.rules_off) {
        out.push_back("rule -" + id);
    }
    return out;
}

bool read_choice(std::string_view name, std::string_view value, Choices& choices) {
    if (name == "picture") {
        const auto picture = number_of(value, 0, static_cast<int>(sim::kRaceCount) - 1);
        if (!picture || choices.picture != -1) {
            return false;
        }
        choices.picture = *picture;
        return true;
    }
    if (name == "picks") {
        if (choices.picks) {
            return false;
        }
        choices.picks = picks_from(value);
        return choices.picks.has_value();
    }
    if (name == "rule") {
        constexpr std::size_t kLongest = 80;
        const bool on = value.starts_with('+');
        if ((!on && !value.starts_with('-')) || value.size() > kLongest) {
            return false;
        }
        value.remove_prefix(1);
        const bool letters = !value.empty() && std::ranges::all_of(value, [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        });
        if (!letters || choices.rules_on.size() + choices.rules_off.size() >= kMaxChosenRules ||
            has(choices.rules_on, value) || has(choices.rules_off, value)) {
            return false;
        }
        (on ? choices.rules_on : choices.rules_off).emplace_back(value);
        return true;
    }
    const auto option = parse_start_option(name);
    const auto number = option ? value_from(*option, value) : std::nullopt;
    if (!number || choices.at(*option) != -1) {
        return false;
    }
    choices.set(*option, *number);
    return true;
}

Expected<Choices, std::string> parse_choices(const Campaign& campaign, std::string_view text, Level level) {
    Choices given;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find(','), text.size());
        const std::string_view one = text.substr(0, end);
        const std::size_t equals = std::min(one.find('='), one.size());
        if (!read_choice(one.substr(0, equals), one.substr(std::min(equals + 1, one.size())), given)) {
            return Unexpected{
                std::format("\"{}\" is no choice: write NAME=VALUE with one of the names {}, and every "
                            "name once",
                            log::untrusted(one, 80), [] {
                                std::string names;
                                for (const std::string_view name : kNames) {
                                    names += std::format("{}, ", name);
                                }
                                return names + "picture, picks, rule";
                            }())};
        }
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    Choices out = first_choices(campaign);
    for (std::size_t i = 0; i < kStartOptions; ++i) {
        out.values[i] = given.values[i] >= 0 ? given.values[i] : out.values[i];
    }
    if (out.own_race() && !out.picks) {
        // An own race was named, but the campaign begins with another one.
        Campaign own = campaign;
        own.open.at(StartOption::race).begins = kOwnRace;
        const Choices first = first_choices(own);
        out.picture = first.picture;
        out.picks = first.picks;
    } else if (!out.own_race()) {
        out.picture = -1;
        out.picks.reset();
    }
    out.picture = given.picture >= 0 ? given.picture : out.picture;
    out.picks = given.picks ? given.picks : out.picks;
    out.rules_on = std::move(given.rules_on);
    out.rules_off = std::move(given.rules_off);
    // The steps of a setting and the ways of a rule take each other's place, as a click does it in the window.
    for (const std::string& id : campaign.rule_options) {
        const bool replaced =
            std::ranges::any_of(out.rules_on, [&](const std::string& on) { return sim::exclude_each_other(on, id); });
        if (replaced && !has(out.rules_off, id) && !has(out.rules_on, id)) {
            out.rules_off.push_back(id);
        }
    }
    std::ranges::sort(out.rules_on);
    std::ranges::sort(out.rules_off);
    if (std::string error = check_choices(campaign, out); !error.empty()) {
        return Unexpected{std::move(error)};
    }
    if (std::string error = check_new_rules(campaign, out); !error.empty()) {
        return Unexpected{std::move(error)};
    }
    if (given.picks && !out.own_race()) {
        return Unexpected{std::string{"picks are only chosen for an own race"}};
    }
    // More empires than the first map holds: what was named is refused, what the window begins with gives way as there.
    const int number = out.at(StartOption::players), most = room_at_start(campaign, out, level_of(out, level));
    if (number > most) {
        if (given.at(StartOption::players) >= 0) {
            return Unexpected{std::format("{} empires do not fit into the first galaxy, it holds {}", number, most)};
        }
        int best = fewest_players(campaign);
        for (const int n : campaign.open.at(StartOption::players).values) {
            best = n <= most ? std::max(best, n) : best;
        }
        out.set(StartOption::players, best);
    }
    // A colour that only more than eight empires have: on a smaller first map the player would get another one.
    if (const int banner = given.at(StartOption::banner); banner >= sim::kBannerCount) {
        const Campaign now = settled(campaign, out, level_of(out, level));
        for (const Station* const first : first_maps(now, now.start)) {
            const auto empires = static_cast<std::uint8_t>(first->map.empires.size());
            if (out.at(StartOption::players) != kByLot && banner >= sim::banner_count(empires)) {
                return Unexpected{
                    std::format("banner {} needs a first map of more than eight empires, it has {}", banner, empires)};
            }
        }
    }
    return out;
}

// ---- conditions ----

Truth truth_of(const Campaign& campaign, const Condition& condition, const KnownAnswers& known) {
    using Kind = sim::ConditionKind;
    switch (condition.asks) {
        case Asks::chosen:
            return chosen_truth(campaign, condition, known);
        case Asks::race_pick:
            return pick_truth(campaign, condition, known);
        case Asks::always:
            return Truth::yes;
        case Asks::never:
            return Truth::no;
        case Asks::game:
            break;
    }
    if (condition.kind == Kind::all || condition.kind == Kind::any) {
        return together(campaign, condition.parts, known, condition.kind == Kind::any);
    }
    if (condition.kind == Kind::some) {
        return some_truth(campaign, condition, known);
    }
    if (condition.kind == Kind::negation) {
        return condition.parts.empty() ? Truth::no : opposite(truth_of(campaign, condition.parts.front(), known));
    }
    if ((condition.kind == Kind::flag || condition.kind == Kind::counter) && known.variables != nullptr) {
        const auto found = std::ranges::find(campaign.variables, condition.ref, &Variable::id);
        const auto at = static_cast<std::size_t>(found - campaign.variables.begin());
        if (at >= known.variables->size()) {
            return Truth::no;
        }
        const std::int64_t value = (*known.variables)[at];
        const std::int64_t least =
            condition.kind == Kind::flag ? 1 : condition.amount.at(known.level.value_or(Level::normal));
        return value >= least ? Truth::yes : Truth::no;
    }
    if (condition.kind == Kind::difficulty && known.level) {
        return condition.amount.at(*known.level) == static_cast<std::int64_t>(*known.level) ? Truth::yes : Truth::no;
    }
    return Truth::unknown;
}

Truth truth_of(const Campaign& campaign, const std::vector<Condition>& all, const KnownAnswers& known) {
    return all.empty() ? Truth::yes : together(campaign, all, known, false);
}

std::vector<std::string> first_stations(const Campaign& campaign, const KnownAnswers& known) {
    std::vector<std::string> out;
    for (const Link& way : campaign.start_ways) {
        const Truth fits = truth_of(campaign, way.when, known);
        if (fits != Truth::no) {
            out.push_back(way.to);
        }
        if (fits == Truth::yes) {
            return out;
        }
    }
    out.push_back(campaign.start);
    return out;
}

}  // namespace openmoo2::campaign
