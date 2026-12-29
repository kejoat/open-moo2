// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/colony_send_box.hpp"

#include <algorithm>
#include <tuple>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/wide_colony.hpp"

namespace openmoo2::ui {
namespace {

// Pictures of the box.
constexpr std::string_view kPanels = "COLPUPS.LBX";
constexpr std::string_view kRaceIcons = "RACEICON.LBX";
constexpr std::size_t kBoxPicture = 16;
constexpr std::size_t kCancelPicture = 17;
constexpr std::size_t kUpPicture = 19;
constexpr std::size_t kDownPicture = 20;

// Places inside the box.
constexpr std::int32_t kRowTop = 54;
constexpr std::int32_t kNameX = 15;
constexpr std::int32_t kNameWidth = 130;
constexpr std::int32_t kNameHeight = 28;
constexpr std::int32_t kPopX = 148;
constexpr std::int32_t kPopWidth = 283;  // 441 - 148 - 30 / 3: more icons than fit are squeezed
constexpr std::int32_t kPopPitch = 30;
constexpr std::int32_t kTrackLength = 164;

// The drawing order of the colonists of all jobs: as in the panel's rows, with the job before the empire.
std::vector<std::size_t> row_order(const std::vector<sim::PopSight>& pops) {
    std::vector<std::size_t> order = colonist_order(pops);
    std::erase_if(order, [&](std::size_t k) { return !pops[k].employed; });
    std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) {
        const sim::PopSight& x = pops[a];
        const sim::PopSight& y = pops[b];
        return std::tuple{x.kind, x.conquered, x.job} < std::tuple{y.kind, y.conquered, y.job};
    });
    return order;
}

// The list's scroll bar.
void draw_scroll_bar(Surface& surface, std::size_t count, std::size_t first, std::int32_t left) {
    auto& fb = surface.pixels();
    const std::int32_t track = kSendTrack.x + left;
    const std::int32_t right = track + kSendTrack.w - 1;
    constexpr std::int32_t kTop = kSendTrack.y;
    constexpr std::int32_t kBottom = kSendTrack.y + kSendTrack.h - 1;
    if (count < kSendRows) {
        fb.fill_rect({track, kSendTrack.y, kSendTrack.w, kSendTrack.h}, 0x50);
        return;
    }
    const auto n = static_cast<std::int32_t>(count);
    const auto f = static_cast<std::int32_t>(first);
    const std::int32_t top = f * kTrackLength / n + kTop;
    const std::int32_t bottom = (f + static_cast<std::int32_t>(kSendRows)) * kTrackLength / n + kTop;
    // The original's order: top, left, right, bottom edge (the corners show the later line).
    fb.fill_rect({track, top, kSendTrack.w, bottom - top + 1}, 0xE5);
    fb.fill_rect({track, top, kSendTrack.w, 1}, 0xE6);
    fb.fill_rect({track, top, 1, bottom - top + 1}, 0xE6);
    fb.fill_rect({right, top, 1, bottom - top + 1}, 0xE4);
    fb.fill_rect({track, bottom, kSendTrack.w, 1}, 0xE4);
    for (const render::Point p : {render::Point{track, kTop}, {right, kTop}, {track, kBottom}, {right, kBottom}}) {
        fb.put(p, 0x50);
    }
}

// True when a point is on the picture drawn at `at`.
bool inside(const std::shared_ptr<const render::Sprite>& sprite, render::Point at, render::Point p) {
    return sprite && render::Rect{at.x, at.y, sprite->size.w, sprite->size.h}.contains(p);
}

}  // namespace

// Loads the box, its buttons and each row's colonist icons; the first failure is the error.
Expected<std::shared_ptr<const ColonySendArt>, std::string> load_colony_send_art(
    Assets& assets, const std::vector<SendRow>& rows, std::shared_ptr<const ColonyPanelArt> panel) {
    auto art = std::make_shared<ColonySendArt>();
    std::string error;
    const auto load = [&](std::string_view archive, std::size_t entry) -> std::shared_ptr<const render::Sprite> {
        auto sprite = assets.sprite(archive, entry);
        if (!sprite) {
            error = error.empty() ? sprite.error() : error;
            return nullptr;
        }
        return *sprite;
    };
    art->box = load(kPanels, kBoxPicture);
    art->cancel = load(kPanels, kCancelPicture);
    art->up = load(kPanels, kUpPicture);
    art->down = load(kPanels, kDownPicture);
    art->cancel_pressed = pressed_picture(assets, kPanels, kCancelPicture);
    art->up_pressed = pressed_picture(assets, kPanels, kUpPicture);
    art->down_pressed = pressed_picture(assets, kPanels, kDownPicture);
    art->panel = std::move(panel);
    for (const SendRow& row : rows) {
        std::vector<ColonyPanelSprite>& icons = art->pops.emplace_back();
        const std::vector<std::size_t> order = row_order(row.pops);
        const std::int32_t count = std::max(1, static_cast<std::int32_t>(order.size()));
        const std::int32_t pitch = std::min(kPopPitch, std::max(1, kPopWidth / count));
        for (std::size_t i = 0; i < order.size(); ++i) {
            icons.push_back({load(kRaceIcons, colonist_picture(row.pops[order[i]])),
                             {kPopX + pitch * static_cast<std::int32_t>(i), 0}});
        }
    }
    if (!error.empty()) {
        OPENMOO2_LOG_WARN("ui", "colony send box: not loaded: {}", error);
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const ColonySendArt>{std::move(art)};
}

// Draws the box with the visible rows and the carried colonists.
void draw_colony_send_box(Surface& surface, const ColonySendArt& art, const std::vector<SendRow>& rows,
                          std::size_t first, std::optional<render::Point> pointer, std::int32_t left) {
    surface.clear_clip();
    if (art.box) {
        surface.draw(*art.box, {left, 0});
    }
    for (std::size_t r = 0; r < kSendRows && first + r < rows.size(); ++r) {
        const std::int32_t y = kRowTop + kSendRowPitch * static_cast<std::int32_t>(r);
        if (art.panel) {
            draw_colony_label(surface, *art.panel, rows[first + r].name, rows[first + r].alarm, {left + kNameX, y},
                              kNameWidth, kNameHeight);
        }
        for (const ColonyPanelSprite& s : art.pops[first + r]) {
            if (s.sprite) {
                surface.draw(*s.sprite, {left + s.at.x, y + s.at.y});
            }
        }
    }
    draw_scroll_bar(surface, rows.size(), first, left);
    if (pointer && art.panel) {
        draw_colony_carried(surface, *art.panel, *pointer);
    }
}

// Keeps the list's scroll place across openings.
ColonySendBox::ColonySendBox(std::shared_ptr<const ColonySendArt> art, std::vector<SendRow> rows, Pick pick,
                             std::optional<render::Point> pointer, std::shared_ptr<ColonyScroll> scroll)
    : art_(std::move(art)),
      rows_(std::move(rows)),
      pick_(std::move(pick)),
      pointer_(pointer),
      shared_(scroll ? std::move(scroll) : std::make_shared<ColonyScroll>()),
      first_(shared_->first(rows_.size(), kSendRows)) {}

// The box draws its own carried colonists instead of the pointer.
int ColonySendBox::pointer_cursor(render::Point /*at*/) const noexcept {
    return kPointerNone;
}

// The box's left edge on this canvas.
std::int32_t ColonySendBox::left() const {
    return ColonyPlaces::for_width(canvas_width()).send_box_x();
}

// Help areas moved with the box.
ScreenHelp ColonySendBox::help() const {
    ScreenHelp out = help::colony_send();
    for (HelpArea& a : out.areas) {
        a.x1 = static_cast<std::int16_t>(a.x1 + left());
        a.x2 = static_cast<std::int16_t>(a.x2 + left());
    }
    return out;
}

// Scrolls the list within its ends.
void ColonySendBox::scroll(std::int64_t rows) {
    const auto last =
        std::max<std::int64_t>(0, static_cast<std::int64_t>(rows_.size()) - static_cast<std::int64_t>(kSendRows));
    first_ = static_cast<std::size_t>(std::clamp<std::int64_t>(static_cast<std::int64_t>(first_) + rows, 0, last));
    shared_->keep(rows_.size(), kSendRows, first_);
}

// Pictures shown while a button is held.
PressUse ColonySendBox::press_use(render::Point at, MouseButton button) const {
    const bool on_bar = button == MouseButton::left && rows_.size() > kSendRows && kSendBarField.contains(at);
    return on_bar ? PressUse::follows : PressUse::waits;
}

std::vector<HeldButton> ColonySendBox::held_buttons() const {
    if (!art_) {
        return {};
    }
    const std::int32_t dx = left();
    return {held_button(art_->cancel_pressed, {kSendCancelAt.x + dx, kSendCancelAt.y}),
            held_button(art_->up_pressed, {kSendUpAt.x + dx, kSendUpAt.y}),
            held_button(art_->down_pressed, {kSendDownAt.x + dx, kSendDownAt.y})};
}

MarkFields ColonySendBox::mark_fields() const {
    MarkFields out;
    if (!art_) {
        return out;
    }
    const std::int32_t dx = left();
    const auto line = [dx](std::size_t r) {
        return render::Rect{kSendRowField.x + dx, kSendRowField.y + kSendRowPitch * static_cast<std::int32_t>(r),
                            kSendRowField.w, kSendRowField.h};
    };
    for (std::size_t r = 0; r < kSendRows && first_ + r < rows_.size(); ++r) {
        out.add(line(r), rows_[first_ + r].colony);
        out.lit_rows.push_back(line(r));
    }
    const render::Rect top = line(0);
    out.list = render::Rect{top.x, top.y, top.w, line(kSendRows - 1).y + top.h - top.y};
    out.lines = static_cast<std::int32_t>(kSendRows);
    if (art_->cancel) {
        out.add_button({kSendCancelAt.x + dx, kSendCancelAt.y, art_->cancel->size.w, art_->cancel->size.h});
    }
    return out;
}

std::int32_t ColonySendBox::scroll_list(std::int32_t lines) {
    const std::size_t before = first_;
    scroll(lines);
    return static_cast<std::int32_t>(first_) - static_cast<std::int32_t>(before);
}

bool ColonySendBox::show_entry(std::int64_t name) {
    const auto it = std::ranges::find_if(rows_, [name](const SendRow& r) { return r.colony == name; });
    if (it == rows_.end()) {
        return false;
    }
    const auto row = static_cast<std::int64_t>(it - rows_.begin());
    const auto first = static_cast<std::int64_t>(first_);
    const auto seen = static_cast<std::int64_t>(kSendRows);
    scroll(row < first ? row - first : row >= first + seen ? row - first - seen + 1 : 0);
    return true;
}

// Escape and CANCEL close; a row picks its colony; keys, wheel and bar scroll.
Transition ColonySendBox::handle(const InputEvent& input) {
    InputEvent event = input;  // in the box's own columns
    event.pos.x -= left();
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape) {
            OPENMOO2_LOG_DEBUG("ui", "colony send box: cancelled by escape");
            return Transition::pop();
        }
        if (event.key == Key::up || event.key == Key::down) {
            scroll(event.key == Key::up ? -1 : 1);
        }
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_wheel) {
        scroll(-event.wheel);
        return Transition::stay();
    }
    pointer_ = input.pos;
    if (bar_hold_.takes(event, kSendBarField) && rows_.size() > kSendRows) {
        const std::int32_t row =
            row_at_height(event.pos.y - kSendBarField.y, kTrackLength, static_cast<std::int32_t>(rows_.size()),
                          static_cast<std::int32_t>(kSendRows));
        scroll(std::int64_t{row} - static_cast<std::int64_t>(first_));
        return Transition::stay();
    }
    if (event.type != InputEvent::Type::mouse_down || event.button != MouseButton::left || !art_) {
        return Transition::stay();
    }
    if (inside(art_->cancel, kSendCancelAt, event.pos)) {
        OPENMOO2_LOG_DEBUG("ui", "colony send box: cancelled");
        return Transition::pop();
    }
    if (inside(art_->up, kSendUpAt, event.pos)) {
        scroll(-1);
    } else if (inside(art_->down, kSendDownAt, event.pos)) {
        scroll(1);
    }
    for (std::size_t r = 0; r < kSendRows && first_ + r < rows_.size(); ++r) {
        render::Rect field = kSendRowField;
        field.y += kSendRowPitch * static_cast<std::int32_t>(r);
        if (field.contains(event.pos)) {
            OPENMOO2_LOG_DEBUG("ui", "colony send box: colony {} picked", rows_[first_ + r].colony);
            Transition next = pick_ ? pick_(rows_[first_ + r].colony) : Transition::stay();
            return next.kind == Transition::Kind::push && next.next ? Transition::replace(std::move(next.next))
                                                                    : Transition::pop();
        }
    }
    return Transition::stay();
}

// Draws the box.
void ColonySendBox::draw(Surface& surface) {
    if (art_) {
        draw_colony_send_box(surface, *art_, rows_, first_, pointer_, left());
    }
}

// The carried colonists stay above a held button.
void ColonySendBox::draw_over_held(Surface& surface) {
    if (pointer_ && art_ && art_->panel) {
        draw_colony_carried(surface, *art_->panel, *pointer_);
    }
}

}  // namespace openmoo2::ui
