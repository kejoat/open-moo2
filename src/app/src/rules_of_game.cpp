// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The rules of a game with its switches (rules_of_game.hpp). The only place of the program that sees the raw tables.
#include "openmoo2/app/rules_of_game.hpp"

#include <algorithm>
#include <format>
#include <mutex>
#include <optional>
#include <utility>

#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_limits.hpp"

namespace openmoo2::app {
namespace {

// The tables of a turn with the switches `options`; none = the original 1.31 rules.
void fill(PlayRules& r, const content::GameRules& g, std::span<const std::string> options, bool remake) {
    r.economy = g.economy;
    r.research = g.research;
    r.diplomacy = g.diplomacy;
    r.espionage = g.espionage;
    r.leaders = g.leaders;
    r.events = g.events;
    r.council = g.council;
    r.movement = g.movement;
    r.ai = g.ai;
    r.design = g.design;
    r.crew = g.combat.crew;
    // The battles of step 25 and the AI ratings of the data pass read the combat tables (#187).
    r.combat = g.combat;
    r.tactical = g.tactical;
    r.tactical_setup = g.tactical_setup;
    r.picks_again = g.picks_again;
    r.small = g.turn_small;
    r.endgame = g.endgame;
    sim::apply_rule_fixes(r, options);
    if (remake) {
        sim::use_whole_numbers(r);
    }
    r.remake = remake;
    r.options.assign(options.begin(), options.end());
    r.battle = sim::tactical_options_from(r.options);
}

// The set that was made with these ids for this mode; null when there is none yet.
template <class Set>
std::shared_ptr<const Set> made_with(const std::vector<std::shared_ptr<const Set>>& sets,
                                     std::span<const std::string> options, bool remake) {
    const auto it = std::ranges::find_if(
        sets, [&](const auto& s) { return s->remake == remake && std::ranges::equal(s->options, options); });
    return it == sets.end() ? nullptr : *it;
}

}  // namespace

struct RulesOfGame::Tables {
    explicit Tables(std::shared_ptr<const content::GameRules> read)
        : raw(std::move(read)), identity{.ruleset = raw->ruleset, .rules_hash = raw->rules_hash, .own = raw->own} {}
    const std::shared_ptr<const content::GameRules> raw;
    const RulesIdentity identity;
    // Every set stays (about 30 KB, a handful in a run), so a reference into one never points to nothing.
    std::vector<std::shared_ptr<const PlayRules>> games{};
    std::vector<std::shared_ptr<const NewGameSet>> new_games{};
};

// Shared by the copies. The turn's thread asks while the screens do, hence the lock.
struct RulesOfGame::Made {
    explicit Made(std::shared_ptr<const content::GameRules> raw) : base(std::make_shared<Tables>(std::move(raw))) {}
    // The tables with these numbers, or null when they do not fit; `fault` says why not. They stay as the sets do.
    Tables* tables(const RuleChangeLines& changes, std::string* fault = nullptr);
    // The same for who has asked fault() before: the program's own when they do not fit all the same.
    Tables& tables_or_base(const RuleChangeLines& changes);

    const std::shared_ptr<Tables> base;
    std::mutex lock{};
    std::optional<sim::RuleLimits> limits{};

private:
    std::vector<std::pair<RuleChangeLines, std::shared_ptr<Tables>>> changed_{};
};

RulesOfGame::Tables* RulesOfGame::Made::tables(const RuleChangeLines& changes, std::string* fault) {
    if (changes.empty()) {
        return base.get();
    }
    // Nearly every question is about the lines of the running game, the same object each time.
    for (const auto& [lines, made] : changed_) {
        if (lines.same_object(changes)) {
            return made.get();
        }
    }
    for (const auto& [lines, made] : changed_) {
        if (lines == changes) {
            std::shared_ptr<Tables> same = made;
            return changed_.emplace_back(changes, std::move(same)).second.get();
        }
    }
    const auto no = [fault](const std::string& why) -> Tables* {
        if (fault != nullptr) {
            *fault = why;
        }
        return nullptr;
    };
    if (!base->raw->numbers) {  // tables made up by a test
        return no("the rule tables have no numbers of their own");
    }
    auto numbers = with_rule_changes(*base->raw->numbers, changes.lines());
    if (!numbers) {
        return no(numbers.error());
    }
    // A game that has these numbers already must go on: one beyond a limit narrowed since is limited (#1983).
    const sim::KeptNumbers running;
    auto read = content::game_rules_of(std::move(*numbers));
    if (!read) {
        return no(read.error());
    }
    read->design.stop_sums = true;
    read->combat.stop_sums = true;
    read->leaders.stop_sums = true;
    read->economy.stop_sums = true;
    read->ruleset = base->raw->ruleset;
    read->own = base->raw->own;
    OPENMOO2_LOG_DEBUG("app", "rule tables with {} changed numbers made, SHA-256 {}", changes.lines().size(),
                       read->rules_hash);
    auto made = std::make_shared<Tables>(std::make_shared<const content::GameRules>(std::move(*read)));
    return changed_.emplace_back(changes, std::move(made)).second.get();
}

RulesOfGame::Tables& RulesOfGame::Made::tables_or_base(const RuleChangeLines& changes) {
    std::string why;
    if (Tables* t = tables(changes, &why)) {
        return *t;
    }
    OPENMOO2_LOG_ERROR("app",
                       "the {} changed numbers of this game do not fit the rule tables, which count as they are: {}",
                       changes.lines().size(), why);
    return *base;
}

RulesOfGame::RulesOfGame(std::shared_ptr<const content::GameRules> tables)
    : made_(tables ? std::make_shared<Made>(std::move(tables)) : nullptr) {}
RulesOfGame::RulesOfGame(const std::shared_ptr<content::GameRules>& tables)
    : RulesOfGame(std::shared_ptr<const content::GameRules>{tables}) {}

const RulesIdentity& RulesOfGame::identity() const {
    return made_->base->identity;
}
const RulesIdentity& RulesOfGame::identity(const RuleChangeLines& changes) const {
    const std::scoped_lock guard(made_->lock);
    return made_->tables_or_base(changes).identity;
}
std::string RulesOfGame::new_game_fault(const RuleChangeLines& changes) const {
    if (std::string why = fault(changes); !why.empty() || changes.empty()) {
        return why;
    }
    const std::scoped_lock guard(made_->lock);
    auto numbers = with_rule_changes(*made_->base->raw->numbers, changes.lines());
    // Own tables that are beyond a limit themselves (#2078) are limited, so what comes on top of them is, too.
    std::vector<sim::KeptNumber> own_beyond;
    {
        const sim::KeptNumbers running(&own_beyond);
        (void)content::game_rules_of(RuleFile{*made_->base->raw->numbers});
    }
    if (!own_beyond.empty()) {
        std::vector<sim::KeptNumber> all;
        const sim::KeptNumbers running(&all);
        const auto limited = content::game_rules_of(std::move(*numbers));
        if (!limited) {
            return limited.error();
        }
        for (const sim::KeptNumber& n : all) {
            const bool owns = std::ranges::any_of(
                own_beyond, [&n](const sim::KeptNumber& o) { return o.where == n.where && o.value == n.value; });
            if (!owns) {
                return std::format("{}: {} is outside {}..{}", n.where, n.value, n.lowest, n.highest);
            }
        }
        return {};
    }
    const auto read = content::game_rules_of(std::move(*numbers));  // fault() has made them once already
    return read ? std::string{} : read.error();
}
std::string RulesOfGame::fault(const RuleChangeLines& changes) const {
    const std::scoped_lock guard(made_->lock);
    std::string why;
    (void)made_->tables(changes, &why);
    return why;
}
const RuleFile& RulesOfGame::base() const {
    return *made_->base->raw->numbers;
}
const sim::RuleLimits& RulesOfGame::limits() const {
    const std::scoped_lock guard(made_->lock);
    if (!made_->limits) {
        const sim::KeptNumbers running;  // every table is read, also behind a number beyond its limit (#2078)
        made_->limits = content::rule_limits(*made_->base->raw->numbers);
    }
    return *made_->limits;
}

// On the heap: the tables are about 27 KiB (issue #232), too much for a 1 MiB stack, also on the turn's thread.
std::shared_ptr<const PlayRules> RulesOfGame::with(const RuleChangeLines& changes, std::span<const std::string> options,
                                                   bool remake) const {
    if (!made_) {
        return nullptr;
    }
    const std::scoped_lock guard(made_->lock);
    Tables& t = made_->tables_or_base(changes);
    if (auto known = made_with(t.games, options, remake)) {
        return known;
    }
    auto fresh = std::make_shared<PlayRules>();
    fill(*fresh, *t.raw, options, remake);
    t.games.push_back(fresh);
    return fresh;
}

std::shared_ptr<const PlayRules> play_rules(const Session& session) {
    return session.rules.with(active_rule_changes(session), active_rule_options(session), session.game_is_remake());
}

std::shared_ptr<const PlayRules> rules_of_file(const Session& session, std::span<const std::string> switches,
                                               const RuleChangeLines& changes, bool remake) {
    return session.rules.with(changes, switches, remake);
}

const sim::RaceRules& race_rules(const Session& session) {
    const std::scoped_lock guard(session.rules.made_->lock);
    return session.rules.made_->tables_or_base(active_rule_changes(session)).raw->race;
}

const sim::RaceRules& new_game_race_rules(const Session& session) {
    const std::scoped_lock guard(session.rules.made_->lock);
    return session.rules.made_->tables_or_base(session.new_game_mods.changes).raw->race;
}

const RulesIdentity& rules_identity(const Session& session) {
    return session.rules.identity(active_rule_changes(session));
}

std::shared_ptr<const NewGameSet> new_game_rules(const Session& session) {
    if (!session.rules) {
        return nullptr;
    }
    RulesOfGame::Made& made = *session.rules.made_;
    const std::vector<std::string>& options = session.new_game_rule_options;
    const bool remake = session.program_is_remake();
    const std::scoped_lock guard(made.lock);
    RulesOfGame::Tables& numbers = made.tables_or_base(session.new_game_mods.changes);
    const content::GameRules& tables = *numbers.raw;
    if (auto known = made_with(numbers.new_games, options, remake)) {
        return known;
    }
    auto out = std::make_shared<NewGameSet>();
    fill(*out, tables, options, remake);
    out->new_game = tables.new_game;
    sim::apply_rule_fixes(out->new_game, options);
    out->galaxy = tables.galaxy;
    out->galaxy_options = sim::galaxy_options_from(options);
    numbers.new_games.push_back(out);
    return out;
}

std::span<const std::string> active_rule_options(const Session& session) {
    if (session.sidecar) {
        return session.sidecar->options;
    }
    return {};
}

const RuleChangeLines& active_rule_changes(const Session& session) {
    static const RuleChangeLines kNone;
    return session.sidecar ? session.sidecar->rule_changes : kNone;
}

bool original_ways(const Session& session) {
    return session.game_is_classic() || rule_option_on(session, sim::kOriginalWays);
}

sim::LargestDesign largest_design_of(const Session& session) {
    if (session.game_is_classic()) {
        return sim::LargestDesign::original;
    }
    return original_ways(session) ? sim::LargestDesign::remake : sim::LargestDesign::remake_begun_before;
}

bool rule_option_on(const Session& session, std::string_view id) {
    const auto options = active_rule_options(session);
    return std::ranges::find(options, id) != options.end();
}

sim::ViewOptions session_view_options(const Session& session) {
    const auto ids = active_rule_options(session);
    sim::ViewOptions out = sim::view_options_from({ids.begin(), ids.end()});
    out.orders_of_others_hidden = session.program_is_remake();
    out.unmet_hidden = out.orders_of_others_hidden;
    out.guard_in_sight_only = out.orders_of_others_hidden;
    return out;
}

Expected<std::filesystem::path, std::string> rules_folder(const Options& options) {
    return content::find_rule_root(content::executable_dir(), content::from_utf8(options.rules_dir));
}

Expected<RulesOfGame, std::string> load_rules(const Options& options, std::vector<sim::KeptNumber>* limited) {
    const auto root = rules_folder(options);
    if (!root) {
        return Unexpected{root.error()};
    }
    const sim::KeptNumbers running(limited);
    auto rules = content::load_game_rules(*root);
    if (!rules) {
        return Unexpected{"rule tables: " + rules.error()};
    }
    OPENMOO2_LOG_INFO("app", "rule tables '{}' from '{}'{}", content::kClassicRuleSet, log::path_str(*root),
                      rules->own ? ", not those of the program" : "");
    // Own numbers can leave 16 bits as a mod's can: sums stop there (#1984, #2078).
    rules->design.stop_sums = rules->own;
    rules->combat.stop_sums = rules->own;
    rules->leaders.stop_sums = rules->own;
    rules->economy.stop_sums = rules->own;
    return RulesOfGame{std::make_shared<const content::GameRules>(std::move(*rules))};
}

std::string limited_numbers_text(std::span<const sim::KeptNumber> limited, Language language) {
    constexpr std::size_t kShown = 3;  // the box is small; the log names every one
    if (limited.empty()) {
        return {};
    }
    const bool german = language == Language::german;
    std::string text = german ? "Zahlen deiner eigenen Regeltabellen liegen außerhalb des Erlaubten. Das Programm "
                                "rechnet so weiter:"
                              : "Numbers of your own rule tables are beyond what the game allows. The program goes on "
                                "like this:";
    for (const sim::KeptNumber& n : limited.first(std::min(kShown, limited.size()))) {
        if (n.twice) {
            text += german ? std::format("\n{}: Zweig {} steht doppelt, dort steht Zweig {}.", n.where, n.value, n.used)
                           : std::format("\n{}: branch {} stands twice, branch {} is shown there.", n.where, n.value,
                                         n.used);
            continue;
        }
        text += german ? std::format("\n{}: {}, erlaubt {} bis {}, es gilt {}.", n.where, n.value, n.lowest, n.highest,
                                     n.used)
                       : std::format("\n{}: {}, allowed {} to {}, counts as {}.", n.where, n.value, n.lowest, n.highest,
                                     n.used);
    }
    if (limited.size() > kShown) {
        text += german ? std::format("\nUnd {} weitere, siehe Logdatei.", limited.size() - kShown)
                       : std::format("\nAnd {} more, see the log.", limited.size() - kShown);
    }
    return text;
}

}  // namespace openmoo2::app
