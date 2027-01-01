// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The list that is compared before a network game (game_list.hpp).
#include "openmoo2/app/game_list.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "game_inputs.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::app {
namespace {

constexpr std::array<std::string_view, 7> kNeeded{
    "fix.combat.explosion_draws", "fix.combat.screen_independent_rules",
    "fix.design.own_prices",      "fix.design.refit_value",
    "fix.economy.job_memory",     "fix.invaders.tables_in_save",
    "fix.turn.order_of_people",
};

// A number as text with a sign behind it, so that two rows of numbers never look the same.
void add(Sha256& sha, int value) {
    sha.update(std::format("{},", value));
}

std::string part_text(const ListedPart& part) {
    return part.sha256.empty() ? part.version : std::format("{} ({:.8})", part.version, part.sha256);
}

const ListedPart* find_part(const std::vector<ListedPart>& parts, std::string_view id) {
    const auto it = std::ranges::find(parts, id, &ListedPart::id);
    return it == parts.end() ? nullptr : &*it;
}

}  // namespace

std::span<const std::string_view> needed_switches() noexcept {
    return kNeeded;
}

std::string program_words(std::string_view version, std::string_view build) {
    constexpr std::size_t kShown = 16;  // more than any version or build of ours has
    return std::format("{} build {}", version.substr(0, kShown), build.substr(0, kShown));
}

ListDifference program_difference(std::string host, std::string guest) {
    return {.what = ListDifference::What::program, .host = std::move(host), .guest = std::move(guest)};
}

std::string counted_data_number(const Session& session) {
    if (!session.files) {
        return {};
    }
    Sha256 sha;
    sim::TurnState state;
    if (const std::string error = fill_effect_pictures(session, state); !error.empty()) {
        OPENMOO2_LOG_DEBUG("app", "no number of the data for a network game: {}", error);
        return {};
    }
    for (const auto& picture : state.effect_pictures) {
        add(sha, picture.width);
        add(sha, picture.frames);
    }
    for (std::uint8_t kind = 0; kind < sim::kNebulaKinds; ++kind) {
        const std::array<save::NebulaRecord, 1> one{{{.kind = kind}}};
        for (const bool true_place : {false, true}) {
            const auto nebula = load_movement_nebulae(*session.files, one, true_place);
            if (!nebula) {
                OPENMOO2_LOG_DEBUG("app", "no number of the data for a network game: {}", nebula.error());
                return {};
            }
            add(sha, nebula->front().w);
            add(sha, nebula->front().h);
            for (const auto cell : nebula->front().cells) {
                add(sha, cell);
            }
        }
    }
    return to_hex(sha.finish());
}

std::vector<ListedPart> listed_mods(const ModShelf& shelf) {
    std::vector<ListedPart> out;
    if (!shelf.fault.en.empty()) {
        return out;  // together they cannot be used, so none counts (#2157)
    }
    for (std::size_t n = 0; n < shelf.files.size() && n < shelf.on.size(); ++n) {
        // One that does not count, such as a second version of a mod, is no difference between two players (#2157).
        if (shelf.on[n] && (n >= shelf.left_out.size() || shelf.left_out[n].en.empty())) {
            const ModFile& file = shelf.files[n];
            out.push_back({.id = file.id(),
                           .version = file.read.head.version.text(),
                           .sha256 = file.folder ? std::string{} : file.sha256});
        }
    }
    return out;
}

// One with a minus is off, and one this program does not know does nothing here.
static void add_switches(GameList& list, std::span<const std::string> ids) {
    for (const std::string& id : ids) {
        if (sim::find_rule_option(sim::rule_option_registry(), id) != nullptr) {
            list.options.push_back(id);
        }
    }
}

GameList make_list_of_new_game(const Session& session, std::vector<ListedPart> mods) {
    GameList out = make_game_list(session, std::move(mods), false);
    add_switches(out, session.new_game_rule_options);
    if (session.rules) {
        out.game_rules_hash = session.rules.identity(session.new_game_mods.changes).rules_hash;
    }
    return out;
}

GameList make_game_list(const Session& session, std::vector<ListedPart> mods, bool hosts) {
    GameList out;
    const Version v = version();
    out.version = std::format("{}.{}.{}", v.major, v.minor, v.patch);
    out.build = build_number();
    if (session.rules) {
        out.ruleset = session.rules.identity().ruleset;
        out.rules_hash = session.rules.identity().rules_hash;
    }
    out.mods = std::move(mods);
    std::ranges::sort(out.mods, {}, &ListedPart::id);
    out.data_number = counted_data_number(session);
    if (hosts) {
        if (session.campaign) {
            const campaign::Package& package = *session.campaign->package;
            out.campaign =
                ListedPart{.id = package.campaign.id, .version = package.campaign.version, .sha256 = package.sha256};
        }
        add_switches(out, active_rule_options(session));
        if (session.rules) {
            out.game_rules_hash = rules_identity(session).rules_hash;
        }
    }
    return out;
}

std::vector<ListDifference> compare_lists(const GameList& host, const GameList& guest) {
    using What = ListDifference::What;
    std::vector<ListDifference> out;
    if (host.version != guest.version || host.build != guest.build) {
        out.push_back(
            program_difference(program_words(host.version, host.build), program_words(guest.version, guest.build)));
    }
    if (host.ruleset != guest.ruleset || host.rules_hash != guest.rules_hash || host.rules_hash.empty()) {
        out.push_back({.what = What::rules,
                       .host = std::format("{} {:.8}", host.ruleset, host.rules_hash),
                       .guest = std::format("{} {:.8}", guest.ruleset, guest.rules_hash)});
    }
    for (const std::string& id : host.options) {
        if (sim::find_rule_option(sim::rule_option_registry(), id) == nullptr) {
            out.push_back({.what = What::switches, .id = id});
        }
    }
    for (const std::string_view id : kNeeded) {
        if (std::ranges::find(host.options, id) == host.options.end()) {
            out.push_back({.what = What::needed_switch, .id = std::string{id}});
        }
    }
    for (const ListedPart& mod : host.mods) {
        const ListedPart* his = find_part(guest.mods, mod.id);
        if (mod.sha256.empty() || (his != nullptr && his->sha256.empty())) {
            out.push_back({.what = What::mod_folder, .id = mod.id});
        } else if (his == nullptr) {
            out.push_back({.what = What::mod_missing, .id = mod.id, .host = part_text(mod)});
        } else if (*his != mod) {
            out.push_back({.what = What::mod_other, .id = mod.id, .host = part_text(mod), .guest = part_text(*his)});
        }
    }
    for (const ListedPart& mod : guest.mods) {
        if (find_part(host.mods, mod.id) == nullptr) {
            out.push_back({.what = What::mod_extra, .id = mod.id, .guest = part_text(mod)});
        }
    }
    // The guest names a campaign when he has its file; until step 13 nobody looks for it.
    if (host.campaign != guest.campaign) {
        const auto text = [](const std::optional<ListedPart>& c) { return c ? part_text(*c) : std::string{}; };
        out.push_back({.what = What::campaign,
                       .id = host.campaign ? host.campaign->id : guest.campaign->id,
                       .host = text(host.campaign),
                       .guest = text(guest.campaign)});
    }
    if (host.data_number != guest.data_number || host.data_number.empty()) {
        out.push_back({.what = What::data});
    }
    return out;
}

bool can_play_together(std::span<const ListDifference> differences) noexcept {
    return std::ranges::none_of(differences, &ListDifference::refuses);
}

std::string difference_text(const ListDifference& d, Language language) {
    using What = ListDifference::What;
    const bool german = language == Language::german;
    switch (d.what) {
        case What::program:
            return german ? std::format(
                                "Ihr habt verschiedene Versionen von OpenMOO2: Der Gastgeber hat {}, der Gast hat {}.",
                                d.host, d.guest)
                          : std::format("You have different versions of OpenMOO2: the host has {}, the guest has {}.",
                                        d.host, d.guest);
        case What::rules:
            return german ? std::format("Ihr habt verschiedene Regeltabellen: Der Gastgeber hat {}, der Gast hat {}.",
                                        d.host, d.guest)
                          : std::format("You have different rule tables: the host has {}, the guest has {}.", d.host,
                                        d.guest);
        case What::switches:
            return german ? std::format("Das Spiel nutzt den Regelschalter {}, den der Gast nicht hat.", d.id)
                          : std::format("The game uses the rule switch {}, which the guest does not have.", d.id);
        case What::needed_switch:
            return german
                       ? std::format("In diesem Spiel ist der Regelschalter {} aus. Im Netzwerk muss er an sein.", d.id)
                       : std::format("In this game the rule switch {} is off. In a network game it has to be on.",
                                     d.id);
        case What::mod_missing:
            return german ? std::format("Dem Gast fehlt der Mod {} {}.", d.id, d.host)
                          : std::format("The guest does not have the mod {} {}.", d.id, d.host);
        case What::mod_extra:
            return german ? std::format("Der Gast hat den Mod {} {} an, der Gastgeber nicht.", d.id, d.guest)
                          : std::format("The guest has the mod {} {} on, the host has not.", d.id, d.guest);
        case What::mod_other:
            return german ? std::format("Mod {}: Der Gastgeber hat {}, der Gast hat {}.", d.id, d.host, d.guest)
                          : std::format("Mod {}: the host has {}, the guest has {}.", d.id, d.host, d.guest);
        case What::mod_folder:
            return german ? std::format("Der Mod {} ist ein Ordner. Im Netzwerk geht nur ein Mod als Datei.", d.id)
                          : std::format("The mod {} is a folder. A network game needs a mod as a file.", d.id);
        case What::campaign:
            if (d.guest.empty()) {
                return german ? std::format("Dem Gast fehlt die Kampagne {} {}.", d.id, d.host)
                              : std::format("The guest does not have the campaign {} {}.", d.id, d.host);
            }
            return german ? std::format("Kampagne {}: Der Gastgeber hat {}, der Gast hat {}.", d.id,
                                        d.host.empty() ? "keine" : d.host, d.guest)
                          : std::format("Campaign {}: the host has {}, the guest has {}.", d.id,
                                        d.host.empty() ? "none" : d.host, d.guest);
        case What::data:
            return german ? "Eure Spieldaten sind verschieden. Ihr könnt zusammen spielen. Angezeigte Reisezeiten "
                            "können um einen Spielzug abweichen, es gilt die des Gastgebers."
                          : "Your game data differ. You can play together. The turns shown for a journey may be one "
                            "off, those of the host count.";
    }
    return {};
}

}  // namespace openmoo2::app
