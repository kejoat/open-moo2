// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What clicks on the build screen do to the working copy of the queue.
#include "openmoo2/ui/build_queue_editor.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

// Codes 1..48 are buildings.
bool is_building(int q) {
    return q >= 1 && q <= 0x30;
}
bool takes_record(int q) {  // a new ship item (the design screen entry -13 is no item)
    return (q <= -50 && q >= -99) || q == -11 || q == -12 || q == -16 || q == -17 ||
           q <= BuildQueueEditor::kKeptDesignCode;
}
// A refit's queue code: -100 - ship record.
std::int16_t code_of(const sim::RefitOrder& r) {
    return static_cast<std::int16_t>(-(static_cast<int>(r.ship) + 100));
}
// How many queue entries are ships under construction that held a record when the screen opened.
int holds_record(const std::array<std::int16_t, sim::kQueueSlots>& queue, const std::vector<std::int16_t>& committed) {
    return static_cast<int>(std::ranges::count_if(
        queue, [&](std::int16_t q) { return q <= -100 && std::ranges::find(committed, q) != committed.end(); }));
}

}  // namespace

bool BuildQueueEditor::is_ship(std::int16_t code) noexcept {
    return code <= -100 || takes_record(code);
}

BuildQueueEditor::BuildQueueEditor(const sim::BuildScreenView& view)
    : ships_(view.ships),
      free_planets_(view.free_planets),
      queue_(view.queue),
      old_queue_(view.queue),
      autobuild_(view.autobuild),
      old_autobuild_(view.autobuild),
      colony_(view.colony),
      bought_(view.bought_gone ? std::uint16_t{0} : view.bought),  // the item is gone: nothing is locked
      whole_moves_(view.whole_moves),
      lone_repeat_(view.lone_repeat),
      refit_kept_(view.refit_kept),
      repeat_locked_(view.repeat_locked),
      free_ship_records_(view.free_ship_records),
      committed_ships_(0) {
    for (const std::int16_t q : view.queue) {
        if (q <= -100) {
            committed_codes_.push_back(q);
        }
    }
    committed_ships_ = static_cast<int>(committed_codes_.size());
    base_listed_ = count_of(sim::kColonyBaseBuilding) < free_planets_;
    // See the header.
}

// See the header.
void BuildQueueEditor::after_buy(const sim::BuildScreenView& view) {
    const int picked = picked_;
    const bool repeat = repeat_mode_;
    const bool autobuild = autobuild_;
    const bool listed = base_listed_;
    // The refits BUY kept back stand in the queue where they stood; the other items are those the game has now.
    std::vector<sim::RefitOrder> waiting = refits_;
    std::erase_if(waiting, [&](const sim::RefitOrder& r) {
        return !refit_kept_ || std::ranges::find(view.queue, code_of(r)) != view.queue.end();
    });
    const Queue before = queue_;
    *this = BuildQueueEditor(view);
    if (!waiting.empty()) {
        refits_ = std::move(waiting);
        std::size_t next = 0;
        bool behind = false;  // the repeat marker of a refit waits with it
        for (std::size_t i = 0; i < before.size(); ++i) {
            behind = refit_waits(before[i]) || (behind && before[i] == sim::kQueueRepeat);
            queue_[i] = behind ? before[i] : next < view.queue.size() ? view.queue[next++] : sim::kQueueEmpty;
        }
    }
    picked_ = view.bought_locked && bought_slot(picked) ? -1 : picked;
    repeat_mode_ = repeat;
    autobuild_ = autobuild;
    base_listed_ = listed;
    OPENMOO2_LOG_DEBUG("ui", "build queue of colony {}: after BUY: bought {}, picked slot {} (before {})", colony_,
                       bought_, picked_, picked);
}

bool BuildQueueEditor::building11_listed() const noexcept {
    return whole_moves_ ? count_of(sim::kColonyBaseBuilding) < free_planets_ : base_listed_;
}

bool BuildQueueEditor::in_queue(std::int16_t code) const noexcept {
    return count_of(code) > 0;
}

int BuildQueueEditor::count_of(std::int16_t code) const noexcept {
    return static_cast<int>(std::ranges::count(queue_, code));
}

int BuildQueueEditor::first_empty() const noexcept {
    for (int i = 0; i < sim::kQueueSlots; ++i) {
        if (queue_[static_cast<std::size_t>(i)] == sim::kQueueEmpty) {
            return i;
        }
    }
    return -1;
}

bool BuildQueueEditor::ship_record_left() const noexcept {
    // The original takes the record at the click: the free ones, plus the ones of dropped ships, minus the new items.
    const int wanted = static_cast<int>(std::ranges::count_if(queue_, [](std::int16_t q) { return takes_record(q); }));
    const auto lost = std::ranges::count_if(refits_, [&](const sim::RefitOrder& r) { return !in_queue(code_of(r)); });
    const int released = committed_ships_ - holds_record(queue_, committed_codes_) + static_cast<int>(lost);
    return wanted + 1 <= free_ship_records_ + released;
}

// Trade goods, housing and the repeat marker: entries that never finish.
bool BuildQueueEditor::marker_code(std::int16_t code) const noexcept {
    return code == sim::kQueueTradeGoods || code == sim::kQueueHousing || code == sim::kQueueRepeat;
}

void BuildQueueEditor::squish(int slot) {
    do {
        for (int i = slot; i + 1 < sim::kQueueSlots; ++i) {
            queue_[static_cast<std::size_t>(i)] = queue_[static_cast<std::size_t>(i + 1)];
        }
        queue_[sim::kQueueSlots - 1] = sim::kQueueEmpty;
        // The original's routine goes on while a repeat marker lands in the slot.
    } while (!whole_moves_ && queue_[static_cast<std::size_t>(slot)] == sim::kQueueRepeat);
}

// Closes every gap.
void BuildQueueEditor::defragment() {
    // The original goes over the queue twice, which leaves a gap when an item was put four or more places behind the
    // last one (possible only with an empty slot picked up); a queue here never has one.
    for (int pass = 0; pass < sim::kQueueSlots; ++pass) {
        for (int i = 0; i < sim::kQueueSlots; ++i) {
            if (queue_[static_cast<std::size_t>(i)] == sim::kQueueEmpty) {
                squish(i);
            }
        }
    }
}

// Appends an item at the first empty slot (moving it before a picked slot, adding the repeat marker).
BuildNotice BuildQueueEditor::add(std::int16_t code) {
    const int slot = first_empty();
    if (slot < 0) {
        repeat_mode_ = false;
        return BuildNotice::queue_full;
    }
    if (code == sim::kColonyBaseBuilding && count_of(code) >= free_planets_) {
        return BuildNotice::enough_bases;
    }
    queue_[static_cast<std::size_t>(slot)] = code;
    if (picked_ != -1 && !repeat_mode_) {
        move_before(slot, picked_);
        repeat_locked_ = repeat_locked_ && picked_ != 0;  // another item stands first now
        picked_ = -1;
    }
    if (repeat_mode_) {
        repeat_mode_ = false;
        if (!marker_code(code)) {
            const int next = first_empty();
            if (next < 0) {
                defragment();
                OPENMOO2_LOG_DEBUG("ui", "build queue of colony {}: item {} and its repeat marker do not fit", colony_,
                                   code);
                return BuildNotice::queue_full;
            }
            queue_[static_cast<std::size_t>(next)] = sim::kQueueRepeat;
        }
    }
    defragment();
    OPENMOO2_LOG_TRACE("ui", "build queue of colony {}: item {} added at slot {}", colony_, code, slot);
    return BuildNotice::none;
}

BuildNotice BuildQueueEditor::click_building(std::int16_t code) {
    const auto it = std::ranges::find(queue_, code);
    if (it == queue_.end()) {
        return add(code);
    }
    const int slot = static_cast<int>(it - queue_.begin());
    if (bought_first() && slot == 0) {
        OPENMOO2_LOG_DEBUG("ui", "build queue of colony {}: slot 0 is bought, item {} stays", colony_, code);
        return BuildNotice::bought_locked;
    }
    const auto behind = static_cast<std::size_t>(slot) + 1;
    const int taken = behind < queue_.size() && queue_[behind] == sim::kQueueRepeat ? 2 : 1;  // with its marker
    remove_slot(slot);
    OPENMOO2_LOG_TRACE("ui", "build queue of colony {}: item {} of slot {} removed", colony_, code, slot);
    if (picked_ == slot || (whole_moves_ && picked_ > slot && picked_ < slot + taken)) {
        picked_ = -1;
    } else if (whole_moves_ && picked_ > slot) {
        picked_ -= taken;  // the picked item moved up
    }
    forget_refits();
    return BuildNotice::none;
}

BuildNotice BuildQueueEditor::click_ship(std::int16_t code) {
    if (code == sim::kQueueGap || code == sim::kQueueEmpty) {
        return BuildNotice::none;
    }
    if (is_building(code)) {  // building 11
        base_listed_ = count_of(code) < free_planets_;
        if (!whole_moves_ && !base_listed_ && !ships_.empty()) {
            return click_ship(ships_.front().code);
        }
        return add(code);
    }
    for (const sim::BuildListEntry& e : ships_) {
        if (e.code == code && e.dim) {
            repeat_mode_ = false;
            return BuildNotice::not_buildable;
        }
    }
    if (takes_record(code) && !ship_record_left()) {
        repeat_mode_ = false;
        return BuildNotice::no_free_ship;
    }
    return add(code);
}

// Takes a slot out; a repeat marker goes together with its item.
void BuildQueueEditor::remove_slot(int slot) {
    const auto s = static_cast<std::size_t>(slot);
    if (queue_[s] == sim::kQueueRepeat && slot > 0) {
        // Deleting a repeat marker takes the item it repeats with it.
        squish(slot);
        squish(slot - 1);
        return;
    }
    const bool marker_follows = slot + 1 < sim::kQueueSlots && queue_[s + 1] == sim::kQueueRepeat;
    if (marker_follows) {
        squish(slot + 1);
    }
    squish(slot);
}

// Moves the slot's item (with its marker) before the target slot.
void BuildQueueEditor::move_before(int from, int to) {
    if (!whole_moves_) {
        move_as_original(from, to);
        return;
    }
    // An item and its repeat marker are one unit; it is inserted at the target unit's index of the queue without it (an
    // item moved from before the target lands behind it).
    struct Unit {
        std::int16_t item = sim::kQueueEmpty;
        bool repeat = false;
    };
    std::vector<Unit> units;
    std::size_t source = 0;
    std::size_t target = 0;
    for (int i = 0; i < sim::kQueueSlots; ++i) {
        const std::int16_t code = queue_[static_cast<std::size_t>(i)];
        if (code == sim::kQueueRepeat && !units.empty() && !units.back().repeat) {
            units.back().repeat = true;
        } else {
            units.push_back({.item = code});
        }
        if (i == from) {
            source = units.size() - 1;
        }
        if (i == to) {
            target = units.size() - 1;
        }
    }
    const Unit moved = units[source];
    units.erase(units.begin() + static_cast<std::ptrdiff_t>(source));
    units.insert(units.begin() + static_cast<std::ptrdiff_t>(target), moved);
    std::size_t at = 0;
    for (const Unit& u : units) {
        queue_[at++] = u.item;
        if (u.repeat) {
            queue_[at++] = sim::kQueueRepeat;
        }
    }
}

// 0xB230D of 1.31. Its removal already takes the marker behind the item along, but a second one follows for the marker:
// moving an item with a repeat marker deletes the item that stood behind the pair (docs/re/build-screen.md "Editing").
void BuildQueueEditor::move_as_original(int from, int to) {
    const auto at = [&](int slot) -> std::int16_t& { return queue_[static_cast<std::size_t>(slot)]; };
    const auto insert = [&](int slot, std::int16_t code) {
        for (int i = sim::kQueueSlots - 1; i > slot; --i) {
            at(i) = at(i - 1);
        }
        if (slot < sim::kQueueSlots) {
            at(slot) = code;
        }
    };
    if (to > 0 && at(to) == sim::kQueueRepeat) {
        --to;
    }
    if (from > 0 && at(from) == sim::kQueueRepeat) {
        --from;
    }
    const std::int16_t item = at(from);
    const bool marker = from + 1 < sim::kQueueSlots && at(from + 1) == sim::kQueueRepeat;
    squish(from);
    insert(to, item);
    if (marker) {
        const int behind = to <= from ? 1 : 0;
        if (from + behind < sim::kQueueSlots) {
            squish(from + behind);
        }
        insert(to + behind, sim::kQueueRepeat);
    }
}

BuildNotice BuildQueueEditor::click_slot(int slot) {
    if (slot < 0 || slot >= sim::kQueueSlots) {
        return BuildNotice::none;
    }
    if (picked_ == -1) {
        if (bought_slot(slot)) {
            return BuildNotice::bought_locked;
        }
        // An empty slot is picked up like any other (0xB2542 does not look at it): the next click only ends that.
        // REPEAT BUILD ends with a click on the queue, and the pick with it.
        picked_ = repeat_mode_ ? -1 : slot;
        OPENMOO2_LOG_TRACE("ui", "build queue of colony {}: slot {} picked up (picked {})", colony_, slot, picked_);
        repeat_mode_ = false;
        return BuildNotice::none;
    }
    const int from = picked_;
    if (bought_slot(slot) || bought_slot(from)) {
        picked_ = -1;
        return BuildNotice::bought_locked;
    }
    if (removal_at(slot) >= 0) {
        remove_slot(slot);  // clicking an item and its own marker deletes the pair
    } else {
        move_before(from, slot);
    }
    if (from != slot) {
        defragment();
    }
    forget_refits();
    picked_ = -1;
    OPENMOO2_LOG_DEBUG(
        "ui", "build queue of colony {}: slot {} clicked with slot {} picked: queue {} {} {} {} {} {} {}", colony_,
        slot, from, queue_[0], queue_[1], queue_[2], queue_[3], queue_[4], queue_[5], queue_[6]);
    repeat_mode_ = false;
    return BuildNotice::none;
}

// See the header.
int BuildQueueEditor::first_marker_before_item() const noexcept {
    for (int i = 0; i < sim::kQueueSlots; ++i) {
        if (!marker_code(queue_[static_cast<std::size_t>(i)]) || (repeat_locked_ && i == 1)) {
            continue;
        }
        for (int k = i + 1; k < sim::kQueueSlots; ++k) {
            if (queue_[static_cast<std::size_t>(k)] != sim::kQueueEmpty) {
                return i;
            }
        }
    }
    return -1;
}

// One pass of the original's loop: the item that moves up into a removed slot is not looked at, so a second marker
// behind the first one is left for the next question. The original asks at every marker whether any of the queue stands
// before an item, not whether this one does (0xB09CE): with two of them left the last one goes, which may stay (#1827).
void BuildQueueEditor::delete_markers_before_items() {
    for (int i = 0; i < sim::kQueueSlots; ++i) {
        if (marker_code(queue_[static_cast<std::size_t>(i)]) && !(repeat_locked_ && i == 1)) {
            bool behind = !whole_moves_ && first_marker_before_item() >= 0;
            for (int k = i + 1; k < sim::kQueueSlots; ++k) {
                behind = behind || queue_[static_cast<std::size_t>(k)] != sim::kQueueEmpty;
            }
            if (behind) {
                do {
                    squish(i);  // with the repeat markers behind it
                } while (queue_[static_cast<std::size_t>(i)] == sim::kQueueRepeat);
            }
        }
    }
}

// See the header.
BuildNotice BuildQueueEditor::add_refit(const sim::RefitOrder& refit) {
    const std::int16_t code = code_of(refit);
    if (first_empty() < 0) {
        repeat_mode_ = false;
        return BuildNotice::refit_queue_full;
    }
    const BuildNotice n = add(code);
    if (n == BuildNotice::none && in_queue(code)) {
        refits_.push_back(refit);
    }
    return n;
}

int BuildQueueEditor::removal_at(int slot) const noexcept {
    if (picked_ < 0 || slot < 0 || slot >= sim::kQueueSlots || bought_slot(slot) || bought_slot(picked_)) {
        return -1;
    }
    const auto marker = [&](int k) {
        return k > 0 && k < sim::kQueueSlots && queue_[static_cast<std::size_t>(k)] == sim::kQueueRepeat;
    };
    const bool removes =
        slot == picked_ || (slot == picked_ - 1 && marker(picked_)) || (slot == picked_ + 1 && marker(picked_ + 1));
    if (!removes) {
        return -1;
    }
    return marker(slot) ? slot - 1 : slot;
}

bool BuildQueueEditor::refit_waits(std::int16_t code) const noexcept {
    return std::ranges::any_of(refits_, [&](const sim::RefitOrder& r) { return code_of(r) == code; });
}

void BuildQueueEditor::forget_refits() {
    if (refit_kept_) {
        std::erase_if(refits_, [&](const sim::RefitOrder& r) { return !in_queue(code_of(r)); });
    }
}

bool BuildQueueEditor::refits_in_queue() const noexcept {
    return std::ranges::any_of(refits_, [&](const sim::RefitOrder& r) { return in_queue(code_of(r)); });
}

void BuildQueueEditor::decline_add() {
    if (!repeat_mode_) {
        picked_ = -1;
        return;
    }
    repeat_mode_ = false;
    const int slot = first_empty();
    if (lone_repeat_ && slot >= 0) {
        queue_[static_cast<std::size_t>(slot)] = sim::kQueueRepeat;
    }
    OPENMOO2_LOG_DEBUG("ui", "build queue of colony {}: NO with REPEAT BUILD on, marker {}", colony_,
                       lone_repeat_ ? slot : -1);
}

// See the header.
std::optional<std::int16_t> BuildQueueEditor::keep_design(int slot, const sim::DesignRecordBytes& before) {
    constexpr int kFirstDesign = -50;  // the queue code of design slot 0, the next slots below it
    for (sim::RefitOrder& r : refits_) {
        if (!r.design && !r.kept && r.design_slot == slot) {
            r.kept = before;
            r.design_slot = 0;
            OPENMOO2_LOG_DEBUG("ui", "build queue of colony {}: the refit of ship {} keeps the old design of slot {}",
                               colony_, r.ship, slot);
        }
    }
    return keep_item(static_cast<std::int16_t>(kFirstDesign - slot), before);
}

// See the header.
std::optional<std::int16_t> BuildQueueEditor::keep_item(std::int16_t item, const sim::DesignRecordBytes& before) {
    if (!in_queue(item)) {
        return std::nullopt;
    }
    const auto code = static_cast<std::int16_t>(kKeptDesignCode - static_cast<int>(kept_.size()));
    std::ranges::replace(queue_, item, code);
    kept_.push_back({.code = code, .item = item, .design = before});
    OPENMOO2_LOG_DEBUG("ui", "build queue of colony {}: {} items of code {} keep their design", colony_, count_of(code),
                       item);
    return code;
}

// See the header.
sim::SetBuildQueue BuildQueueEditor::with_kept_designs(sim::SetBuildQueue order) const {
    order.kept.clear();
    for (std::size_t i = 0; i < order.items.size(); ++i) {
        const auto k = std::ranges::find(kept_, order.items[i], &KeptItem::code);
        if (k != kept_.end()) {
            order.items[i] = k->item;
            order.kept.push_back({.item = static_cast<std::uint8_t>(i), .design = k->design});
        }
    }
    return order;
}

// The order OK sends.
sim::SetBuildQueue BuildQueueEditor::command() const {
    return with_kept_designs({.colony = colony_, .items = queue_, .autobuild = autobuild_, .refits = refits_});
}

sim::SetBuildQueue BuildQueueEditor::buy_command() const {
    sim::SetBuildQueue order = command();
    order.autobuild = old_autobuild_;
    if (refit_kept_) {
        // The first item is the one that is bought, so its refit has to be ordered now.
        order.items.fill(sim::kQueueEmpty);
        std::size_t n = 0;
        bool behind = false;  // the repeat marker of a refit waits with it
        for (std::size_t i = 0; i < queue_.size(); ++i) {
            behind = i > 0 && (refit_waits(queue_[i]) || (behind && queue_[i] == sim::kQueueRepeat));
            if (!behind) {
                order.items[n++] = queue_[i];
            }
        }
        order = with_kept_designs(std::move(order));
        std::erase_if(order.refits, [&](const sim::RefitOrder& r) { return code_of(r) != queue_.front(); });
    }
    return order;
}

std::optional<sim::SetBuildQueue> BuildQueueEditor::cancel_command() const {
    if (refits_.empty() || refit_kept_) {
        return std::nullopt;
    }
    return sim::SetBuildQueue{.colony = colony_, .items = old_queue_, .autobuild = old_autobuild_, .refits = refits_};
}

}  // namespace openmoo2::ui
