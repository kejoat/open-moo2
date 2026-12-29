// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Loads our own rule tables (data/rules/<set>/*.rules), applies overlays and parses them for the simulation.
#include "openmoo2/content/rule_set.hpp"

#include <algorithm>
#include <format>
#include <system_error>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/sha256.hpp"

namespace openmoo2::content {
namespace {

constexpr std::uint64_t kMostRuleBytes = 16ULL * 1024 * 1024;  // of one *.rules file

// The *.rules files of a folder in name order.
std::vector<std::filesystem::path> rule_files(const std::filesystem::path& dir, std::error_code& ec) {
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type_error;
        if (it->is_regular_file(type_error) && it->path().extension() == ".rules") {
            files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

// Parses every *.rules file of a folder, in name order.
Expected<std::vector<RuleFile>, std::string> read_folder(const std::filesystem::path& dir) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) {
        return Unexpected{"rule set folder not found: " + to_utf8(dir)};
    }
    const std::vector<std::filesystem::path> files = rule_files(dir, ec);
    if (ec) {
        return Unexpected{"cannot list " + to_utf8(dir) + ": " + ec.message()};
    }
    if (files.empty()) {
        return Unexpected{"no *.rules file in " + to_utf8(dir)};
    }
    std::vector<RuleFile> out;
    for (const auto& f : files) {
        const auto text = read_file_text(f, kMostRuleBytes, kPatience);  // without them the program does not start
        if (!text) {
            return Unexpected{to_utf8(f) + ": " + text.error().text()};
        }
        auto parsed = RuleFile::parse(*text, to_utf8(f.filename()));
        if (!parsed) {
            return Unexpected{to_utf8(dir) + ": " + parsed.error()};
        }
        out.push_back(std::move(*parsed));
    }
    OPENMOO2_LOG_DEBUG("content", "rules: {} files of {}", out.size(), log::path_str(dir));
    return out;
}

}  // namespace

bool shipped_rule_set(const std::filesystem::path& root, std::string_view base) {
    // The same text src/content/CMakeLists.txt makes its number of: name and content of each file, no carriage returns.
    std::error_code ec;
    Sha256 sha;
    for (const std::filesystem::path& file : rule_files(root / std::string(base), ec)) {
        const auto content = read_file_text(file, kMostRuleBytes, kPatience);
        std::string text = to_utf8(file.filename()) + "\n" + (content ? *content : std::string{});
        std::erase(text, '\r');
        sha.update(text);
    }
    return !ec && base == kClassicRuleSet && to_hex(sha.finish()) == OPENMOO2_SHIPPED_RULES;
}

Expected<RuleFile, std::string> load_rule_set(const std::filesystem::path& root, std::string_view base,
                                              const std::vector<std::string>& overlays) {
    auto base_files = read_folder(root / std::string(base));
    if (!base_files) {
        return Unexpected{base_files.error()};
    }
    // The base files are merged, then each overlay set changes values.
    RuleFile merged;
    for (const auto& f : *base_files) {
        if (!f.extends.empty()) {
            return Unexpected{"'" + f.ruleset + "' in " + std::string(base) + " is an overlay (extends " + f.extends +
                              "), not a base file"};
        }
        auto added = merged.add_base(f);
        if (!added) {
            return Unexpected{added.error()};
        }
    }
    merged.ruleset = std::string(base);
    for (const auto& name : overlays) {
        auto files = read_folder(root / name);
        if (!files) {
            return Unexpected{files.error()};
        }
        for (const auto& f : *files) {
            auto applied = merged.apply_overlay(f);
            if (!applied) {
                return Unexpected{"overlay set '" + name + "': " + applied.error()};
            }
        }
    }
    return merged;
}

Expected<sim::GalaxyRules, std::string> load_galaxy_rules(const std::filesystem::path& root, std::string_view base,
                                                          const std::vector<std::string>& overlays) {
    auto set = load_rule_set(root, base, overlays);
    if (!set) {
        return Unexpected{set.error()};
    }
    return sim::GalaxyRules::from_rule_file(*set);
}

Expected<GameRules, std::string> load_game_rules(const std::filesystem::path& root, std::string_view base,
                                                 const std::vector<std::string>& overlays) {
    auto read = load_rule_set(root, base, overlays);
    if (!read) {
        return Unexpected{read.error()};
    }
    auto out = game_rules_of(std::move(*read));
    if (out) {
        out->ruleset = std::string{base};
        out->own = !overlays.empty() || !shipped_rule_set(root, base);
        OPENMOO2_LOG_DEBUG("content", "game rules: set '{}', {} overlays, own={}", log::untrusted(base),
                           overlays.size(), out->own);
    }
    return out;
}

std::string new_numbers_fault(const RuleFile& base, RuleFile numbers) {
    std::vector<sim::KeptNumber> own_beyond;
    {
        const sim::KeptNumbers running(&own_beyond);
        (void)game_rules_of(RuleFile{base});
    }
    if (own_beyond.empty()) {
        const auto read = game_rules_of(std::move(numbers));
        return read ? std::string{} : read.error();
    }
    std::vector<sim::KeptNumber> all;
    const sim::KeptNumbers running(&all);
    const auto limited = game_rules_of(std::move(numbers));
    if (!limited) {
        return limited.error();
    }
    for (const sim::KeptNumber& n : all) {
        const bool owns = std::ranges::any_of(
            own_beyond, [&n](const sim::KeptNumber& o) { return o.where == n.where && o.value == n.value; });
        if (!owns) {
            if (n.twice) {
                return std::format("{}: branch {} stands twice, each is allowed once", n.where, n.value);
            }
            return std::format("{}: {} is outside {}..{}", n.where, n.value, n.lowest, n.highest);
        }
    }
    return {};
}

sim::RuleLimits rule_limits(const RuleFile& numbers) {
    const sim::KeptNumbers running;  // every table is read, also behind a number beyond its limit (#2078)
    sim::RuleLimits out;
    const sim::RuleLimitsNote note(out);
    (void)game_rules_of(numbers);
    return out;
}

Expected<GameRules, std::string> game_rules_of(RuleFile numbers) {
    const auto set = std::make_shared<const RuleFile>(std::move(numbers));
    GameRules out;
    out.numbers = set;
    out.rules_hash = rule_set_hash(*set);
    // One rule struct per part of the simulation; the first that fails ends the load with its message.
    auto galaxy = sim::GalaxyRules::from_rule_file(*set);
    if (!galaxy) {
        return Unexpected{galaxy.error()};
    }
    out.galaxy = *galaxy;
    auto economy = sim::EconomyRules::from_rule_file(*set);
    if (!economy) {
        return Unexpected{economy.error()};
    }
    out.economy = *economy;
    auto combat = sim::CombatRules::from_rule_file(*set);
    if (!combat) {
        return Unexpected{combat.error()};
    }
    out.combat = *combat;
    auto tactical = sim::TacticalRules::from_rule_file(*set);
    if (!tactical) {
        return Unexpected{tactical.error()};
    }
    out.tactical = *tactical;
    auto tactical_setup = sim::TacticalSetupRules::from_rule_file(*set);
    if (!tactical_setup) {
        return Unexpected{tactical_setup.error()};
    }
    out.tactical_setup = *tactical_setup;
    auto research = sim::ResearchRules::from_rule_file(*set);
    if (!research) {
        return Unexpected{research.error()};
    }
    out.research = *research;
    auto diplomacy = sim::DiplomacyRules::from_rule_file(*set);
    if (!diplomacy) {
        return Unexpected{diplomacy.error()};
    }
    out.diplomacy = *diplomacy;
    auto espionage = sim::EspionageRules::from_rule_file(*set);
    if (!espionage) {
        return Unexpected{espionage.error()};
    }
    out.espionage = *espionage;
    auto leaders = sim::LeaderRules::from_rule_file(*set);
    if (!leaders) {
        return Unexpected{leaders.error()};
    }
    out.leaders = *leaders;
    auto events = sim::EventRules::from_rule_file(*set);
    if (!events) {
        return Unexpected{events.error()};
    }
    out.events = *events;
    auto council = sim::CouncilRules::from_rule_file(*set);
    if (!council) {
        return Unexpected{council.error()};
    }
    out.council = *council;
    auto endgame = sim::EndgameRules::from_rule_file(*set);
    if (!endgame) {
        return Unexpected{endgame.error()};
    }
    out.endgame = *endgame;
    auto movement = sim::MovementRules::from_rule_file(*set);
    if (!movement) {
        return Unexpected{movement.error()};
    }
    out.movement = *movement;
    auto ai = sim::AiRules::from_rule_file(*set);
    if (!ai) {
        return Unexpected{ai.error()};
    }
    out.ai = *ai;
    auto turn_small = sim::TurnSmallRules::from_rule_file(*set);
    if (!turn_small) {
        return Unexpected{turn_small.error()};
    }
    out.turn_small = *turn_small;
    auto design = sim::DesignRules::from_rule_file(*set);
    if (!design) {
        return Unexpected{design.error()};
    }
    out.design = *design;
    auto new_game = sim::NewGameRules::from_rule_file(*set);
    if (!new_game) {
        return Unexpected{new_game.error()};
    }
    out.new_game = *new_game;
    auto race = sim::RaceRules::from_rule_file(*set);
    if (!race) {
        return Unexpected{race.error()};
    }
    out.race = *race;
    auto picks_again = sim::PicksAgainRules::from_rule_file(*set);
    if (!picks_again) {
        return Unexpected{picks_again.error()};
    }
    out.picks_again = *picks_again;
    return out;
}

Expected<std::filesystem::path, std::string> find_rule_root(const std::filesystem::path& program_dir,
                                                            const std::filesystem::path& explicit_root) {
    const auto holds_base = [](const std::filesystem::path& dir) {
        std::error_code ec;
        return std::filesystem::is_directory(dir / std::string(kClassicRuleSet), ec);
    };
    // --rules, then OPENMOO2_RULES_DIR, then data/rules next to the program or above it.
    if (!explicit_root.empty()) {
        if (holds_base(explicit_root)) {
            OPENMOO2_LOG_DEBUG("content", "rule tables of --rules: {}", log::path_str(explicit_root));
            return explicit_root;
        }
        return Unexpected{"rule tables: the folder '" + to_utf8(explicit_root) + "' (--rules) does not hold the set '" +
                          std::string(kClassicRuleSet) + "'"};
    }
    if (const std::string given = environment_variable("OPENMOO2_RULES_DIR"); !given.empty()) {
        if (holds_base(std::filesystem::path(given))) {
            OPENMOO2_LOG_DEBUG("content", "rule tables of OPENMOO2_RULES_DIR: {}",
                               log::path_str(std::filesystem::path(given)));
            return std::filesystem::path(given);
        }
        return Unexpected{"rule tables: OPENMOO2_RULES_DIR='" + given + "' does not hold the set '" +
                          std::string(kClassicRuleSet) + "'"};
    }
    std::string tried;
    std::filesystem::path dir = program_dir;
    for (int up = 0; up < 8 && !dir.empty(); ++up) {
        const std::filesystem::path candidate = dir / "data" / "rules";
        if (holds_base(candidate)) {
            OPENMOO2_LOG_DEBUG("content", "rule tables: {}", log::path_str(candidate));
            return candidate;
        }
        tried += "\n  " + to_utf8(candidate);
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) {
            break;
        }
        dir = parent;
    }
    return Unexpected{"rule tables not found (data/rules/" + std::string(kClassicRuleSet) + "); looked in:" + tried +
                      "\nreinstall the program or point --rules at the folder"};
}

}  // namespace openmoo2::content
