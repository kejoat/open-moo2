// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What came from another computer against what this one knows (door_check.hpp).
#include "door_check.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <variant>

#include "openmoo2/save/colonies_list.hpp"

namespace openmoo2::app {
namespace {

// A design that an order brings along has to be one that a slot of his has held in this turn. The bytes of the game
// take its place, so price, speed and arcs are the game's; only the name can come in the signs of another language.
bool take_held_design(const ToldHim& told, sim::DesignRecordBytes& design) {
    constexpr std::ptrdiff_t kName = 16;
    auto own = std::ranges::find(told.designs, design);
    if (own == told.designs.end()) {
        own = std::ranges::find_if(told.designs, [&design](const sim::DesignRecordBytes& held) {
            return std::equal(held.begin() + kName, held.end(), design.begin() + kName);
        });
    }
    if (own == told.designs.end()) {
        return false;
    }
    design = *own;
    return true;
}

}  // namespace

std::optional<OrderFault> check_what_came(const ToldHim& told, const save::SaveFile& his_copy, sim::Command& command) {
    if (command.consent) {  // only the other one can say what he answers, from his own computer (step 8 of the plan)
        return OrderFault{sim::CommandRefusal::not_possible,
                          "the answer of another person does not come with an order"};
    }
    if (auto* queue = std::get_if<sim::SetBuildQueue>(&command.order)) {
        // Only Classic tells the clicks of the build screen (#2128), and no game of Classic is played over a line.
        if (!queue->clicks.empty()) {
            return OrderFault{sim::CommandRefusal::bad_item, "the clicks of a Classic game"};
        }
        bool his = true;
        for (sim::KeptDesign& kept : queue->kept) {
            his = his && take_held_design(told, kept.design);
        }
        for (sim::RefitOrder& refit : queue->refits) {
            his = his && (!refit.kept || take_held_design(told, *refit.kept));
        }
        if (!his) {
            return OrderFault{sim::CommandRefusal::bad_design, "a design that none of his slots has held in this turn"};
        }
    }
    if (auto* opened = std::get_if<sim::OpenBuildScreen>(&command.order)) {
        // The luck of a design starts from the colony shown before. An honest program can name one that is lost by now,
        // or of the game before: so any other number is no fault, it counts like none shown yet.
        const auto& colonies = his_copy.colonies;
        if (opened->seed_colony >= colonies.size() || !colonies[opened->seed_colony].used()) {
            opened->seed_colony = 0;
        }
    }
    if (const auto* swap = std::get_if<sim::ExchangeTech>(&command.order)) {
        // The rules look at each of the two technologies; which one the empire wants for which only its list says.
        const auto lines = told.exchange.find(swap->other);
        if (lines == told.exchange.end() || !lines->second.contains({swap->take, swap->give})) {
            return OrderFault{
                sim::CommandRefusal::not_possible,
                std::format("empire {} has not offered technology {} for {}", swap->other, swap->take, swap->give)};
        }
    }
    return std::nullopt;
}

void note_designs(ToldHim& told, const save::SaveFile& game, sim::PlayerId empire) {
    constexpr std::size_t kSlots = 6;
    for (std::size_t slot = 0; slot < kSlots; ++slot) {
        sim::DesignRecordBytes design{};
        for (std::size_t b = 0; b < design.size(); ++b) {
            design[b] = game.players[empire].raw[save::kPlayerDesignNamesOffset + slot * design.size() + b];
        }
        if (std::ranges::find(told.designs, design) == told.designs.end()) {
            told.designs.push_back(design);
        }
    }
}

void note_exchange(ToldHim& told, const sim::Command& command, const sim::CommandResult& result) {
    const auto other = std::visit(
        [](const auto& order) -> std::optional<std::uint8_t> {
            if constexpr (requires { order.other; }) {
                return order.other;
            } else {
                return std::nullopt;
            }
        },
        command.order);
    if (!other) {
        return;
    }
    auto& lines = told.exchange[*other];
    if (result.exchange_lines) {
        lines.clear();
        lines.insert(result.exchange_lines->begin(), result.exchange_lines->end());
    }
    std::erase_if(lines, [&](const auto& line) {
        return std::ranges::find(result.exchange_lines_gone, line.first) != result.exchange_lines_gone.end();
    });
}

}  // namespace openmoo2::app
