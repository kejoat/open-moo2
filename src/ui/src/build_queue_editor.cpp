// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/build_queue_editor.hpp"

#include <algorithm>

namespace openmoo2::ui {
namespace {

bool is_building(int q) {
    return q >= 1 && q <= 0x30;
}

// Items that need a ship record (a new design or automatic design): not created by the remake yet.
bool is_new_ship(int q) {
    return (q <= -50 && q >= -99) || q == sim::kQueueColonyShip || q == -13 || q == sim::kQueueTransport ||
           q == sim::kQueueLargestHull || q == sim::kQueueOutpostShip;
}

}  // namespace

BuildQueueEditor::BuildQueueEditor(const sim::BuildScreenView& view)
    : ships_(view.ships),
      free_planets_(view.free_planets),
      queue_(view.queue),
      autobuild_(view.autobuild),
      colony_(view.colony),
      bought_(view.bought) {}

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

bool BuildQueueEditor::marker_code(std::int16_t code) const noexcept {
    return code == sim::kQueueTradeGoods || code == sim::kQueueHousing || code == sim::kQueueRepeat;
}

void BuildQueueEditor::squish(int slot) {
    for (int i = slot; i + 1 < sim::kQueueSlots; ++i) {
        queue_[static_cast<std::size_t>(i)] = queue_[static_cast<std::size_t>(i + 1)];
    }
    queue_[sim::kQueueSlots - 1] = sim::kQueueEmpty;
}

void BuildQueueEditor::defragment() {
    // The original squeezes every empty slot out, twice over the queue.
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < sim::kQueueSlots; ++i) {
            if (queue_[static_cast<std::size_t>(i)] == sim::kQueueEmpty) {
                squish(i);
            }
        }
    }
}

BuildNotice BuildQueueEditor::add(std::int16_t code) {
    const int slot = first_empty();
    if (slot < 0) {
        repeat_mode_ = false;
        return BuildNotice::queue_full;
    }
    if (code == sim::kColonyBaseBuilding && count_of(code) >= free_planets_) {
        return BuildNotice::enough_bases;
    }
    if (is_new_ship(code)) {
        // A design or automatic design needs a ship record taken at once (mode 6): not modelled.
        repeat_mode_ = false;
        return BuildNotice::new_ship;
    }
    queue_[static_cast<std::size_t>(slot)] = code;
    if (picked_ != -1 && !repeat_mode_) {
        move_before(slot, picked_);
        picked_ = -1;
    }
    if (repeat_mode_) {
        repeat_mode_ = false;
        if (!marker_code(code)) {
            const int next = first_empty();
            if (next < 0) {
                defragment();
                return BuildNotice::queue_full;
            }
            queue_[static_cast<std::size_t>(next)] = sim::kQueueRepeat;
        }
    }
    defragment();
    return BuildNotice::none;
}

BuildNotice BuildQueueEditor::click_building(std::int16_t code) {
    const auto it = std::ranges::find(queue_, code);
    if (it == queue_.end()) {
        return add(code);
    }
    const int slot = static_cast<int>(it - queue_.begin());
    if (bought_first() && slot == 0) {
        return BuildNotice::bought_locked;
    }
    remove_slot(slot);
    if (picked_ == slot) {
        picked_ = -1;
    }
    return BuildNotice::none;
}

BuildNotice BuildQueueEditor::click_ship(std::int16_t code) {
    if (code == sim::kQueueGap || code == sim::kQueueEmpty) {
        return BuildNotice::none;
    }
    if (is_building(code)) {
        return add(code);  // building 11
    }
    for (const sim::BuildListEntry& e : ships_) {
        if (e.code == code && e.dim) {
            repeat_mode_ = false;
            return BuildNotice::not_buildable;
        }
    }
    return add(code);
}

void BuildQueueEditor::remove_slot(int slot) {
    const auto s = static_cast<std::size_t>(slot);
    if (queue_[s] == sim::kQueueRepeat && slot > 0) {
        // Deleting a repeat marker takes the item it repeats with it.
        squish(slot);
        squish(slot - 1);
        return;
    }
    const bool marker_follows = slot + 1 < sim::kQueueSlots && queue_[s + 1] == sim::kQueueRepeat;
    squish(slot);
    if (marker_follows) {
        squish(slot);  // the marker moved up into this slot
    }
}

void BuildQueueEditor::move_before(int from, int to) {
    int p = from;
    if (queue_[static_cast<std::size_t>(p)] == sim::kQueueRepeat && p > 0) {
        --p;
    }
    const std::int16_t item = queue_[static_cast<std::size_t>(p)];
    const bool marker = p + 1 < sim::kQueueSlots && queue_[static_cast<std::size_t>(p + 1)] == sim::kQueueRepeat;
    squish(p);
    if (marker) {
        squish(p);
    }
    // Insert at the target index of the squeezed queue (an item moved from before the target lands behind it).
    const int need = marker ? 2 : 1;
    for (int i = sim::kQueueSlots - 1; i >= to + need; --i) {
        queue_[static_cast<std::size_t>(i)] = queue_[static_cast<std::size_t>(i - need)];
    }
    queue_[static_cast<std::size_t>(to)] = item;
    if (marker && to + 1 < sim::kQueueSlots) {
        queue_[static_cast<std::size_t>(to + 1)] = sim::kQueueRepeat;
    }
}

BuildNotice BuildQueueEditor::click_slot(int slot) {
    if (slot < 0 || slot >= sim::kQueueSlots) {
        return BuildNotice::none;
    }
    const auto s = static_cast<std::size_t>(slot);
    if (picked_ == -1) {
        if (bought_first() && slot == 0) {
            return BuildNotice::bought_locked;
        }
        // An empty slot cannot be picked up (the original's field has no item).
        if (queue_[s] != sim::kQueueEmpty) {
            picked_ = slot;
        }
        return BuildNotice::none;
    }
    const int from = picked_;
    if (bought_first() && (slot == 0 || from == 0)) {
        picked_ = -1;
        return BuildNotice::bought_locked;
    }
    if (from == slot) {
        remove_slot(slot);
    } else {
        const auto f = static_cast<std::size_t>(from);
        const bool marker_pair =
            (queue_[f] == sim::kQueueRepeat && from > 0 && from - 1 == slot) ||
            (from + 1 < sim::kQueueSlots && queue_[f + 1] == sim::kQueueRepeat && from + 1 == slot);
        if (marker_pair) {
            remove_slot(slot);  // clicking an item and its own marker deletes the pair
        } else {
            move_before(from, slot);
        }
        defragment();
    }
    picked_ = -1;
    return BuildNotice::none;
}

int BuildQueueEditor::first_marker_before_item() const noexcept {
    for (int i = 0; i < sim::kQueueSlots; ++i) {
        if (!marker_code(queue_[static_cast<std::size_t>(i)])) {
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

void BuildQueueEditor::delete_markers_before_items() {
    for (int i = 0; i < sim::kQueueSlots; ++i) {
        if (marker_code(queue_[static_cast<std::size_t>(i)])) {
            bool behind = false;
            for (int k = i + 1; k < sim::kQueueSlots; ++k) {
                behind = behind || queue_[static_cast<std::size_t>(k)] != sim::kQueueEmpty;
            }
            if (behind) {
                squish(i);
                --i;
            }
        }
    }
}

sim::SetBuildQueue BuildQueueEditor::command() const {
    return sim::SetBuildQueue{.colony = colony_, .items = queue_, .autobuild = autobuild_};
}

}  // namespace openmoo2::ui
