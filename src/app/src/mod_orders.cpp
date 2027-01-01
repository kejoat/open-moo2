// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Orders of a mod's script for the player (mod_orders.hpp).
#include "mod_orders.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <set>
#include <type_traits>
#include <utility>
#include <variant>

#include "build_screen_parts.hpp"
#include "mod_scripts.hpp"
#include "mod_windows.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/save/build_screen.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/colony_orders.hpp"
#include "openmoo2/sim/fleet_orders.hpp"
#include "openmoo2/sim/outlook.hpp"

namespace openmoo2::app {
namespace {

using mods::WindowOrder;
using Kind = mods::WindowOrder::Kind;

static_assert(mods::kOrderMoments.size() == 2, "one switch for each moment");
constexpr std::string_view kAgreed = "agreed";  // an order that binds, behind his yes

// ---- the switches ----

// "<mark>:press": which text, and what it may.
std::string name_of(const mods::Mod& mod, OrderSwitch which) {
    return std::format("{}:{}", mods::script_mark(mod), mods::kOrderMoments.at(static_cast<std::size_t>(which)));
}

std::vector<std::string> names_in(std::string_view list) {
    std::vector<std::string> out;
    while (!list.empty()) {
        const std::size_t end = std::min(list.find(' '), list.size());
        if (end > 0) {
            out.emplace_back(list.substr(0, end));
        }
        list.remove_prefix(std::min(end + 1, list.size()));
    }
    return out;
}

// ---- what he ordered himself ----

// The things that he gave an order for since the last start of his turn. A mod that acts by itself leaves them alone.
// Taken from the journal, which stands in the save: so a loaded game gives the same orders again.
struct OwnOrders {
    bool tax = false, research = false;
    std::set<std::uint16_t> colonies{};
    std::set<std::uint16_t> ships{};
    std::set<std::uint8_t> leaders{};
};

// The orders of this turn and of the one before as whole texts: a long one has several lines.
std::vector<std::string> late_orders(const Session& session) {
    const std::int64_t now = save::full_stardate(*session.save);
    std::vector<std::string> out;
    std::size_t first = session.journal.size();
    const auto late = [now](std::string_view line) {
        return line.starts_with(std::format("{} ", now)) || line.starts_with(std::format("{} ", now - 1));
    };
    while (first > 0 && late(session.journal[first - 1])) {
        --first;
    }
    for (std::size_t i = first; i < session.journal.size(); ++i) {
        std::string_view line = session.journal[i];
        line.remove_prefix(line.find(' ') + 1);
        if (line.starts_with("+ ") && !out.empty()) {
            out.back() += " ";
            out.back() += line.substr(2);
        } else {
            out.emplace_back(line);
        }
    }
    return out;
}

void note_own(OwnOrders& own, const sim::Command& command) {
    const auto ships = [&own](const std::vector<std::uint16_t>& all) { own.ships.insert(all.begin(), all.end()); };
    std::visit(
        [&](const auto& o) {
            using T = std::decay_t<decltype(o)>;
            if constexpr (std::is_same_v<T, sim::SetTaxRate>) {
                own.tax = true;
            } else if constexpr (std::is_same_v<T, sim::ChooseResearch>) {
                own.research = true;
            } else if constexpr (std::is_same_v<T, sim::SetBuildQueue> || std::is_same_v<T, sim::BuyProduction> ||
                                 std::is_same_v<T, sim::MoveColonists> || std::is_same_v<T, sim::SellBuilding>) {
                own.colonies.insert(o.colony);
            } else if constexpr (std::is_same_v<T, sim::SendColonists>) {
                own.colonies.insert({o.from, o.to});
            } else if constexpr (std::is_same_v<T, sim::MoveShips>) {
                ships(o.ships);
            } else if constexpr (std::is_same_v<T, sim::LeaderOrders>) {
                for (const sim::LeaderStep& step : o.steps) {
                    own.leaders.insert(step.leader);
                }
            }
        },
        command.order);
}

// Read from the end, for a line of a mod stands behind the orders that it speaks of. What he had ordered by pressing a
// button is his own, too.
OwnOrders own_orders(const Session& session) {
    OwnOrders out;
    const std::vector<std::string> orders = late_orders(session);
    std::size_t of_mod = 0;
    for (std::size_t i = orders.size(); i > 0; --i) {
        const std::string& line = orders[i - 1];
        if (line.starts_with(kModOrders)) {
            const std::vector<std::string> words = names_in(line);
            constexpr std::size_t kWords = 4;
            if (words.size() == kWords && words[3] == mods::kOrderMoments[1]) {
                of_mod += static_cast<std::size_t>(std::strtoul(words[2].c_str(), nullptr, 10));
            }
            continue;
        }
        const auto command = sim::parse_command(line);
        if (!command || command->player != session.viewer) {
            continue;  // of a script at the end of a turn
        }
        if (of_mod > 0) {
            --of_mod;
        } else {
            note_own(out, *command);
        }
    }
    return out;
}

// ---- one order ----

// What an order became on its way to the game.
enum class Why : std::uint8_t {
    given,
    nothing,       // it would change nothing: not given, not counted
    not_possible,  // the rules say no, or what it names is gone since
    own,           // he has ordered something for it himself
    debt,          // it would bring debts, and then the rules sell, scrap and dismiss
    famine,        // people would starve
    stopped,       // too many before it would have brought debts or famine: not tried
    limit,         // more orders of the game than one press may give
    guard,         // the last armed ship of a colony stays
};

// Gives the orders of one press or of one start of a turn, one after the other.
class Giver {
public:
    Giver(Session& session, const mods::WindowFacts& facts, const WindowKeys& keys, bool by_itself)
        : session_(session), facts_(facts), o_(*facts.orders), keys_(keys), by_itself_(by_itself) {
        if (by_itself) {
            own_ = own_orders(session);
        }
    }
    std::size_t commands = 0;  // orders of the game: one of the script can be several
    std::int64_t spent = 0;
    [[nodiscard]] std::int64_t treasury_now() const { return treasury(); }

    // Gives one; `text` gets what it does, in words.
    Why give(const WindowOrder& order, std::string& text) {
        text = words(order);  // fetches the lists that the order is about, too
        switch (order.kind) {
            case Kind::tax:
                return tax(order);
            case Kind::research: {
                const auto [field, app] = keys_.choices.at(order.thing - 1);
                return own_.research ? Why::own : issue(sim::ChooseResearch{.field = field, .app = app});
            }
            case Kind::build:
                return build(order);
            case Kind::unbuild:
                return unbuild(order);
            case Kind::buy:
                return buy(order, text);
            case Kind::people:
                return people(order, text);
            case Kind::send:
                return send(order, text);
            case Kind::post:
                return post(order);
            case Kind::war:
                return issue(sim::DeclareWar{.other = keys_.empires.at(order.thing - 1), .at_once = false});
            case Kind::scrap:
                return issue(sim::ScrapShips{.ships = keys_.fleets.at(order.thing - 1)});
            case Kind::sell:
                return issue(sim::SellBuilding{.colony = colony(order.thing),
                                               .building = static_cast<std::uint8_t>(order.amount)});
            case Kind::dismiss:
                return issue(sim::LeaderOrders{
                    .steps = {{.action = sim::LeaderAction::dismiss, .leader = keys_.leaders.at(order.thing - 1)}}});
        }
        return Why::not_possible;
    }

    // What it does, as the log, the note and the question say it: names of the game and words of the program.
    [[nodiscard]] std::string words(const WindowOrder& order) const {
        need_for(order.kind);
        const bool de = session_.language == Language::german;
        const auto at = [&](std::size_t place) { return facts_.colonies.at(place - 1).name; };
        const auto item = [&](std::int64_t number) {
            const auto found = o_.items.find(number);
            return found == o_.items.end() ? std::string{"?"} : found->second;
        };
        constexpr std::array<std::string_view, 3> kJobs{"farmers", "workers", "scientists"};
        constexpr std::array<std::string_view, 3> kBerufe{"Bauern", "Arbeitern", "Wissenschaftlern"};
        switch (order.kind) {
            case Kind::tax:
                return de ? std::format("Steuersatz {} % statt {} %", order.amount, tax_now())
                          : std::format("tax rate {}% instead of {}%", order.amount, tax_now());
            case Kind::research:
                return std::format("{}: {}", de ? "Forschung" : "research", o_.choices.at(order.thing - 1).name);
            case Kind::build:
                return std::format("{}: {} {}", at(order.thing), item(order.amount),
                                   de ? "in die Bauliste" : "into the building list");
            case Kind::unbuild:
                return std::format("{}: {} {}", at(order.thing), item(listed(order)),
                                   de ? "aus der Bauliste" : "out of the building list");
            case Kind::buy:
                return std::format("{}: {}", at(order.thing), de ? "Kauf" : "purchase");
            case Kind::people:
                return de ? std::format("{}: {} von {} zu {}", at(order.thing), order.amount, kBerufe.at(order.from),
                                        kBerufe.at(order.to))
                          : std::format("{}: {} from {} to {}", at(order.thing), order.amount, kJobs.at(order.from),
                                        kJobs.at(order.to));
            case Kind::send: {
                const mods::OrderFacts::Fleet& fleet = o_.fleets.at(order.thing - 1);
                return sent(static_cast<std::size_t>(fleet.ships), star(static_cast<std::size_t>(fleet.star)),
                            star(order.to));
            }
            case Kind::post:
                return order.to == 0 ? std::format("{} {}", leader(order.thing), de ? "in den Pool" : "to the pool")
                       : de          ? std::format("{} nach {}", leader(order.thing), at(order.to))
                                     : std::format("{} to {}", leader(order.thing), at(order.to));
            case Kind::war: {
                const std::string& name = facts_.empires.at(order.thing - 1).name;
                return de ? std::format("Krieg gegen {} erklären", name) : std::format("declare war on {}", name);
            }
            case Kind::scrap: {
                const mods::OrderFacts::Fleet& fleet = o_.fleets.at(order.thing - 1);
                const std::string where = star(static_cast<std::size_t>(fleet.star));
                return de ? std::format("{} bei {} verschrotten", ships(fleet.ships), where)
                          : std::format("scrap {} at {}", ships(fleet.ships), where);
            }
            case Kind::sell:
                return de ? std::format("{} auf {} verkaufen", item(order.amount), at(order.thing))
                          : std::format("sell {} on {}", item(order.amount), at(order.thing));
            case Kind::dismiss:
                return de ? std::format("{} entlassen", leader(order.thing))
                          : std::format("dismiss {}", leader(order.thing));
        }
        return {};
    }

private:
    // At his yes to an order the facts are new ones, and nobody has asked for a list of them yet.
    void need_for(Kind kind) const {
        using Part = mods::OrderPart;
        switch (kind) {
            case Kind::tax:
            case Kind::war:
                break;
            case Kind::research:
                o_.need(Part::choices);
                break;
            case Kind::build:
            case Kind::unbuild:
            case Kind::buy:
            case Kind::people:
            case Kind::sell:
                o_.need(Part::colonies);
                o_.need(Part::items);
                break;
            case Kind::send:
            case Kind::scrap:
                o_.need(Part::stars);
                break;
            case Kind::post:
            case Kind::dismiss:
                o_.need(Part::colonies);
                o_.need(Part::leaders);
                break;
        }
    }
    [[nodiscard]] std::uint16_t colony(std::size_t place) const { return keys_.colonies.at(place - 1); }
    [[nodiscard]] std::string star(std::size_t place) const { return o_.stars.at(place - 1).name; }
    [[nodiscard]] std::string leader(std::size_t place) const { return o_.leaders.at(place - 1).name; }
    [[nodiscard]] std::string ships(std::int64_t n) const {
        const bool de = session_.language == Language::german;
        return n == 1 ? std::string{de ? "1 Schiff" : "1 ship"} : std::format("{} {}", n, de ? "Schiffe" : "ships");
    }
    [[nodiscard]] std::string sent(std::size_t n, std::string_view from, std::string_view to) const {
        return session_.language == Language::german
                   ? std::format("{} von {} nach {}", ships(static_cast<std::int64_t>(n)), from, to)
                   : std::format("{} from {} to {}", ships(static_cast<std::int64_t>(n)), from, to);
    }
    [[nodiscard]] std::int64_t listed(const WindowOrder& order) const {
        return o_.colonies.at(order.thing - 1).list.at(static_cast<std::size_t>(order.amount) - 1);
    }
    [[nodiscard]] const save::SaveFile& game() const { return *session_.save; }
    [[nodiscard]] int tax_now() const {
        constexpr std::size_t kTax = 0x31;
        return game().players.at(session_.viewer).raw[kTax];
    }
    [[nodiscard]] std::int64_t treasury() const {
        const auto& raw = game().players.at(session_.viewer).raw;
        std::uint32_t out = 0;
        for (std::size_t i = 0; i < sizeof(out); ++i) {
            out |= static_cast<std::uint32_t>(raw[save::kPlayerReserveOffset + i]) << (8 * i);
        }
        return static_cast<std::int32_t>(out);
    }
    [[nodiscard]] std::int64_t income() const {
        const auto& raw = game().players.at(session_.viewer).raw;
        return static_cast<std::int16_t>(raw[save::kPlayerIncomeOffset] |
                                         static_cast<unsigned>(raw[save::kPlayerIncomeOffset + 1]) << 8U);
    }
    [[nodiscard]] std::int64_t player_word(std::size_t at) const {
        const auto& raw = game().players.at(session_.viewer).raw;
        return static_cast<std::int16_t>(raw[at] | static_cast<unsigned>(raw[at + 1]) << 8U);
    }

public:
    // What lies ahead of his empire, by the numbers that every order works out anew.
    struct Outlook {
        std::int64_t income = 0;  // a turn, as if everything in his building lists stood and had its upkeep already
        std::int64_t food = 0;    // what is left over, or missing
        std::optional<std::int64_t> starving{};  // how many people the turn costs; asked only where it can change
    };
    [[nodiscard]] Outlook outlook(bool people) const {
        Outlook out{.income = income() - upkeep_ahead(), .food = player_word(save::kPlayerFoodOffset)};
        if (people) {
            if (auto state = save::to_turn_state(game(), session_.save_name)) {
                state->movement_shell.nebulae_asked = true;  // nobody reads the trips of this copy
                out.starving =
                    sim::starvation_ahead(*state, *play_rules(session_), static_cast<sim::PlayerId>(session_.viewer));
            }
        }
        return out;
    }
    // Debts: each turn costs more than it brings, and more than before. A store that is full only puts them off.
    [[nodiscard]] static bool to_debts(const Outlook& before, const Outlook& after) {
        return after.income < 0 && after.income < before.income;
    }
    [[nodiscard]] static bool to_famine(const Outlook& before, const Outlook& after) {
        return (after.food < 0 && after.food < before.food) ||
               (before.starving && after.starving && *after.starving > *before.starving);
    }

private:
    // BC a turn that his building lists will cost when they are done: buildings with their planet's surcharge, spies,
    // and ships beyond his command points.
    [[nodiscard]] std::int64_t upkeep_ahead() const {
        constexpr std::size_t kOwner = 0, kOutpost = 6, kQueue = 0x115, kPlanetType = 0xE2;
        constexpr std::size_t kShipHull = 0x10, kShipOwner = 0x63, kShipMode = 0x64, kShipNew = 0x80;
        constexpr std::size_t kPoints = 0x3A, kPointsUsed = 0x3C;
        constexpr std::uint8_t kInService = 2, kFree = 5;
        constexpr std::int64_t kPointPrice = 10, kPercent = 100;
        const auto rules = play_rules(session_);
        const auto& upkeep = rules->economy.building_upkeep;
        const auto& surcharge = rules->economy.maintenance_percent;
        std::int64_t out = 0;
        for (const save::Colony& c : game().colonies) {
            if (!c.used() || c.raw[kOwner] != session_.viewer || c.raw[kOutpost] != 0) {
                continue;
            }
            std::int64_t buildings = 0;
            for (std::size_t i = 0; i < sim::kQueueSlots; ++i) {
                const auto code = static_cast<std::int16_t>(c.raw[kQueue + 2 * i] |
                                                            static_cast<unsigned>(c.raw[kQueue + 2 * i + 1]) << 8U);
                if (code > 0 && static_cast<std::size_t>(code) < upkeep.size()) {
                    buildings += upkeep.at(static_cast<std::size_t>(code));
                } else if (code == sim::kQueueSpy) {
                    ++out;
                }
            }
            const std::size_t type = c.raw[kPlanetType];
            const std::int64_t more = type < surcharge.size() ? surcharge.at(type) : 0;
            out += (buildings * (kPercent + more) + kPercent - 1) / kPercent;
        }
        std::int64_t coming = 0;  // points of ships that are built or refitted, and of new ones nobody has counted yet
        for (const save::Ship& s : game().ships) {
            if (s.used() && s.raw[kShipOwner] == session_.viewer &&
                (s.raw[kShipMode] > kInService || s.raw[kShipNew] != 0) && s.raw[kShipMode] != kFree) {
                coming += s.raw[kShipHull] + 1;
            }
        }
        const std::int64_t points = player_word(kPoints), used = player_word(kPointsUsed);
        const auto missing = [points](std::int64_t n) { return std::max<std::int64_t>(n - points, 0); };
        return out + kPointPrice * (missing(used + coming) - missing(used));
    }

    // Whether it is his colony still, and he has not ordered anything for it himself.
    [[nodiscard]] Why colony_free(std::uint16_t c) const { return own_.colonies.contains(c) ? Why::own : Why::given; }

    // The one way into the game. An order that leaves everything as it was counts as not given: no line in the
    // journal, none in the log.
    // By itself a mod never makes the income or the food of his empire worse when that leads to debts or famine: the
    // rules would then sell, scrap and dismiss for it. Such an order goes back at once.
    Why issue(decltype(sim::Command::order) order, sim::CommandResult* answer = nullptr) {
        if (commands >= scripting::kMaxCommands) {
            return Why::limit;
        }
        // Only these can take food or industry away from people.
        const bool people =
            by_itself_ &&
            (std::holds_alternative<sim::MoveColonists>(order) || std::holds_alternative<sim::SetTaxRate>(order) ||
             std::holds_alternative<sim::LeaderOrders>(order) || std::holds_alternative<sim::SetBuildQueue>(order));
        if (by_itself_ && (!ahead_ || (people && !ahead_->starving))) {
            ahead_ = outlook(people);
        }
        const UndoHistory::Point point = UndoHistory::point_of(session_);
        const auto destination = session_.last_destination;  // the key "to the last destination" means his own
        const sim::CommandResult result = issue_command(
            session_, sim::Command{.player = static_cast<sim::PlayerId>(session_.viewer), .order = std::move(order)});
        session_.last_destination = destination;
        if (answer != nullptr) {
            *answer = result;
        }
        if (!result.ok()) {
            return Why::not_possible;
        }
        if (*session_.save == *point.save) {
            UndoHistory::go_to(session_, point);
            return Why::nothing;
        }
        if (by_itself_) {
            const Outlook after = outlook(people);
            const bool debts = to_debts(*ahead_, after);
            if (debts || to_famine(*ahead_, after)) {
                UndoHistory::go_to(session_, point);  // and what lay ahead before it does so again
                return debts ? Why::debt : Why::famine;
            }
            ahead_ = after;
        }
        ++commands;
        return Why::given;
    }

    Why tax(const WindowOrder& order) {
        return own_.tax ? Why::own : issue(sim::SetTaxRate{.percent = static_cast<std::uint8_t>(order.amount)});
    }

    // Behind the others, but before the first item that never ends: behind that one it would never have its turn. A
    // bought item stays first.
    Why build(const WindowOrder& order) {
        const std::uint16_t c = colony(order.thing);
        const auto code = mods::item_code(order.amount);
        const auto view = read_build_view(session_, c);
        if (!view || !code) {
            return Why::not_possible;
        }
        if (const Why why = colony_free(c); why != Why::given) {
            return why;
        }
        const auto endless = [](std::int16_t q) { return q == sim::kQueueTradeGoods || q == sim::kQueueHousing; };
        std::vector<std::int16_t> items = items_of(*view);
        const bool repeats = std::ranges::find(items, sim::kQueueRepeat) != items.end();
        if (items.size() >= kMostItems || (endless(*code) && (repeats || std::ranges::any_of(items, endless)))) {
            return Why::not_possible;
        }
        std::size_t at = 0;
        while (at < items.size() && !endless(items[at]) &&
               (at + 1 >= items.size() || items[at + 1] != sim::kQueueRepeat)) {
            ++at;
        }
        if (at == 0 && !items.empty() && view->bought != 0 && !view->bought_gone) {
            return Why::not_possible;  // the bought item is built again and again: nothing gets behind it
        }
        items.insert(items.begin() + static_cast<std::ptrdiff_t>(at), *code);
        sim::SetBuildQueue queue{.colony = c, .autobuild = view->autobuild};
        std::ranges::copy(items, queue.items.begin());
        return issue(std::move(queue));
    }
    static constexpr std::size_t kMostItems = sim::kQueueSlots;
    [[nodiscard]] static std::vector<std::int16_t> items_of(const sim::BuildScreenView& view) {
        std::vector<std::int16_t> out;
        std::ranges::copy_if(view.queue, std::back_inserter(out), [](std::int16_t q) { return q != sim::kQueueEmpty; });
        return out;
    }

    // Takes the very item out that the script has seen there, wherever it stands now. A ship that is being refitted
    // would be lost with its place, so it stays.
    Why unbuild(const WindowOrder& order) {
        const std::uint16_t c = colony(order.thing);
        const auto view = read_build_view(session_, c);
        if (!view) {
            return Why::not_possible;
        }
        if (const Why why = colony_free(c); why != Why::given) {
            return why;
        }
        const std::int16_t code = keys_.lists.at(order.thing - 1).at(static_cast<std::size_t>(order.amount) - 1);
        std::vector<std::int16_t> items = items_of(*view);
        const auto seen = static_cast<std::size_t>(order.amount) - 1;
        const auto found = seen < items.size() && items[seen] == code
                               ? items.begin() + static_cast<std::ptrdiff_t>(seen)
                               : std::ranges::find(items, code);
        const auto ship = std::ranges::find(view->queue_ships, code, &sim::QueueShip::code);
        if (found == items.end() || (ship != view->queue_ships.end() && ship->refit)) {
            return Why::not_possible;
        }
        const auto next = items.erase(found);
        if (next != items.end() && *next == sim::kQueueRepeat && code != sim::kQueueRepeat) {
            items.erase(next);  // "once more" of the item that is gone
        }
        sim::SetBuildQueue queue{.colony = c, .autobuild = view->autobuild};
        std::ranges::copy(items, queue.items.begin());
        return issue(std::move(queue));
    }

    // By itself only what leaves the store full enough for the next turn.
    Why buy(const WindowOrder& order, std::string& text) {
        const std::uint16_t c = colony(order.thing);
        const auto price = save::preview_buy(game(), *play_rules(session_), static_cast<sim::PlayerId>(session_.viewer),
                                             c, session_.save_name);
        if (!price || !price->ok()) {
            return Why::not_possible;
        }
        if (const Why why = colony_free(c); why != Why::given) {
            return why;
        }
        // What is bought has its upkeep from the next turn on, and that stands in the outlook already.
        if (by_itself_ && (outlook(false).income < 0 || treasury() - price->bc < 0)) {
            return Why::debt;
        }
        sim::CommandResult paid;
        const Why why = issue(sim::BuyProduction{.colony = c}, &paid);
        if (why == Why::given) {
            spent += paid.bc;
            const std::string& money = facts_.units.money;
            text =
                session_.language == Language::german
                    ? std::format("{}: Kauf für {} {}", facts_.colonies.at(order.thing - 1).name, paid.bc, money)
                    : std::format("{}: purchase for {} {}", facts_.colonies.at(order.thing - 1).name, paid.bc, money);
        }
        return why;
    }

    // Colonists change their work in groups that are alike, from one of them on: the group is chosen so that no more
    // than the wanted number go.
    Why people(const WindowOrder& order, std::string& text) {
        const std::uint16_t c = colony(order.thing);
        if (const Why why = colony_free(c); why != Why::given) {
            return why;
        }
        if (order.from == order.to) {
            return Why::nothing;
        }
        constexpr int kMostGroups = 8;
        const std::int64_t before = workers_of(c, order.from);
        Why last = Why::not_possible;
        for (int group = 0; group < kMostGroups; ++group) {
            const std::int64_t left = order.amount - (before - workers_of(c, order.from));
            const auto first = left > 0
                                   ? group_of(c, static_cast<std::uint8_t>(order.from), static_cast<std::size_t>(left))
                                   : std::nullopt;
            if (!first) {
                break;
            }
            last =
                issue(sim::MoveColonists{.colony = c, .pop = first->first, .job = static_cast<std::uint8_t>(order.to)});
            if (last != Why::given) {
                break;
            }
        }
        // As many as have really changed: the rules can stop a group halfway, and there can be fewer than wanted.
        WindowOrder done = order;
        done.amount = before - workers_of(c, order.from);
        if (done.amount <= 0) {
            return last;
        }
        text = words(done);
        return Why::given;
    }
    [[nodiscard]] std::int64_t workers_of(std::uint16_t c, std::size_t job) const {
        const auto view = save::to_colony_view(game(), c, static_cast<sim::PlayerId>(session_.viewer),
                                               session_view_options(session_));
        return !view ? 0 : std::ranges::count_if(view->pops, [job](const sim::PopSight& p) {
            return p.employed && p.job == job;
        });
    }
    // The first colonist of the largest such group with at most `most` in it, and how many they are.
    [[nodiscard]] std::optional<std::pair<std::uint8_t, std::size_t>> group_of(std::uint16_t c, std::uint8_t job,
                                                                               std::size_t most) const {
        const auto view = save::to_colony_view(game(), c, static_cast<sim::PlayerId>(session_.viewer),
                                               session_view_options(session_));
        std::optional<std::pair<std::uint8_t, std::size_t>> best;
        for (std::size_t p = 0; view && p < view->pops.size(); ++p) {
            const sim::PopSight& pop = view->pops[p];
            if (!pop.employed || pop.job != job || pop.kind == sim::PopKind::native ||
                pop.kind == sim::PopKind::android) {  // neither can change its work
                continue;
            }
            const auto& raw = game().colonies.at(c).raw;
            const std::size_t at = save::kColonyPopOffset + 4 * p;
            const auto word = static_cast<std::uint32_t>(raw[at] | static_cast<unsigned>(raw[at + 1]) << 8U);
            const std::size_t n = save::colonists_like(game(), c, static_cast<std::uint8_t>(p), word);
            if (n > 0 && n <= most && (!best || n > best->second)) {
                best = {static_cast<std::uint8_t>(p), n};
            }
        }
        return best;
    }

    // Those of the fleet that are still there. By itself never the last armed ship of a colony: one stays.
    Why send(const WindowOrder& order, std::string& text) {
        const auto from = static_cast<std::size_t>(o_.fleets.at(order.thing - 1).star);
        const std::uint16_t home = keys_.stars.at(from - 1);
        if (order.to == from) {
            return Why::nothing;
        }
        const auto stands = [&](std::uint16_t slot) {
            return slot < game().ships.size() && waits_in_orbit(game().ships[slot], session_.viewer) &&
                   game().ships[slot].star_or_trip == home;
        };
        std::vector<std::uint16_t> going;
        bool own = false;
        for (const std::uint16_t slot : keys_.fleets.at(order.thing - 1)) {
            if (own_.ships.contains(slot)) {
                own = true;
            } else if (stands(slot)) {
                going.push_back(slot);
            }
        }
        if (going.empty()) {
            return own ? Why::own : Why::not_possible;
        }
        bool guard = false;
        if (by_itself_ && o_.stars.at(from - 1).colonies > 0) {
            const auto armed = [&](std::uint16_t slot) { return armed_ship(game().ships[slot]); };
            std::size_t stay = 0;
            for (std::size_t slot = 0; slot < game().ships.size(); ++slot) {
                const auto s = static_cast<std::uint16_t>(slot);
                stay += stands(s) && armed(s) && std::ranges::find(going, s) == going.end() ? std::size_t{1}
                                                                                            : std::size_t{0};
            }
            if (const auto first = std::ranges::find_if(going, armed); stay == 0 && first != going.end()) {
                going.erase(first);
                guard = true;
            }
        }
        if (going.empty()) {
            return Why::guard;
        }
        text = sent(going.size(), star(from), star(order.to));
        if (guard) {
            text += session_.language == Language::german ? ", 1 bleibt als Wache" : ", 1 stays as a guard";
        }
        return issue(
            sim::MoveShips{.ships = std::move(going), .star = static_cast<std::uint8_t>(keys_.stars.at(order.to - 1))});
    }

    Why post(const WindowOrder& order) {
        const std::uint8_t who = keys_.leaders.at(order.thing - 1);
        if (own_.leaders.contains(who)) {
            return Why::own;
        }
        if (order.to == 0) {
            return issue(sim::LeaderOrders{.steps = {{.action = sim::LeaderAction::pool, .leader = who}}});
        }
        const save::SaveFile& g = game();
        const std::uint8_t star = g.planets.at(g.colonies.at(colony(order.to)).planet).star;
        // Who governs there now would go to the pool.
        const std::uint8_t there = sim::empire_u8(g.stars.at(star).raw, save::kStarLeaderOffset, session_.viewer);
        if (own_.leaders.contains(there)) {
            return Why::own;
        }
        if (there == who) {
            return Why::nothing;
        }
        return issue(
            sim::LeaderOrders{.steps = {{.action = sim::LeaderAction::assign, .leader = who, .target = star}}});
    }

    Session& session_;
    const mods::WindowFacts& facts_;
    mods::OrderFacts& o_;
    const WindowKeys& keys_;
    bool by_itself_;
    std::optional<Outlook> ahead_{};  // as the game stands now; only by itself
    OwnOrders own_{};
};

// ---- the words around it ----

std::string_view reason(Why why, bool de) {
    switch (why) {
        case Why::own:
            return de ? "nicht gegeben: das hast du selbst befohlen" : "not given: you ordered that yourself";
        case Why::debt:
            return de ? "nicht gegeben: es brächte dich in Schulden" : "not given: it would put you into debt";
        case Why::famine:
            return de ? "nicht gegeben: Leute würden verhungern" : "not given: people would starve";
        case Why::stopped:
            return de ? "nicht versucht" : "not tried";
        case Why::limit:
            return de ? "nicht gegeben: mehr als 64 Befehle auf einmal" : "not given: more than 64 orders at once";
        case Why::guard:
            return de ? "nicht gegeben: das letzte bewaffnete Schiff bleibt" : "not given: the last armed ship stays";
        default:
            return de ? "nicht möglich" : "not possible";
    }
}

EventKind log_kind(Kind kind) {
    switch (kind) {
        case Kind::research:
            return EventKind::research;
        case Kind::send:
        case Kind::scrap:
            return EventKind::fleet;
        case Kind::post:
        case Kind::dismiss:
            return EventKind::leader;
        case Kind::war:
            return EventKind::diplomacy;
        default:
            return EventKind::colony;
    }
}

void add_to_log(Session& session, EventKind kind, std::string text) {
    if (!session.comforts.message_log || !session.save) {
        return;
    }
    constexpr std::int64_t kFirstStardate = 35'000;
    session.log.add(
        {.kind = kind,
         .turn = static_cast<std::int32_t>(std::int64_t{save::full_stardate(*session.save)} - kFirstStardate),
         .text = std::move(text)});
}

// What the script had a mistake in, or that this PC cannot run it now.
std::string not_run_text(Session& session, const mods::GameScript& script, const mods::WindowOrders& asked) {
    const bool de = session.language == Language::german;
    if (asked.fault == scripting::Fault::machine) {
        OPENMOO2_LOG_ERROR("app", "no orders of a mod, this PC cannot run its script: {}", asked.detail);
        return de ? "Dieser PC kann das Skript des Mods gerade nicht ausführen. Kein Befehl wurde gegeben."
                  : "This PC cannot run the script of the mod just now. No order was given.";
    }
    note_window_fault(session, script, {.fault = asked.fault, .detail = asked.detail});
    return de ? "In einem Fenster dieses Mods ist ein Fehler. Kein Befehl wurde gegeben. Seine Fenster bleiben aus, "
                "bis du das Spiel neu lädst."
              : "There is a mistake in a window of this mod. No order was given. Its windows stay off until you load "
                "the game again.";
}

// The program's own question before an order that binds: which mod, which order, and what it means.
std::string binding_question(const Session& session, Kind kind, std::string_view title, std::string_view what) {
    const bool de = session.language == Language::german;
    const std::string_view means =
        kind == Kind::war     ? (de ? "Der Krieg beginnt am Ende des Spielzugs. Das lässt sich nicht zurücknehmen."
                                    : "The war begins at the end of the turn. This cannot be taken back.")
        : kind == Kind::scrap ? (de ? "Die Schiffe sind dann für immer weg." : "The ships are then gone for good.")
        : kind == Kind::sell  ? (de ? "Du bekommst die Hälfte seines Preises." : "You get half of its price.")
                              : (de ? "Der Anführer verlässt dann dein Reich." : "The leader then leaves your empire.");
    return de ? std::format("Der Mod {} möchte diesen Befehl geben: {}.\n\n{}\n\nMöchtest du das?", title, what, means)
              : std::format("The mod {} wants to give this order: {}.\n\n{}\n\nDo you want that?", title, what, means);
}

// What he reads first behind a press that leads to debts or famine: he may do that, but he shall know it.
std::string warning_of(const Giver& giver, const Giver::Outlook& before, bool de) {
    const Giver::Outlook after = giver.outlook(true);
    std::string out;
    if (Giver::to_debts(before, after)) {
        const std::int64_t turns = std::max<std::int64_t>(giver.treasury_now(), 0) / -after.income + 1;
        out = turns == 1 ? std::string{de ? "Das führt im nächsten Spielzug zu Schulden."
                                          : "This leads to debts in the next turn."}
                         : std::format("{} {} {}", de ? "Das führt in" : "This leads to debts in", turns,
                                       de ? "Spielzügen zu Schulden." : "turns.");
    }
    if (Giver::to_famine(before, after)) {
        out += out.empty() ? "" : " ";
        out += de ? "Das führt ab diesem Spielzug zu einer Hungersnot." : "This leads to famine from this turn on.";
    }
    return out;
}

// Gives the orders and notes what became of them: the log, the journal, one step for the undo.
void give_all(Session& session, const mods::WindowFacts& facts, const std::vector<WindowOrder>& orders, ModOrders& out,
              std::string_view how) {
    const mods::Mod& mod = *session.mod_scripts->at(out.script).mod;
    const std::string title = "Mod " + quoted_mod_title(mod, session.language);
    const bool de = session.language == Language::german;
    session.undo.observe(session);  // what stands since the last event is a step of its own
    out.before = UndoHistory::point_of(session);
    Giver giver(session, facts, out.keys, out.by_itself);
    const Giver::Outlook before = giver.outlook(true);
    // One line in the log for the same thing ordered again and again: the last word about it.
    struct Logged {
        WindowOrder order{};
        std::string text{};
    };
    std::vector<Logged> log;
    // By itself: after so many that would have brought debts or famine the rest is not tried in this turn. Each of them
    // costs a look ahead, and a mod that means well never gets there.
    constexpr int kMostBad = 8;
    int bad = 0;
    for (const WindowOrder& order : orders) {
        std::string text;
        const bool stopped = bad >= kMostBad;
        const Why why = stopped ? Why::stopped : giver.give(order, text);
        if (stopped) {
            text = giver.words(order);
        }
        bad += out.by_itself && (why == Why::debt || why == Why::famine) ? 1 : 0;
        if (why == Why::nothing) {
            continue;
        }
        const bool given = why == Why::given;
        if (!given) {
            text += std::format(" ({})", reason(why, de));
        }
        OPENMOO2_LOG_INFO("app", "order of the mod {}: kind {}, {}", log::untrusted(mod.head.id),
                          static_cast<int>(order.kind), given ? "given" : reason(why, false));
        out.given += given ? std::size_t{1} : std::size_t{0};
        if (given) {
            const auto same = std::ranges::find_if(log, [&order](const Logged& l) {
                const bool lists = order.kind == Kind::build || order.kind == Kind::unbuild;
                return l.order.kind == order.kind && l.order.thing == order.thing &&
                       (!lists || l.order.amount == order.amount);
            });
            (same == log.end() ? log.emplace_back(Logged{.order = order}) : *same).text = text;
        }
        out.lines.push_back({.text = std::move(text), .given = given});
    }
    for (const Logged& line : log) {
        add_to_log(session, log_kind(line.order.kind), std::format("{}: {}", title, line.text));
    }
    if (!out.by_itself && out.given > 0) {
        out.warning = warning_of(giver, before, de);
    }
    if (bad >= kMostBad) {
        out.warning = de ? "Zu viele Befehle hätten Schulden oder Hunger gebracht. Der Rest wurde nicht versucht."
                         : "Too many orders would have brought debts or famine. The rest was not tried.";
    }
    out.spent = giver.spent;
    out.left = giver.treasury_now();
    if (giver.commands > 0) {
        session.journal.push_back(std::format("{} {} {} {} {}", save::full_stardate(*session.save), kModOrders,
                                              mod.head.id, giver.commands, how));
        session.undo.name_step(UndoWhat::script);
        session.undo.observe(session);
    }
    out.after = session.save;
    // One that binds ends the chain of the undo, or it can go back like any other (a sale).
    out.can_go_back = out.given > 0 && (how != kAgreed || session.undo.last_goes_to(*out.before));
}

}  // namespace

bool may_order(const Session& session, const mods::Mod& mod, OrderSwitch which) {
    if (!mod.orders.at(static_cast<std::size_t>(which)) || session.options.mod_orders.empty()) {
        return false;
    }
    const std::vector<std::string> names = names_in(session.options.mod_orders);
    return std::ranges::find(names, name_of(mod, which)) != names.end();
}

void switch_orders(Session& session, const mods::Mod& mod, OrderSwitch which, bool on) {
    constexpr std::size_t kMostRemembered = 100;  // the oldest ones are forgotten
    const std::string name = name_of(mod, which);
    std::vector<std::string> names = names_in(session.options.mod_orders);
    std::erase(names, name);
    if (on && mod.orders.at(static_cast<std::size_t>(which))) {
        names.push_back(name);
    }
    std::string all;
    for (std::size_t i = names.size() - std::min(names.size(), kMostRemembered); i < names.size(); ++i) {
        all += all.empty() ? "" : " ";
        all += names[i];
    }
    OPENMOO2_LOG_INFO("app", "the mod {} {} give orders ({})", log::untrusted(mod.head.id), on ? "may" : "may not",
                      mods::kOrderMoments.at(static_cast<std::size_t>(which)));
    session.options.mod_orders = std::move(all);
    if (session.remember_options) {
        session.remember_options(session.options);
    }
}

std::string own_turn_question(const Session& session) {
    return session.language == Language::german
               ? "Darf dieser Mod zu Beginn deiner Spielzüge von selbst Befehle geben?\n\n"
                 "Er darf: Steuern, Forschung, Bauen, Kaufen, Arbeit, Schiffe und Anführer schicken.\n\n"
                 "Nie: Krieg, Verkaufen, Verschrotten, Entlassen, Schulden.\n\n"
                 "Deine eigenen Befehle gehen vor. Du kannst alles zurücknehmen."
               : "May this mod give orders by itself at the start of your turns?\n\n"
                 "It may: taxes, research, building, buying, work, sending ships and leaders.\n\n"
                 "Never: war, selling, scrapping, dismissing, debts.\n\n"
                 "Your own orders go first. You can take all of it back.";
}

bool mod_acts_by_itself(const Session& session) {
    return session.mod_scripts && !session.options.mod_orders.empty() && mod_windows_open(session) &&
           std::ranges::any_of(*session.mod_scripts, [&session](const mods::GameScript& s) {
               return s.runs() && !window_failed(session, s) && may_order(session, *s.mod, OrderSwitch::my_turn);
           });
}

// Not asked: whether the rules count the reports of the turn as read. They do not as long as a colony builds nothing,
// and that is what many mods are there for. Whether a window still comes is known to the map (PanelsBeside).
bool mod_orders_open(const Session& session) {
    return mod_windows_open(session) && !(session.window_comes && session.window_comes()) && !session.door &&
           !session.run.active && !session.game_end && !waiting_windows(session) && !session.windows_held &&
           !session.map_owed;
}

ModOrders press_mod_button(Session& session, std::size_t script, const mods::WindowPress& press) {
    ModOrders out{.script = script};
    if (press.button.empty() || !mod_orders_open(session) || script >= session.mod_scripts->size()) {
        return out;
    }
    const mods::GameScript one = session.mod_scripts->at(script);  // stays whatever happens to the list
    if (!one.runs() || window_failed(session, one) || !may_order(session, *one.mod, OrderSwitch::press)) {
        return out;
    }
    const auto facts = window_facts(session, {}, &out.keys);
    if (!facts) {
        OPENMOO2_LOG_ERROR("app", "no orders of a mod: {}", facts.error());
        return out;
    }
    const mods::WindowOrders asked = mods::ask_orders(*one.mod, one.shown, *facts, press);
    if (asked.fault != scripting::Fault::none) {
        out.instead = not_run_text(session, one, asked);
        return out;
    }
    if (asked.orders.size() == 1 && mods::binds(asked.orders.front().kind)) {
        const std::string what = Giver(session, *facts, out.keys, false).words(asked.orders.front());
        const std::string title = quoted_mod_title(*one.mod, session.language);
        out.waits = asked.orders.front();
        out.after = session.save;
        out.question = binding_question(session, out.waits->kind, title, what);
        return out;
    }
    give_all(session, *facts, asked.orders, out, mods::kOrderMoments[0]);
    return out;
}

ModOrders give_agreed_order(Session& session, ModOrders asked) {
    ModOrders out{.script = asked.script};
    if (!asked.waits || !mod_orders_open(session) || asked.after != session.save ||
        asked.script >= session.mod_scripts->size()) {
        return out;
    }
    const mods::GameScript one = session.mod_scripts->at(asked.script);
    if (!one.runs() || !may_order(session, *one.mod, OrderSwitch::press)) {
        return out;
    }
    const auto facts = window_facts(session, {}, &out.keys);
    if (facts) {
        give_all(session, *facts, {*asked.waits}, out, kAgreed);
    }
    return out;
}

std::optional<ModOrders> next_orders_of_turn(Session& session) {
    // The first question is all that a game without mods is asked.
    if (!session.mod_scripts || !mod_orders_open(session)) {
        return std::nullopt;
    }
    const auto state = std::int64_t{save::full_stardate(*session.save)};
    constexpr std::int64_t kFirstStardate = 35'000;
    const std::int64_t turn = std::max<std::int64_t>(state - kFirstStardate, 0) + 1;
    for (std::size_t i = 0; i < session.mod_scripts->size(); ++i) {
        const mods::GameScript one = session.mod_scripts->at(i);
        if (!one.runs() || !one.mod->orders[1] || one.settled >= turn) {
            continue;
        }
        // Settled first: whatever happens now, it does not act twice.
        auto next = std::make_shared<mods::GameScripts>(*session.mod_scripts);
        next->at(i).settled = turn;
        session.mod_scripts = std::move(next);
        ModOrders out{.script = i, .by_itself = true};
        if (window_failed(session, one) || !may_order(session, *one.mod, OrderSwitch::my_turn)) {
            return out;
        }
        const auto facts = window_facts(session, {}, &out.keys);
        if (!facts) {
            OPENMOO2_LOG_ERROR("app", "no orders of a mod: {}", facts.error());
            return out;
        }
        const mods::WindowOrders asked = mods::ask_orders(*one.mod, one.shown, *facts, {});
        if (asked.fault != scripting::Fault::none) {
            out.instead = not_run_text(session, one, asked);
            return out;
        }
        std::vector<WindowOrder> orders = asked.orders;
        // The room lets none of them through; asked here once more, where the order is made.
        std::erase_if(orders, [](const WindowOrder& o) { return mods::binds(o.kind); });
        give_all(session, *facts, orders, out, mods::kOrderMoments[1]);
        return out;
    }
    return std::nullopt;
}

bool take_mod_orders_back(Session& session, const ModOrders& orders) {
    if (!orders.can_go_back || !orders.before || orders.after != session.save || session.turn || session.door) {
        return false;
    }
    if (session.undo.last_goes_to(*orders.before)) {
        if (!session.undo.take_back(session)) {
            return false;
        }
    } else {  // the comfort is off, or all of them together have changed nothing
        UndoHistory::go_to(session, *orders.before);
    }
    log_orders_taken_back(session);
    return true;
}

void log_orders_taken_back(Session& session) {
    add_to_log(session, EventKind::event,
               session.language == Language::german ? "Die Befehle eines Mods wurden zurückgenommen."
                                                    : "The orders of a mod were taken back.");
}

}  // namespace openmoo2::app
