// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The rules of a game with its switches (rules_of_game.hpp). The only place of the program that sees the raw tables.
#include "openmoo2/app/rules_of_game.hpp"

#include <algorithm>
#include <mutex>
#include <utility>

#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/rule_fixes.hpp"

namespace openmoo2::app {
namespace {

// The tables of a turn with the switches `options`; none = the original 1.31 rules.
void fill(PlayRules& r, const content::GameRules& g, std::span<const std::string> options) {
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
    r.options.assign(options.begin(), options.end());
    r.battle = sim::tactical_options_from(r.options);
}

// The set that was made with these ids; null when there is none yet.
template <class Set>
std::shared_ptr<const Set> made_with(const std::vector<std::shared_ptr<const Set>>& sets,
                                     std::span<const std::string> options) {
    const auto it = std::ranges::find_if(sets, [&](const auto& s) { return std::ranges::equal(s->options, options); });
    return it == sets.end() ? nullptr : *it;
}

}  // namespace

// Shared by the copies. The turn's thread asks while the screens do, hence the lock.
struct RulesOfGame::Made {
    explicit Made(std::shared_ptr<const content::GameRules> raw)
        : tables(std::move(raw)),
          identity{.ruleset = tables->ruleset, .rules_hash = tables->rules_hash, .own = tables->own} {}
    const std::shared_ptr<const content::GameRules> tables;
    const RulesIdentity identity;
    std::mutex lock{};
    // Every set stays (about 30 KB, a handful in a run), so a reference into one never points to nothing.
    std::vector<std::shared_ptr<const PlayRules>> games{};
    std::vector<std::shared_ptr<const NewGameSet>> new_games{};
};

RulesOfGame::RulesOfGame(std::shared_ptr<const content::GameRules> tables)
    : made_(tables ? std::make_shared<Made>(std::move(tables)) : nullptr) {}
RulesOfGame::RulesOfGame(const std::shared_ptr<content::GameRules>& tables)
    : RulesOfGame(std::shared_ptr<const content::GameRules>{tables}) {}

const RulesIdentity& RulesOfGame::identity() const {
    return made_->identity;
}
const sim::RaceRules& RulesOfGame::race() const {
    return made_->tables->race;
}

// On the heap: the tables are about 27 KiB (issue #232), too much for a 1 MiB stack, also on the turn's thread.
std::shared_ptr<const PlayRules> RulesOfGame::with(std::span<const std::string> options) const {
    if (!made_) {
        return nullptr;
    }
    const std::scoped_lock guard(made_->lock);
    if (auto known = made_with(made_->games, options)) {
        return known;
    }
    auto fresh = std::make_shared<PlayRules>();
    fill(*fresh, *made_->tables, options);
    made_->games.push_back(fresh);
    return fresh;
}

std::shared_ptr<const PlayRules> play_rules(const Session& session) {
    return session.rules.with(active_rule_options(session));
}

std::shared_ptr<const PlayRules> rules_of_file(const Session& session, std::span<const std::string> switches) {
    return session.rules.with(switches);
}

std::shared_ptr<const NewGameSet> new_game_rules(const Session& session) {
    if (!session.rules) {
        return nullptr;
    }
    RulesOfGame::Made& made = *session.rules.made_;
    const content::GameRules& tables = *made.tables;
    const std::vector<std::string>& options = session.new_game_rule_options;
    const std::scoped_lock guard(made.lock);
    if (auto known = made_with(made.new_games, options)) {
        return known;
    }
    auto out = std::make_shared<NewGameSet>();
    fill(*out, tables, options);
    out->new_game = tables.new_game;
    sim::apply_rule_fixes(out->new_game, options);
    out->galaxy = tables.galaxy;
    out->galaxy_options = sim::galaxy_options_from(options);
    made.new_games.push_back(out);
    return out;
}

std::span<const std::string> active_rule_options(const Session& session) {
    if (session.sidecar) {
        return session.sidecar->options;
    }
    return {};
}

bool rule_option_on(const Session& session, std::string_view id) {
    const auto options = active_rule_options(session);
    return std::ranges::find(options, id) != options.end();
}

sim::ViewOptions session_view_options(const Session& session) {
    const auto ids = active_rule_options(session);
    sim::ViewOptions out = sim::view_options_from({ids.begin(), ids.end()});
    out.orders_of_others_hidden = session.game_mode == save::SidecarMode::modern;
    out.low_date = session.game_mode == save::SidecarMode::classic;
    return out;
}

Expected<std::filesystem::path, std::string> rules_folder(const Options& options) {
    return content::find_rule_root(content::executable_dir(), content::from_utf8(options.rules_dir));
}

Expected<RulesOfGame, std::string> load_rules(const Options& options) {
    const auto root = rules_folder(options);
    if (!root) {
        return Unexpected{root.error()};
    }
    auto rules = content::load_game_rules(*root);
    if (!rules) {
        return Unexpected{"rule tables: " + rules.error()};
    }
    OPENMOO2_LOG_INFO("app", "rule tables '{}' from '{}'{}", content::kClassicRuleSet, log::path_str(*root),
                      rules->own ? ", not those of the program" : "");
    return RulesOfGame{std::make_shared<const content::GameRules>(std::move(*rules))};
}

}  // namespace openmoo2::app
