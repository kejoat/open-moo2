// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A new game that has not been made yet (game_to_be.hpp).
#include "openmoo2/app/game_to_be.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/net/wire.hpp"
#include "openmoo2/sim/colony_view.hpp"

namespace openmoo2::app {
namespace {

// A name as the boxes of a new game hand it on and the record of an empire holds it.
bool possible_name(const std::string& name) {
    constexpr std::size_t kMostLetters = 19;
    return name.size() <= kMostLetters && net::signs_allowed(name, net::Signs::printed);
}

// The banners that the page offers. With a random number of empires only those that every game has, or it would tell of
// more.
std::size_t banners_of(const sim::NewGameSettings& settings) {
    return settings.random_players ? sim::kBannerCount : sim::banner_count(settings.players);
}

}  // namespace

GameToBe::GameToBe(const sim::NewGameSettings& settings, Measure measure, Make make)
    : settings_(settings), measure_(std::move(measure)), make_(std::move(make)) {
    for (std::size_t n = 0; n < kLeastSeats; ++n) {
        seats_[static_cast<sim::PlayerId>(n)] = std::nullopt;
    }
}

bool GameToBe::has(int seat) const noexcept {
    return seat >= 0 && seat < sim::kMostEmpires && seats_.contains(static_cast<sim::PlayerId>(seat));
}

std::vector<sim::PlayerId> GameToBe::seats() const {
    std::vector<sim::PlayerId> out;
    for (const auto& [number, choice] : seats_) {
        out.push_back(number);
    }
    return out;
}

const NewGameChoices* GameToBe::choice(sim::PlayerId seat) const noexcept {
    const auto it = seats_.find(seat);
    return it != seats_.end() && it->second ? &*it->second : nullptr;
}

bool GameToBe::all_chosen() const noexcept {
    return std::ranges::all_of(seats_, [](const auto& seat) { return seat.second.has_value(); });
}

std::vector<NewGameChoices> GameToBe::others(sim::PlayerId seat) const {
    std::vector<NewGameChoices> out;
    for (const auto& [number, choice] : seats_) {
        if (number != seat && choice) {
            out.push_back(*choice);
        }
    }
    return out;
}

int GameToBe::computers() const noexcept {
    return std::max(int{settings_.players} - static_cast<int>(seats_.size()), 0);
}

// Everybody has a race and a banner that nobody else has.
std::size_t GameToBe::most_seats() const noexcept {
    return std::min({std::size_t{settings_.players}, std::size_t{sim::kRaceCount}, banners_of(settings_)});
}

bool GameToBe::can_add() const noexcept {
    return seats_.size() < most_seats();
}

std::optional<sim::PlayerId> GameToBe::add() {
    if (!can_add()) {
        return std::nullopt;
    }
    sim::PlayerId number = 0;
    while (seats_.contains(number)) {
        ++number;
    }
    seats_[number] = std::nullopt;
    return number;
}

bool GameToBe::can_remove(sim::PlayerId seat) const noexcept {
    return seat != 0 && seats_.contains(seat) && seats_.size() > kLeastSeats;
}

bool GameToBe::remove(sim::PlayerId seat) {
    return can_remove(seat) && seats_.erase(seat) == 1;
}

bool GameToBe::possible(const NewGameChoices& choice) const {
    if (choice.race >= sim::kRaceCount || choice.banner >= banners_of(settings_) || choice.ruler_name.empty() ||
        choice.ruler_name.front() == ' ' || choice.ruler_name.back() == ' ' || !possible_name(choice.ruler_name) ||
        choice.names_unknown) {
        return false;
    }
    if (!choice.custom_picks) {
        return choice.custom_name.empty();
    }
    return possible_name(choice.custom_name) && choice.race < measure_.races.size() &&
           sim::race_can_be_made(measure_.costs, measure_.limits, *choice.custom_picks, measure_.races[choice.race]);
}

GameToBe::Verdict GameToBe::choose(sim::PlayerId seat, const NewGameChoices& choice) {
    const auto his = seats_.find(seat);
    if (his == seats_.end()) {
        return Verdict::no_seat;
    }
    if (!possible(choice)) {
        OPENMOO2_LOG_WARN("app", "seat {}: a choice that no new game could have (race {}, banner {}, own race {})",
                          seat, choice.race, choice.banner, choice.custom_picks.has_value());
        return Verdict::impossible;
    }
    for (const auto& [number, other] : seats_) {
        if (number == seat || !other) {
            continue;
        }
        if (other->race == choice.race) {
            return Verdict::race_gone;
        }
    }
    for (const auto& [number, other] : seats_) {
        if (number != seat && other && other->banner == choice.banner) {
            return Verdict::banner_gone;
        }
    }
    OPENMOO2_LOG_INFO("app", "seat {}: race {} with banner {} is chosen", seat, choice.race, choice.banner);
    his->second = choice;
    return Verdict::taken;
}

void GameToBe::forget(sim::PlayerId seat) {
    if (const auto his = seats_.find(seat); his != seats_.end()) {
        his->second.reset();
    }
}

std::map<sim::PlayerId, sim::PlayerId> GameToBe::empires() const {
    std::map<sim::PlayerId, sim::PlayerId> out;
    sim::PlayerId empire = 0;
    for (const auto& [number, choice] : seats_) {
        out[number] = empire++;
    }
    return out;
}

GameToBe::Made GameToBe::make() const {
    if (!make_ || !all_chosen()) {
        return Unexpected<std::string>{"not everybody has chosen a race yet"};
    }
    std::vector<NewGameChoices> people;
    for (const auto& [number, choice] : seats_) {
        people.push_back(*choice);
    }
    return make_(people);
}

}  // namespace openmoo2::app
