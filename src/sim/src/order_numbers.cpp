// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every kind of order with its numbers of ships, colonies and planets (order_numbers.hpp).
#include "openmoo2/sim/order_numbers.hpp"

#include <algorithm>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace openmoo2::sim {
namespace {

constexpr int kFirstShipCode = -100;  // a build list names ship n as -100 - n

template <class T, class... Ts>
constexpr bool kOneOf = (std::is_same_v<T, Ts> || ...);

// Changes the numbers of one order in place; `ok` turns false at the first one that is not known.
class Translator {
public:
    explicit Translator(const NumberMap& map) : map_(map) {}
    [[nodiscard]] bool ok() const noexcept { return ok_; }

    template <class T>
    void operator()(T& o) {
        if constexpr (std::is_same_v<T, SetBuildQueue>) {
            one(map_.colony, o.colony);
            for (std::int16_t& item : o.items) {
                code(item);
            }
            for (RefitOrder& refit : o.refits) {
                one(map_.ship, refit.ship);
            }
            for (ShipClick& click : o.clicks) {
                if (click.kind == ShipClick::Kind::refit_out || click.kind == ShipClick::Kind::refit_lost) {
                    one(map_.ship, click.number);
                }
            }
        } else if constexpr (kOneOf<T, BuyProduction, MoveColonists, SellBuilding, TreatConquered>) {
            one(map_.colony, o.colony);
        } else if constexpr (std::is_same_v<T, SendColonists>) {
            one(map_.colony, o.from);
            one(map_.colony, o.to);
        } else if constexpr (std::is_same_v<T, MoveShips>) {
            ships(o.ships, o.colonise_planet < 0);  // the first one gets the order to settle
            planet(o.colonise_planet);
        } else if constexpr (kOneOf<T, ScrapShips, PortalAttack>) {
            ships(o.ships);
        } else if constexpr (std::is_same_v<T, UnloadTransports>) {
            one(map_.colony, o.colony);
            ships(o.ships);
        } else if constexpr (kOneOf<T, ColoniseShip, RenameShip>) {
            one(map_.ship, o.ship);
        } else if constexpr (std::is_same_v<T, FoundByShip>) {
            one(map_.ship, o.ship);
            planet(o.planet);
        } else if constexpr (std::is_same_v<T, SettleStar>) {
            planet(o.planet);
        } else if constexpr (std::is_same_v<T, LeaderOrders>) {
            for (LeaderStep& step : o.steps) {
                if (step.action == LeaderAction::assign && map_.officer && map_.officer(step.leader)) {
                    one(map_.ship, step.target);
                }
            }
        } else {
            // Orders without such a number. A new one does not compile until it is named here or above.
            static_assert(
                kOneOf<T, ChooseResearch, ProposeTreaty, BreakTreaty, DeclareWar, Surrender, ToggleIgnore, SetSpyMode,
                       Demand, OfferGift, ExchangeTech, NameStar, SetTaxRate, ScrapFreighters, AnswerLeaderOffer,
                       StoreDesign, ReadReport, RelocateShips, EngageStar, ChoosePicksAgain, AnswerEmpire, TalkScene,
                       SendSpies, OpenBuildScreen, SeeColoniesList, LeaveGame, AnswerMod>,
                "an order whose numbers nobody translates");
        }
    }

private:
    void one(const NumberMap::One& map, std::uint16_t& number) {
        if (const auto other = map ? map(number) : std::nullopt) {
            number = *other;
        } else {
            ok_ = false;
        }
    }
    // A planet, or -1 = none.
    void planet(std::int16_t& number) {
        if (number >= 0) {
            auto n = static_cast<std::uint16_t>(number);
            one(map_.planet, n);
            number = static_cast<std::int16_t>(n);
        }
    }
    // An item of a build list; only the codes of ships hold a number.
    void code(std::int16_t& item) {
        if (item <= kFirstShipCode) {
            auto ship = static_cast<std::uint16_t>(kFirstShipCode - item);
            one(map_.ship, ship);
            item = static_cast<std::int16_t>(kFirstShipCode - static_cast<int>(ship));
        }
    }
    void ships(std::vector<std::uint16_t>& list, bool ascending = true) {
        for (std::uint16_t& ship : list) {
            one(map_.ship, ship);
        }
        if (ascending) {
            std::ranges::sort(list);
        }
    }

    const NumberMap& map_;
    bool ok_ = true;
};

}  // namespace

std::optional<Command> with_numbers(const Command& command, const NumberMap& map) {
    Command out = command;
    Translator translate(map);
    std::visit(translate, out.order);
    return translate.ok() ? std::optional{std::move(out)} : std::nullopt;
}

}  // namespace openmoo2::sim
