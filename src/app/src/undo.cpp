// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/undo.hpp"

#include <algorithm>
#include <type_traits>
#include <utility>
#include <variant>

#include "job_memory.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::app {
namespace {

// What an order means for undo: it either ends the chain (why) or can be taken back (what).
struct Kind {
    UndoEnd end;
    UndoWhat what;
};

template <class T, class... Ts>
constexpr bool kOneOf = (std::is_same_v<T, Ts> || ...);

// Every order has to be named here: a new one does not compile until it is sorted in.
constexpr auto kKindOf = [](const auto& order) -> Kind {
    using T = std::decay_t<decltype(order)>;
    constexpr auto back = [](UndoWhat what) { return Kind{UndoEnd::nothing, what}; };
    constexpr auto ends = [](UndoEnd end) { return Kind{end, UndoWhat::other}; };
    if constexpr (std::is_same_v<T, sim::SetBuildQueue>) {
        return back(UndoWhat::build_list);
    } else if constexpr (std::is_same_v<T, sim::BuyProduction>) {
        return back(UndoWhat::purchase);
    } else if constexpr (kOneOf<T, sim::MoveColonists, sim::SendColonists>) {
        return back(UndoWhat::colonists);
    } else if constexpr (std::is_same_v<T, sim::ChooseResearch>) {
        return back(UndoWhat::research);
    } else if constexpr (kOneOf<T, sim::MoveShips, sim::EngageStar, sim::UnloadTransports, sim::PortalAttack>) {
        return back(UndoWhat::fleet);
    } else if constexpr (std::is_same_v<T, sim::RelocateShips>) {
        return back(UndoWhat::relocation);
    } else if constexpr (std::is_same_v<T, sim::SetTaxRate>) {
        return back(UndoWhat::tax);
    } else if constexpr (std::is_same_v<T, sim::ScrapFreighters>) {
        return back(UndoWhat::freighters);
    } else if constexpr (std::is_same_v<T, sim::SellBuilding>) {
        return back(UndoWhat::sale);
    } else if constexpr (std::is_same_v<T, sim::StoreDesign>) {
        return back(UndoWhat::design);
    } else if constexpr (std::is_same_v<T, sim::LeaderOrders>) {
        return back(UndoWhat::leaders);
    } else if constexpr (std::is_same_v<T, sim::SetSpyMode>) {
        return back(UndoWhat::spies);
    } else if constexpr (std::is_same_v<T, sim::SendSpies>) {
        return back(UndoWhat::spies_sent);
    } else if constexpr (std::is_same_v<T, sim::ToggleIgnore>) {
        return back(UndoWhat::ignore);
    } else if constexpr (std::is_same_v<T, sim::ScrapShips>) {
        return back(UndoWhat::scrapping);  // one that draws ends the chain (ordered())
    } else if constexpr (std::is_same_v<T, sim::TreatConquered>) {
        return back(UndoWhat::conquered);
    } else if constexpr (std::is_same_v<T, sim::RenameShip>) {
        return back(UndoWhat::ship_name);
    } else if constexpr (kOneOf<T, sim::ColoniseShip, sim::SettleStar, sim::FoundByShip, sim::NameStar>) {
        return ends(UndoEnd::settled);
    } else if constexpr (kOneOf<T, sim::ProposeTreaty, sim::BreakTreaty, sim::DeclareWar, sim::Surrender, sim::Demand,
                                sim::OfferGift, sim::ExchangeTech, sim::AnswerEmpire, sim::TalkScene>) {
        return ends(UndoEnd::answered);
    } else if constexpr (std::is_same_v<T, sim::ReadReport>) {
        // What an empire says is heard for good. The other windows only tell what the turn has brought:
        // mark_report_read() in turn_windows.cpp joins them to the step before (#1229).
        return order.kind == sim::ReadReport::Kind::message ? ends(UndoEnd::report) : back(UndoWhat::other);
    } else {
        static_assert(kOneOf<T, sim::AnswerLeaderOffer, sim::ChoosePicksAgain, sim::OpenBuildScreen,
                             sim::SeeColoniesList, sim::LeaveGame, sim::AnswerMod>,
                      "an order without an undo rule");
        return ends(UndoEnd::choice);
    }
};

}  // namespace

UndoEnd undo_end_of(const sim::Command& command) noexcept {
    // An order another human at the computer agreed to or declined is an answer too.
    return command.consent ? UndoEnd::answered : std::visit(kKindOf, command.order).end;
}

UndoWhat undo_what_of(const sim::Command& command) noexcept {
    return std::visit(kKindOf, command.order).what;
}

bool given_by_screen(const sim::Command& command) noexcept {
    return std::holds_alternative<sim::OpenBuildScreen>(command.order);
}

// The names shown in "Taken back: ...".
std::string_view undo_what_text(UndoWhat what, bool german) noexcept {
    switch (what) {
        case UndoWhat::build_list:
            return german ? "Bauliste" : "build queue";
        case UndoWhat::purchase:
            return german ? "Kauf" : "purchase";
        case UndoWhat::colonists:
            return german ? "Siedler versetzt" : "colonists moved";
        case UndoWhat::research:
            return german ? "Forschungsziel" : "research target";
        case UndoWhat::fleet:
            return german ? "Flottenbefehl" : "fleet order";
        case UndoWhat::relocation:
            return german ? "Ziel neuer Schiffe" : "destination of new ships";
        case UndoWhat::tax:
            return german ? "Steuersatz" : "tax rate";
        case UndoWhat::freighters:
            return german ? "Frachter verschrottet" : "freighters scrapped";
        case UndoWhat::sale:
            return german ? "Gebäude verkauft" : "building sold";
        case UndoWhat::design:
            return german ? "Schiffsentwurf" : "ship design";
        case UndoWhat::leaders:
            return german ? "Anführer" : "leaders";
        case UndoWhat::spies:
            return german ? "Auftrag der Spione" : "task of the spies";
        case UndoWhat::spies_sent:
            return german ? "Spione geschickt" : "spies sent";
        case UndoWhat::ignore:
            return german ? "Reich ignorieren" : "ignoring an empire";
        case UndoWhat::scrapping:
            return german ? "Schiffe verschrottet" : "ships scrapped";
        case UndoWhat::conquered:
            return german ? "Umgang mit den Besiegten" : "fate of the conquered";
        case UndoWhat::ship_name:
            return german ? "Schiffsname" : "ship name";
        case UndoWhat::waiting:
            return german ? "wartende Bauaufträge" : "waiting build items";
        case UndoWhat::exploring:
            return german ? "Erkundung" : "exploring";
        case UndoWhat::script:
            return german ? "Befehle eines Mods" : "orders of a mod";
        case UndoWhat::other:
            break;
    }
    return german ? "Befehl" : "order";
}

// Why there is nothing to take back.
std::string_view undo_end_text(UndoEnd end, bool german) noexcept {
    switch (end) {
        case UndoEnd::nothing:
            break;
        case UndoEnd::turn:
            return german ? "Das geht nicht mehr: Der Spielzug ist zu Ende."
                          : "This cannot be taken back: the turn has ended.";
        case UndoEnd::settled:
            return german ? "Das geht nicht mehr: Über eine neue Kolonie ist entschieden."
                          : "This cannot be taken back: a new colony was decided.";
        case UndoEnd::answered:
            return german ? "Das geht nicht mehr: Du hast mit einem anderen Reich gesprochen."
                          : "This cannot be taken back: you have talked to another empire.";
        case UndoEnd::said:
            return german ? "Das geht nicht mehr: Du hast eine Antwort gegeben."
                          : "This cannot be taken back: you have given an answer.";
        case UndoEnd::report:
            return german ? "Das geht nicht mehr: Eine Meldung wurde gelesen."
                          : "This cannot be taken back: a report was read.";
        case UndoEnd::chance:
            return german ? "Das geht nicht mehr: Der Zufall hat schon entschieden."
                          : "This cannot be taken back: chance has decided.";
        case UndoEnd::choice:
            return german ? "Das geht nicht mehr: Du hast eine einmalige Wahl getroffen."
                          : "This cannot be taken back: a choice was made for good.";
        case UndoEnd::changed:
            return german ? "Das geht nicht mehr: Das Spiel hat sich inzwischen geändert."
                          : "This cannot be taken back: the game has changed since.";
        case UndoEnd::rules:
            return german ? "Das geht nicht mehr: Du hast die Regeln des Spiels geändert."
                          : "This cannot be taken back: the rules of the game were changed.";
        case UndoEnd::limit:
            static_assert(kUndoSteps == 200);  // the number stands in both sentences
            return german ? "Das geht nicht mehr: Nur die letzten 200 Befehle lassen sich zurücknehmen."
                          : "This cannot be taken back: only the last 200 orders can be.";
    }
    return german ? "Es gibt keinen Befehl, den du zurücknehmen kannst." : "There is no order to take back.";
}

void UndoHistory::reset() noexcept {
    steps_.clear();
    base_.reset();
    noted_.reset();
    ended_ = false;
    end_ = UndoEnd::nothing;
    answered_again();
}

// The player has switched the comfort off, or it is Classic: no steps. What he took back before is asked again all the
// same.
void UndoHistory::switched_off() noexcept {
    const bool research = research_back_, conquered = conquered_back_;
    reset();
    research_back_ = research;
    conquered_back_ = conquered;
}

// Notes an order; one that cannot be taken back, or that drew, ends the chain.
void UndoHistory::ordered(const sim::Command& command, bool drew) noexcept {
    const UndoEnd why = undo_end_of(command);
    if (why != UndoEnd::nothing) {
        end_chain(why);
    } else if (drew) {
        end_chain(std::holds_alternative<sim::ReadReport>(command.order) ? UndoEnd::report : UndoEnd::chance);
    } else if (const UndoWhat what = undo_what_of(command); !noted_ || what == UndoWhat::purchase) {
        noted_ = what;  // a BUY that orders its refit first is a purchase
    }
}

void UndoHistory::name_step(UndoWhat what) noexcept {
    if (noted_) {
        noted_ = what;
    }
}

bool UndoHistory::last_goes_to(const Point& point) const noexcept {
    return !steps_.empty() && steps_.back().before.save == point.save && steps_.back().before.journal == point.journal;
}

void UndoHistory::end_chain(UndoEnd why) noexcept {
    OPENMOO2_LOG_TRACE("app", "undo: chain ends, reason {}", static_cast<int>(why));
    // A report read after a turn hides the turn's end only when an order was lost with it.
    if (why != UndoEnd::report || end_ == UndoEnd::nothing || !steps_.empty()) {
        end_ = why;
    }
    steps_.clear();
    ended_ = true;
    if (why == UndoEnd::turn) {
        answered_again();
    }
}

// The parts of the session a step restores.
UndoHistory::Point UndoHistory::point_of(const Session& session) {
    return {.save = session.save,
            .journal = session.journal.size(),
            .waits = session.build_waits,
            .scouts = session.scouts,
            .destination = session.last_destination,
            .viewer = session.viewer,
            .replay = session.replay.mark(),
            .jobs = own_jobs(session) ? std::optional{session.remembered_jobs.memory} : std::nullopt,
            .request = session.door ? session.door->number() : 0};
}

void UndoHistory::go_to(Session& session, const Point& point) {
    session.save = point.save;
    if (point.journal < session.journal.size()) {
        session.journal.resize(point.journal);
    }
    session.build_waits = point.waits;
    session.scouts = point.scouts;
    session.last_destination = point.destination;
    session.replay.back_to(point.replay);
    session.remembered_jobs = {};
    if (point.jobs) {
        remember_jobs(session, session.save, *point.jobs);
    }
    ++session.revision;  // the screens build their views again
}

// Once per tick: a change of the game made by an order becomes a step that can be taken back.
void UndoHistory::observe(const Session& session) {
    if (!session.comforts.undo_orders || !session.save) {
        switched_off();
        return;
    }
    if (base_ && base_->viewer != session.viewer) {
        reset();  // another player sits there: nothing crosses a hand-over
    }
    // Every order makes a new save, also one that changes nothing: what counts is what stands in it, so no screen has
    // to look for itself whether its order did something (#1919).
    const bool same = base_ && (base_->save == session.save || *base_->save == *session.save) &&
                      base_->waits == session.build_waits && base_->scouts == session.scouts;
    if (!base_ || ended_ || !same) {
        if (base_ && !ended_) {
            if (noted_ || base_->waits != session.build_waits || base_->scouts != session.scouts) {
                if (steps_.size() == kUndoSteps) {
                    steps_.erase(steps_.begin());
                    end_ = UndoEnd::limit;  // said when all that is kept has been taken back
                }
                const UndoWhat only = base_->waits != session.build_waits ? UndoWhat::waiting : UndoWhat::exploring;
                const bool sent_out = session.scouts.size() > base_->scouts.size();  // E gives its move orders itself
                steps_.push_back(
                    {.before = std::move(*base_), .what = sent_out ? UndoWhat::exploring : noted_.value_or(only)});
            } else if (!steps_.empty()) {
                steps_.clear();
                end_ = UndoEnd::changed;  // only worth telling when an order was lost with it
            }
        }
        base_ = point_of(session);
    } else if (base_->save != session.save) {
        base_ = point_of(session);  // nothing changed: the order stays given and is no step
    } else {
        // A screen can calculate a colony after its mark was taken in (calculate_colony).
        base_->jobs = own_jobs(session) ? std::optional{session.remembered_jobs.memory} : std::nullopt;
    }
    noted_.reset();
    ended_ = false;
}

// One of which only the last counts takes the place of the one before it. Filling an empty build list stays where it
// was: the reports of the turn, read behind it, count as read only when no colony is without a project.
void UndoHistory::Step::add(After next) {
    if (next.same.own == Own::empty_list &&
        std::ranges::any_of(after, [&next](const After& a) { return a.same == next.same; })) {
        return;
    }
    if (next.same.own != Own::each) {
        std::erase_if(after, [&next](const After& a) { return a.same == next.same; });
    }
    after.push_back(std::move(next));
}

// A change that belongs to the last step (the program's own follow-up), done again after an undo.
void UndoHistory::absorb(const Session& session, Again again, Same same) {
    if (!session.comforts.undo_orders || !session.save) {
        switched_off();
        return;
    }
    base_ = point_of(session);
    noted_.reset();
    if (again && !steps_.empty()) {
        steps_.back().add({.same = same, .again = std::move(again)});
    }
}

// Restores the state before the last order; nullopt when there is none.
std::optional<UndoWhat> UndoHistory::take_back(Session& session) {
    observe(session);
    if (steps_.empty()) {
        return std::nullopt;
    }
    // At another computer the one that decides goes back first, and its copy counts.
    const auto copy = session.door ? session.door->back(session, steps_.back().before.request) : nullptr;
    if (session.door && !copy) {
        end_chain(UndoEnd::changed);
        return std::nullopt;
    }
    Step step = std::move(steps_.back());
    steps_.pop_back();
    go_to(session, step.before);
    session.save = copy ? copy : session.save;
    for (const Step::After& after : step.after) {
        const auto before_again = session.save;
        after.again(session);
        keep_jobs(session, before_again);  // a mark of a screen; an order has left its own
    }
    if (!steps_.empty()) {  // it happened after the earlier orders as well
        for (Step::After& after : step.after) {
            steps_.back().add(std::move(after));
        }
    }
    base_ = point_of(session);
    noted_.reset();
    research_back_ = research_back_ || step.what == UndoWhat::research || step.what == UndoWhat::script;
    conquered_back_ = conquered_back_ || step.what == UndoWhat::conquered;
    OPENMOO2_LOG_INFO("app", "order taken back ({}), {} more steps", undo_what_text(step.what, false), steps_.size());
    return step.what;
}

}  // namespace openmoo2::app
