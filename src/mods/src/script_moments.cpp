// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What has happened since the scripts looked last (script_moments.hpp).
#include "script_moments.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <format>
#include <optional>
#include <tuple>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/map_counts.hpp"

namespace openmoo2::mods {
namespace {

using scripting::Event;
using scripting::EventInfo;

// Offsets in the records (docs/re/formats/save.md).
constexpr int kTechState = 0x117, kKnown = 3;
constexpr int kStarOrbits = 0x4A, kOrbits = 5;
constexpr int kPlanetColony = 0, kColonyOwner = 0, kColonyOutpost = 6;

constexpr std::string_view kPlanets = "seen planets ", kTechnologies = "seen technologies ";
constexpr std::size_t kPlanetsInLine = 1000;
constexpr std::size_t kMostPlanets = 20'000;  // far above every galaxy
constexpr std::size_t kBitsInDigit = 4;
constexpr std::size_t kDigits = SeenGame::kTechnologies / kBitsInDigit;
constexpr int kHex = 16;
constexpr char kNobody = '.', kFirstColony = 'a', kFirstOutpost = 'A';

// What a letter says about a planet; nothing = nobody writes it.
std::optional<SeenGame::Planet> planet_of(char letter) {
    if (letter == kNobody) {
        return SeenGame::Planet{};
    }
    for (const char first : {kFirstColony, kFirstOutpost}) {
        if (letter >= first && letter < first + sim::kMostEmpires) {
            return SeenGame::Planet{.owner = static_cast<std::int8_t>(letter - first),
                                    .outpost = first == kFirstOutpost};
        }
    }
    return std::nullopt;
}

// The digits of one empire, the lowest numbers first. Nobody can come to know technology 0.
std::optional<std::bitset<SeenGame::kTechnologies>> technologies_of(std::string_view digits) {
    std::bitset<SeenGame::kTechnologies> out;
    if (digits.size() != kDigits) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < kDigits; ++i) {
        unsigned value = 0;
        const char* const at = digits.data() + i;
        if (const auto [end, error] = std::from_chars(at, at + 1, value, kHex); error != std::errc{} || end != at + 1) {
            return std::nullopt;
        }
        for (std::size_t bit = 0; bit < kBitsInDigit; ++bit) {
            out[i * kBitsInDigit + bit] = ((value >> bit) & 1U) != 0;
        }
    }
    return out[0] ? std::nullopt : std::optional{out};
}

std::optional<SeenGame> seen_in(std::span<const std::string> lines) {
    SeenGame out;
    for (const std::string& line : lines) {
        const std::string_view text = line;
        if (text.starts_with(kPlanets) && out.technologies.empty()) {
            for (const char letter : text.substr(kPlanets.size())) {
                const auto planet = planet_of(letter);
                if (!planet || out.planets.size() >= kMostPlanets) {
                    return std::nullopt;
                }
                out.planets.push_back(*planet);
            }
            continue;
        }
        const auto known =
            text.starts_with(kTechnologies) ? technologies_of(text.substr(kTechnologies.size())) : std::nullopt;
        if (!known || out.technologies.size() >= static_cast<std::size_t>(sim::kMostEmpires)) {
            return std::nullopt;
        }
        out.technologies.push_back(*known);
    }
    const auto stranger = [&out](const SeenGame::Planet& p) {
        return p.owner >= static_cast<int>(out.technologies.size());
    };
    if (out.planets.empty() || out.technologies.empty() || std::ranges::any_of(out.planets, stranger)) {
        return std::nullopt;
    }
    return out;
}

// Founded and lost: a planet that changes hands is both. An outpost that becomes a colony of its empire is founded.
void add_colonies(const sim::TurnState& game, const SeenGame& before, const SeenGame& now, std::int64_t turn,
                  std::vector<EventInfo>& out) {
    for (int star = 0; star < game.num_stars; ++star) {
        for (int orbit = 0; orbit < kOrbits; ++orbit) {
            const int number = planet_at(game, star, orbit);
            if (number < 0) {
                continue;
            }
            const SeenGame::Planet was = before.planets.at(static_cast<std::size_t>(number));
            const SeenGame::Planet is = now.planets.at(static_cast<std::size_t>(number));
            const auto tell = [&](Event event, const SeenGame::Planet& p) {
                out.push_back({.event = event,
                               .turn = turn,
                               .who = p.owner + 1,
                               .star = star + 1,
                               .planet = orbit + 1,
                               .outpost = p.outpost});
            };
            const bool same_owner = was.owner == is.owner;
            if (was != is && was.owner >= 0 && !(same_owner && was.outpost)) {
                tell(Event::colony_lost, was);
            }
            if (was != is && is.owner >= 0 && !(same_owner && is.outpost)) {
                tell(Event::colony_founded, is);
            }
        }
    }
}

void add_technologies(const SeenGame& before, const SeenGame& now, std::int64_t turn, std::vector<EventInfo>& out) {
    for (std::size_t who = 0; who < now.technologies.size(); ++who) {
        const auto fresh = now.technologies[who] & ~before.technologies[who];
        for (std::size_t n = 0; fresh.any() && n < fresh.size(); ++n) {
            if (fresh[n]) {
                out.push_back({.event = Event::technology_known,
                               .turn = turn,
                               .who = static_cast<std::int64_t>(who) + 1,
                               .technology = static_cast<std::int64_t>(n)});
            }
        }
    }
}

// The turn reports each battle twice: who attacks whom, then how it has ended, which only real battles get (nobody
// fights for a place without ships and defences).
void add_battles(const sim::TurnState& game, std::int64_t turn, std::vector<EventInfo>& out) {
    constexpr std::int64_t kFought = 1;  // the first value of the report "battles" that names both sides
    const sim::EmpireLayout& layout = sim::layout_of(game.players);
    const auto number = [&](std::int64_t side) {
        const bool empire = side >= 0 && side < game.num_players && layout.empire(static_cast<int>(side));
        return empire ? side + 1 : std::int64_t{0};
    };
    std::int64_t attacker = -1;
    for (const sim::TurnEffect& e : game.effects) {
        const std::string_view source = e.source;
        if (source == "battles" && e.v.size() >= 4 && e.v[0] == kFought) {
            attacker = e.v[1];
            continue;
        }
        if (source != sim::kMapCountEffect || e.v.size() < 4) {
            continue;
        }
        const auto kind = static_cast<sim::MapCountKind>(e.v[0]);
        if (kind != sim::MapCountKind::battle_won && kind != sim::MapCountKind::battle_drawn) {
            continue;
        }
        const std::int64_t first = e.v[1], second = e.v[2], star = e.v[3];  // the winner; of a draw the attacker
        const bool second_attacks = attacker == second;
        out.push_back({.event = Event::battle_fought,
                       .turn = turn,
                       .star = star >= 0 && star < game.num_stars ? star + 1 : 0,  // else the home of the invaders
                       .attacks = number(second_attacks ? second : first),
                       .defends = number(second_attacks ? first : second),
                       .winner = kind == sim::MapCountKind::battle_won ? number(first) : 0});
    }
}

}  // namespace

int planet_at(const sim::TurnState& game, int star, int orbit) {
    if (star < 0 || star >= game.num_stars || orbit < 0 || orbit >= kOrbits) {
        return -1;
    }
    const int planet = game.stars.i16(star, kStarOrbits + 2 * orbit);
    return planet >= 0 && planet < game.num_planets ? planet : -1;
}

SeenGame see(const sim::TurnState& game) {
    SeenGame out;
    out.planets.resize(static_cast<std::size_t>(std::max(game.num_planets, 0)));
    for (std::size_t p = 0; p < out.planets.size(); ++p) {
        const int colony = game.planets.i16(static_cast<int>(p), kPlanetColony);
        const int owner = colony >= 0 && colony < game.num_colonies ? game.colonies.i8(colony, kColonyOwner) : -1;
        if (owner >= 0 && owner < game.num_players) {
            out.planets[p] = {.owner = static_cast<std::int8_t>(owner),
                              .outpost = game.colonies.u8(colony, kColonyOutpost) != 0};
        }
    }
    out.technologies.resize(static_cast<std::size_t>(std::max(game.num_players, 0)));
    for (std::size_t who = 0; who < out.technologies.size(); ++who) {
        for (std::size_t n = 1; n < SeenGame::kTechnologies; ++n) {
            out.technologies[who][n] =
                game.players.u8(static_cast<int>(who), kTechState + static_cast<int>(n)) == kKnown;
        }
    }
    return out;
}

std::vector<std::string> seen_lines(const SeenGame& seen) {
    std::vector<std::string> out;
    for (std::size_t p = 0; p < seen.planets.size(); ++p) {
        if (p % kPlanetsInLine == 0) {
            out.emplace_back(kPlanets);
        }
        const SeenGame::Planet& planet = seen.planets[p];
        const char first = planet.outpost ? kFirstOutpost : kFirstColony;
        out.back() += planet.owner < 0 ? kNobody : static_cast<char>(first + planet.owner);
    }
    for (const auto& known : seen.technologies) {
        std::string line{kTechnologies};
        for (std::size_t i = 0; i < kDigits; ++i) {
            unsigned value = 0;
            for (std::size_t bit = 0; bit < kBitsInDigit; ++bit) {
                value |= known[i * kBitsInDigit + bit] ? 1U << bit : 0U;
            }
            line += std::format("{:x}", value);
        }
        out.push_back(std::move(line));
    }
    return out;
}

std::shared_ptr<const SeenGame> read_seen(std::span<const std::string> lines) {
    if (lines.empty()) {
        return nullptr;
    }
    auto seen = seen_in(lines);
    if (!seen) {
        OPENMOO2_LOG_WARN("mods", "what the scripts of the save saw last is damaged: they look anew");
        return nullptr;
    }
    return std::make_shared<const SeenGame>(std::move(*seen));
}

std::vector<EventInfo> happenings(const sim::TurnState& game, const SeenGame* seen, std::int64_t turn) {
    std::vector<EventInfo> out;
    if (seen != nullptr) {
        const SeenGame now = see(game);
        if (seen->planets.size() == now.planets.size() && seen->technologies.size() == now.technologies.size()) {
            add_colonies(game, *seen, now, turn, out);
            add_technologies(*seen, now, turn, out);
        } else {
            OPENMOO2_LOG_WARN(
                "mods", "the scripts saw {} planets and {} empires last, the game has {} and {}: they look anew",
                seen->planets.size(), seen->technologies.size(), now.planets.size(), now.technologies.size());
        }
    }
    add_battles(game, turn, out);
    std::ranges::stable_sort(out, {}, [](const EventInfo& e) {
        return std::tuple{e.event, e.who, e.star, e.planet, e.technology, e.attacks, e.defends, e.winner};
    });
    return out;
}

// A script cannot count back to the seed of the galaxy. A person can, with some throws and much calculating, for the
// seed has only 32 bits; in a game for one he has the save anyway. A network game needs a secret beginning (#2803).
std::uint64_t first_dice(std::string_view mark, std::uint32_t galaxy_seed) {
    constexpr std::size_t kHexOfRow = 16;
    const std::string hash = sha256_hex(std::format("OpenMOO2 dice of a script, 1\n{}\n{}", mark, galaxy_seed));
    std::uint64_t out = 0;
    std::from_chars(hash.data(), hash.data() + kHexOfRow, out, kHex);
    return out;
}

}  // namespace openmoo2::mods
