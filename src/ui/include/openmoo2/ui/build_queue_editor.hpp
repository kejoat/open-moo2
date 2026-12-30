// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The working copy of a colony's seven queue slots that the build screen edits (docs/re/build-screen.md "Editing"):
// what a click on a list entry or on a queue slot does to the copy, as the original's input handler does it. No art,
// no texts, no game access: the screen asks it, and OK sends the result as a SetBuildQueue command.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/sim/build_screen_view.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/economy.hpp"

namespace openmoo2::ui {

// The original's refusal notices of an edit (E string numbers in build_screen.cpp), or none.
enum class BuildNotice : std::uint8_t {
    none,
    queue_full,        // no empty slot left
    bought_locked,     // the first item was bought this turn and cannot be changed
    enough_bases,      // building 11 queued for every free planet already
    not_buildable,     // the colony cannot build the item now (a design slot needs a yard or a technology)
    no_free_ship,      // the empire has no free ship record for another new ship item
    no_refit,          // REFIT before the technologies behind it are researched
    refit_queue_full,  // no empty slot for a refit (a different text than the other items)
};

class BuildQueueEditor {
public:
    // Seven queue codes.
    using Queue = std::array<std::int16_t, sim::kQueueSlots>;

    explicit BuildQueueEditor(const sim::BuildScreenView& view);

    // The queue was committed and BUY answered (#719): the screen goes on with the colony as it is now. The picked
    // slot, REPEAT BUILD and the AUTO BUILD switch stay as they were; with the rule that locks the bought item it is
    // put down.
    void after_buy(const sim::BuildScreenView& view);

    [[nodiscard]] const Queue& queue() const noexcept { return queue_; }
    [[nodiscard]] bool autobuild() const noexcept { return autobuild_; }
    [[nodiscard]] int picked() const noexcept { return picked_; }  // queue slot picked up, -1 none
    [[nodiscard]] bool repeat_mode() const noexcept { return repeat_mode_; }
    [[nodiscard]] bool in_queue(std::int16_t code) const noexcept;
    [[nodiscard]] int count_of(std::int16_t code) const noexcept;
    [[nodiscard]] int first_empty() const noexcept;                 // -1 when full
    [[nodiscard]] static bool is_ship(std::int16_t code) noexcept;  // under construction already, or chosen just now

    // A click on an entry of the building list: not queued = appended, queued = removed (toggle).
    BuildNotice click_building(std::int16_t code);
    // Building 11 stands in the ship list (when the colony can build it at all). The original makes the list when the
    // screen opens and when that entry is clicked, before the item is added: it stays after the last free planet is
    // taken, and the next click on it adds what stands there then (0xB2D21).
    [[nodiscard]] bool building11_listed() const noexcept;
    // A click on an entry of the ship list: appended (repeatable).
    BuildNotice click_ship(std::int16_t code);
    // A click on queue slot `slot`: the first click picks the item up, a click on another slot moves it before that
    // slot, a click on the picked slot removes it.
    BuildNotice click_slot(int slot);
    // REPEAT BUILD: the next item added is followed by a repeat marker.
    void start_repeat() { repeat_mode_ = true; }
    void stop_repeat() noexcept { repeat_mode_ = false; }
    void toggle_autobuild() { autobuild_ = !autobuild_; }
    void drop_pick() noexcept { picked_ = -1; }
    // Design slot `slot` has got another design, `before` is what it held. What waits for the slot keeps that one, as
    // in the original, which makes the ship at the click (#1258): the refits, and the new ships, whose items get a code
    // of their own (kKeptDesignCode and below, only within this screen). The code, or nothing without such an item.
    // Below the codes of every ship record of the largest table: -1000 is ship 900 of a large game (#2022).
    static constexpr std::int16_t kKeptDesignCode = -100 - sim::kMostShipSlots;
    std::optional<std::int16_t> keep_design(int slot, const sim::DesignRecordBytes& before);
    // The same for the items of one code: the largest warship of simple battles (#2071).
    std::optional<std::int16_t> keep_item(std::int16_t item, const sim::DesignRecordBytes& before);
    // An item with that code is in the queue, or a ship of it was made on this visit and taken out again (Classic).
    [[nodiscard]] bool holds(std::int16_t code) const noexcept;
    // Classic: the codes of the ships made on this visit before the new ship of `slot`, also those taken out again: its
    // name counts them. Nothing for another item, and in the Remake, where the order of the list counts.
    [[nodiscard]] std::optional<std::vector<std::int16_t>> made_before(int slot) const;
    // The designs changed while the queue is edited: what the ship list offers now.
    void set_ships(const std::vector<sim::BuildListEntry>& ships) { ships_ = ships; }
    // NO at the question of a special pop: the item is not added, but what the click would have ended ends: the picked
    // slot is put down, and in 1.31 repeat mode still adds its marker, whatever stands before it (0xB1715).
    void decline_add();
    // A refit the popups chose: its item goes into the queue like any other (repeat mode applies here; the screen ends
    // REPEAT BUILD before the popups). The order goes with the command even when the item is taken out again: the ship
    // is lost then. With the rule that gives the ship back (BuildScreenView::refit_kept) such an order is forgotten.
    BuildNotice add_refit(const sim::RefitOrder& refit);
    // A refit ordered on this visit that the game does not know yet.
    [[nodiscard]] bool refit_waits(std::int16_t code) const noexcept;
    // The first item is such a refit: BUY then may order nothing before the player has said YES to the price.
    [[nodiscard]] bool first_waits() const noexcept { return refit_kept_ && refit_waits(queue_.front()); }
    [[nodiscard]] bool refits_in_queue() const noexcept;  // a refit ordered on this screen is in the queue now
    // The slot a click on `slot` would take out of the queue (the item, when it is the repeat marker's), or -1: the
    // picked slot itself, or the other one of an item and its marker.
    [[nodiscard]] int removal_at(int slot) const noexcept;

    // Items that never finish because another item stands behind them: trade goods, housing and repeat markers
    // before a real item (the original asks whether to delete them on OK). The first such slot, or -1. The marker of
    // the bought item does not count while a rule locks it: the order without it would be refused (#693).
    [[nodiscard]] int first_marker_before_item() const noexcept;
    // Deletes every such marker item.
    void delete_markers_before_items();

    // OK: the edited queue, the AUTO BUILD switch and the ordered refits.
    [[nodiscard]] sim::SetBuildQueue command() const;
    // BUY: the same, but the AUTO BUILD switch is kept for OK, and with the rule that gives ships back the refits
    // behind the first item, too: they wait for OK, so that CANCEL still leaves their ships alone.
    [[nodiscard]] sim::SetBuildQueue buy_command() const;
    // CANCEL: nothing to send, or (after a refit was ordered) the queue as it was and the refits, whose ships are lost;
    // no refits with the rule that gives them back. Classic also tells of the new ships that were made and are given
    // up.
    [[nodiscard]] std::optional<sim::SetBuildQueue> cancel_command() const;

private:
    // The steps of an edit.
    [[nodiscard]] bool ship_record_left() const noexcept;
    [[nodiscard]] bool marker_code(std::int16_t code) const noexcept;
    [[nodiscard]] bool bought_first() const noexcept { return bought_ != 0; }
    // The bought first item: it cannot be taken out or moved, nor get something before it. With the rule that locks its
    // repeat marker the marker's slot counts too; 1.31 looks at the first slot only.
    [[nodiscard]] bool bought_slot(int slot) const noexcept {
        return (bought_first() && slot == 0) || (repeat_locked_ && slot == 1);
    }
    // The order with the items' real codes, and the designs that come along with them. `made`: beside the items, which
    // click made them (made_). In Classic the clicks bring the designs.
    using Made = std::array<int, sim::kQueueSlots>;
    [[nodiscard]] sim::SetBuildQueue with_kept_designs(sim::SetBuildQueue order, const Made& made) const;
    void note_made(int slot, std::int16_t code);  // the new ship of the slot took its record
    void note_out(int slot);                      // the ship of the slot, chosen on this visit, gave it back
    void fit_order();                             // forgets old clicks until the order's text is short enough
    bool forget_click();                          // the oldest one that matters least; false when each one is needed
    void forget_refits();   // gives back the ships whose refit is not in the queue any more, if the rule says so
    void squish(int slot);  // removes the slot, later ones move up
    void defragment();
    BuildNotice add(std::int16_t code);
    void remove_slot(int slot);
    void move_before(int from, int to);
    void move_as_original(int from, int to);

    std::vector<sim::BuildListEntry> ships_{};
    int free_planets_ = 0;
    bool base_listed_ = false;  // the original's list (whole_moves_ off)
    Queue queue_{};
    Queue old_queue_{};  // as the screen opened
    bool autobuild_ = false;
    bool old_autobuild_ = false;
    std::uint16_t colony_ = 0;
    std::uint16_t bought_ = 0;
    bool whole_moves_ = true;
    bool lone_repeat_ = true;     // that marker is added (fix.ui.lone_repeat off)
    bool refit_kept_ = false;     // fix.colony.refit_taken_back
    bool repeat_locked_ = false;  // the marker in slot 1 belongs to the bought item and stays
    int free_ship_records_ = 0;
    int committed_ships_ = 0;  // queue items that already hold a ship record when the screen opens
    std::vector<std::int16_t> committed_codes_{};
    std::vector<sim::RefitOrder> refits_{};
    struct KeptItem {
        std::int16_t code = 0;  // in queue_
        std::int16_t item = 0;  // the design slot's item it was
        sim::DesignRecordBytes design{};
    };
    std::vector<KeptItem> kept_{};
    // Classic: the clicks that took or freed a ship record, and which of them made the ship of a slot (counted among
    // the `made` ones, -1 = none).
    struct Click {
        sim::ShipClick::Kind kind = sim::ShipClick::Kind::made;
        std::int16_t code = 0;     // `made`: as in queue_
        std::uint16_t number = 0;  // the others: ShipClick::number
    };
    static constexpr Made kNoneMade{-1, -1, -1, -1, -1, -1, -1};
    bool at_click_ = false;
    bool as_original_ = false;  // BuildScreenView::as_original
    std::vector<Click> clicks_{};
    Made made_ = kNoneMade;
    int picked_ = -1;
    bool repeat_mode_ = false;
};

}  // namespace openmoo2::ui
