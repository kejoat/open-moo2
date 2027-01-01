// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Neutral words for the numbers in the log (log_words.hpp).
#include "openmoo2/sim/log_words.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <type_traits>
#include <variant>

namespace openmoo2::sim {

// The codes below 0 as the build screen lists them; buildings above; ships by their record.
std::string queue_words(int code) {
    if (code > 0) {
        return "building";
    }
    if (code <= -100) {
        return std::format("ship record {}", -code - 100);
    }
    if (code <= -50) {
        return std::format("ship of design slot {}", -50 - code);
    }
    switch (code) {
        case -1:
            return "empty";
        case -2:
            return "trade goods";
        case -3:
            return "housing";
        case -4:
        case -5:
        case -6:
            return "special population item";
        case -7:
            return "spy";
        case -8:
            return "refit";
        case -9:
            return "list gap";
        case -10:
            return "repeat the item before";
        case -11:
            return "troop transport";
        case -12:
            return "colony ship";
        case -13:
            return "special item 13";
        case -15:
            return "freighter fleet";
        case -16:
            return "ship of the largest hull";
        case -17:
            return "outpost ship";
        default:
            return "unknown item";
    }
}

std::string queue_text(std::span<const std::int16_t> codes) {
    std::string out;
    for (const std::int16_t code : codes) {
        if (code != kQueueEmpty) {
            out += std::format("{}{} {}", out.empty() ? "" : ", ", code, queue_words(code));
        }
    }
    return out.empty() ? "empty" : out;
}

std::string command_log_text(const Command& command) {
    const auto player = command.player;
    if (const auto* ship = std::get_if<RenameShip>(&command.order)) {
        return std::format("rename-ship by {}, ship {}", player, ship->ship);
    }
    if (std::holds_alternative<NameStar>(command.order)) {
        return std::format("name-star by {}", player);
    }
    if (const auto* design = std::get_if<StoreDesign>(&command.order)) {
        return std::format("{} by {}, slot {}", design->filled ? "design-fill" : "design", player, design->slot);
    }
    if (const auto* queue = std::get_if<SetBuildQueue>(&command.order);
        queue != nullptr &&
        !(queue->refits.empty() && queue->kept.empty() &&
          std::ranges::none_of(queue->clicks, [](const ShipClick& c) { return c.design.has_value(); }))) {
        return std::format("build-queue with refits or kept designs by {}, colony {}", player, queue->colony);
    }
    return to_text(command);
}

std::string_view order_words(const Command& command) noexcept {
    return std::visit(
        [](const auto& order) -> std::string_view {
            using T = std::decay_t<decltype(order)>;
            if constexpr (std::is_same_v<T, SetBuildQueue>) {
                return "build queue";
            } else if constexpr (std::is_same_v<T, BuyProduction>) {
                return "buy production";
            } else if constexpr (std::is_same_v<T, MoveColonists>) {
                return "colonists change jobs";
            } else if constexpr (std::is_same_v<T, ChooseResearch>) {
                return "research choice";
            } else if constexpr (std::is_same_v<T, MoveShips>) {
                return "ships move";
            } else if constexpr (std::is_same_v<T, ProposeTreaty>) {
                return "treaty proposal";
            } else if constexpr (std::is_same_v<T, BreakTreaty>) {
                return "treaty ended";
            } else if constexpr (std::is_same_v<T, DeclareWar>) {
                return "declaration of war";
            } else if constexpr (std::is_same_v<T, Surrender>) {
                return "surrender";
            } else if constexpr (std::is_same_v<T, ToggleIgnore>) {
                return "ignore an empire";
            } else if constexpr (std::is_same_v<T, SetSpyMode>) {
                return "spy mission";
            } else if constexpr (std::is_same_v<T, SendSpies>) {
                return "spies sent";
            } else if constexpr (std::is_same_v<T, Demand>) {
                return "demand";
            } else if constexpr (std::is_same_v<T, OfferGift>) {
                return "gift";
            } else if constexpr (std::is_same_v<T, ExchangeTech>) {
                return "technology exchange";
            } else if constexpr (std::is_same_v<T, ColoniseShip>) {
                return "answer about settling with a ship";
            } else if constexpr (std::is_same_v<T, SettleStar>) {
                return "planet choice at a star";
            } else if constexpr (std::is_same_v<T, FoundByShip>) {
                return "colony founded by a ship";
            } else if constexpr (std::is_same_v<T, NameStar>) {
                return "star named";
            } else if constexpr (std::is_same_v<T, SetTaxRate>) {
                return "tax rate";
            } else if constexpr (std::is_same_v<T, ScrapFreighters>) {
                return "freighters scrapped";
            } else if constexpr (std::is_same_v<T, LeaderOrders>) {
                return "leader orders";
            } else if constexpr (std::is_same_v<T, AnswerLeaderOffer>) {
                return "answer to a leader offer";
            } else if constexpr (std::is_same_v<T, SendColonists>) {
                return "colonists sent to another colony";
            } else if constexpr (std::is_same_v<T, SellBuilding>) {
                return "building sold";
            } else if constexpr (std::is_same_v<T, StoreDesign>) {
                return "ship design stored";
            } else if constexpr (std::is_same_v<T, ReadReport>) {
                return "report marked as read";
            } else if constexpr (std::is_same_v<T, ScrapShips>) {
                return "ships scrapped";
            } else if constexpr (std::is_same_v<T, RelocateShips>) {
                return "new ships relocated";
            } else if constexpr (std::is_same_v<T, EngageStar>) {
                return "attack at a star";
            } else if constexpr (std::is_same_v<T, UnloadTransports>) {
                return "transports unloaded";
            } else if constexpr (std::is_same_v<T, PortalAttack>) {
                return "attack through the portal";
            } else if constexpr (std::is_same_v<T, TreatConquered>) {
                return "fate of a conquered colony";
            } else if constexpr (std::is_same_v<T, ChoosePicksAgain>) {
                return "race picks chosen again";
            } else if constexpr (std::is_same_v<T, RenameShip>) {
                return "ship renamed";
            } else if constexpr (std::is_same_v<T, AnswerEmpire>) {
                return "answer to another empire";
            } else if constexpr (std::is_same_v<T, OpenBuildScreen>) {
                return "build screen opened";
            } else if constexpr (std::is_same_v<T, SeeColoniesList>) {
                return "colonies list opened";
            } else if constexpr (std::is_same_v<T, LeaveGame>) {
                return "a person leaves the game";
            } else if constexpr (std::is_same_v<T, AnswerMod>) {
                return "answer to a mod";
            } else {
                static_assert(std::is_same_v<T, TalkScene>);
                return "talk opened or closed";
            }
        },
        command.order);
}

std::string message_words(const Message& m) {
    static constexpr std::array<std::string_view, 24> kKinds{"colony",
                                                             "kind 1",
                                                             "kind 2",
                                                             "kind 3",
                                                             "treasury",
                                                             "kind 5",
                                                             "ship scrapped",
                                                             "colony lost",
                                                             "flux",
                                                             "space monster",
                                                             "spy lost",
                                                             "defending spies lost",
                                                             "kind 12",
                                                             "kind 13",
                                                             "losses in a retreat",
                                                             "spy caught",
                                                             "anomaly",
                                                             "treaty",
                                                             "monster appears",
                                                             "monster leaves",
                                                             "artifacts",
                                                             "joke",
                                                             "leader dismissed",
                                                             "war after an election"};
    static constexpr std::array<std::string_view, 12> kNotes{"building scrapped",
                                                             "production finished",
                                                             "population annihilated",
                                                             "population assimilated",
                                                             "starvation",
                                                             "settlers arrived",
                                                             "plague",
                                                             "population boom",
                                                             "comet",
                                                             "uprising",
                                                             "no room",
                                                             "population replaced"};
    const auto at = static_cast<std::size_t>(m.kind);
    std::string out{m.kind >= 0 && at < kKinds.size() ? kKinds[at] : std::string_view{"unknown kind"}};
    if (m.kind == static_cast<int>(MessageKind::colony)) {
        const auto note = static_cast<std::size_t>(m.u8(3));
        out += std::format(": {} at planet {}", note < kNotes.size() ? kNotes[note] : std::string_view{"unknown note"},
                           colony_message_planet(m.u8(2), m.u8(kColonyExtra)));
    }
    out += std::format(" (kind {}, values {} {} {} {} {} {} {} {})", m.kind, m.f[0], m.f[1], m.f[2], m.f[3], m.f[4],
                       m.f[5], m.f[6], m.f[7]);
    return out;
}

std::string_view winner_words(int result) noexcept {
    return result > 0 ? "attacker won" : result < 0 ? "defender won" : "no winner";
}

std::string_view treaty_words(int kind) noexcept {
    switch (kind) {
        case 1:
            return "non-aggression pact";
        case 2:
            return "alliance";
        case 3:
            return "peace";
        case 7:
            return "trade treaty";
        case 8:
            return "research treaty";
        case 9:
            return "tribute";
        default:
            return "unknown treaty";
    }
}

}  // namespace openmoo2::sim
