// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the original leaves of the messages' black outline in the row above their first line
// (docs/re/diplomacy-audience.md "What is copied to the screen"): its buffers and marks, replayed for one screen row.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

#include "openmoo2/ui/audience_screen.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::int32_t kColumns = kScreenSize.w;
constexpr std::int32_t kGroup = 4;                               // marks count groups of four pixels
constexpr std::int32_t kPointerWidth = 26, kPointerHeight = 24;  // marked around the pointer (0x124ECB)
constexpr std::int32_t kRound = static_cast<std::int32_t>(kAudienceLoopFrames) - 1;

// A row's mark: one span from the first to the last column anything was marked in.
struct Mark {
    std::int32_t first = 0;
    std::int32_t last = -1;

    // Marks the columns `from`..`to`, widened to whole groups.
    void add(std::int32_t from, std::int32_t to) {
        from = std::max(from, 0) / kGroup * kGroup;
        to = std::min(to, kColumns - 1) / kGroup * kGroup + kGroup - 1;
        first = last < 0 ? from : std::min(first, from);
        last = std::max(last, to);
    }
    // Marks what a frame draws in this row.
    void add(const AudienceRowChange& row) {
        if (row.last >= 0) {
            add(row.first, row.last);
        }
    }
    // The marked span as a set of columns.
    [[nodiscard]] AudienceColumns columns() const {
        if (last < 0) {
            return {};
        }
        AudienceColumns out;
        out.set();
        out >>= static_cast<std::size_t>(kColumns - 1 - last + first);
        return out << static_cast<std::size_t>(first);
    }
};

// One screen row of the original's two buffers.
struct Row {
    AudienceColumns work{};    // outline pixels in the buffer the scene is drawn to
    AudienceColumns screen{};  // and on the screen
    Mark restored{};           // what the step before took back from the background: copied in the next step
};

}  // namespace

AudienceColumns audience_outline(const AudienceArt& art, const AudienceState& state, std::int32_t row,
                                 std::span<const AudienceRowText> texts) {
    const std::int32_t shown = state.frame - static_cast<std::int32_t>(kAudienceEntranceFrames);
    Row r;
    if (shown < 0 || art.loop_changes.empty() || texts.empty()) {
        return r.screen;
    }
    const auto y = static_cast<std::size_t>(row);
    const auto changes = [&](std::size_t entrance) -> const AudienceRowChange& {
        return art.entrance_changes.at(entrance).at(y);
    };
    constexpr std::size_t kLastRoom = kAudienceEntranceFrames - 1;
    // One pass of the original's drawing routine, `age` passes before the present one.
    const auto step = [&](std::int32_t age, const AudienceRowText* text) {
        const std::int32_t k = shown - age;
        // After a complete entrance the hologram starts with its second frame (0x17BB2): the first pass is the
        // entrance's last one.
        const bool room = k == 0 && !state.cut;
        const std::size_t picture = audience_loop_picture(k);
        const AudienceRowChange& drawn = room ? changes(kLastRoom) : art.loop_changes.at(picture).at(y);
        Mark copy = r.restored;
        Mark restore;
        r.work &= ~drawn.pixels;
        copy.add(drawn);
        // The last frame of an animation is marked like any other drawing, the others only for the copy (0x12CD2D).
        if (room || picture % static_cast<std::size_t>(kRound) == 0) {
            if (k > 0 || room) {
                restore.add(drawn);
            }
        }
        if (k == 0 && state.cut && static_cast<std::size_t>(state.room) == kLastRoom) {
            copy.add(changes(kLastRoom));
        }
        if (k == 0 && state.restarted) {
            copy.add(0, kColumns - 1);
        }
        if (text != nullptr && text->covers) {
            r.work.reset();
            copy.add(text->left, kColumns - 1);
            restore.add(text->left, kColumns - 1);
        } else if (text != nullptr) {
            r.work |= text->outline;
        }
        for (const AudiencePointer& p : state.pointer) {
            if (p.age == age && p.at.y <= row && row <= p.at.y + kPointerHeight) {
                copy.add(p.at.x, p.at.x + kPointerWidth);
                restore.add(p.at.x, p.at.x + kPointerWidth);
            }
        }
        const AudienceColumns copied = copy.columns();
        r.screen = (r.screen & ~copied) | (r.work & copied);
        r.work &= ~restore.columns();
        r.restored = restore;
    };
    const std::int32_t oldest = texts.front().last;
    if (oldest < shown) {
        step(oldest + 1, nullptr);  // for what it marks
    }
    for (const AudienceRowText& text : texts) {
        const std::int32_t start = std::min(text.last, shown);
        for (std::int32_t age = start; age >= text.first; --age) {
            step(age, &text);
            // Two rounds later every further round repeats the one before.
            const std::int32_t rest = (age - text.first) / kRound;
            if (state.pointer.empty() && rest > 0 && start - age >= 2 * kRound && shown - age > kRound) {
                age -= rest * kRound;
            }
        }
    }
    return r.screen;
}

}  // namespace openmoo2::ui
