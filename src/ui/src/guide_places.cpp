// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every screen's answer to the guide of a campaign: where the part is that a step points at (guide_places.hpp).
#include "openmoo2/ui/guide_places.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>

#include "map_star_names.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/arrival_report_screen.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/ground_screen.hpp"
#include "openmoo2/ui/landing_screen.hpp"
#include "openmoo2/ui/map_growth.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/races_screen.hpp"
#include "openmoo2/ui/research_screen.hpp"
#include "openmoo2/ui/rules_screen.hpp"
#include "openmoo2/ui/star_system_popup.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "openmoo2/ui/wide_tactical.hpp"

namespace openmoo2::ui {
namespace {

render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

render::Rect grown(render::Rect r, std::int32_t by) {
    return {r.x - by, r.y - by, r.w + 2 * by, r.h + 2 * by};
}

// A place that reacts as a whole.
void give(GuideAnswer& out, TutorialMarkKind kind, render::Rect place, std::vector<render::Rect> parts = {}) {
    out.mark = TutorialMark{.kind = kind, .place = place, .parts = std::move(parts)};
    out.field = place;
    out.click = middle(place);
}

// A button with its lit or pressed picture.
void give(GuideAnswer& out, const HeldButton& button, bool sinks = false) {
    if (button.field.empty()) {
        return;
    }
    give(out, TutorialMarkKind::button, button.field);
    out.mark->lit = button.picture;
    out.mark->lit_at = button.at;
    out.mark->sinks = sinks;
}

// The n-th button that a screen names, when there are so many.
void give(GuideAnswer& out, const std::vector<HeldButton>& buttons, std::size_t n) {
    if (n < buttons.size()) {
        give(out, buttons[n]);
    }
}

// CLOSE of a box of a star that stands at `origin`.
HeldButton close_of(const StarSystemPopupArt& art, render::Point origin) {
    const render::Point at{origin.x + kPopupCloseButton.x, origin.y + kPopupCloseButton.y};
    return {
        .field = {at.x, at.y, kPopupCloseButton.w, kPopupCloseButton.h}, .picture = art.close_pressed.get(), .at = at};
}

// The box of a star in the middle of the picture: what stands between it and the picture's edge may touch its rim.
render::Rect report_box() {
    constexpr std::int32_t kRim = 4;
    return {kArrivalReportOrigin.x, kArrivalReportOrigin.y + kRim, kPopupSize.w, kPopupSize.h - 2 * kRim};
}

// The mark lies in this window, so its light goes no further (#2501).
void keep_light_in(GuideAnswer& out, render::Rect window) {
    if (out.mark) {
        out.mark->light_in = window;
    }
}

// The whole box of a star in the middle of the picture.
constexpr render::Rect kReportWindow{kArrivalReportOrigin.x, kArrivalReportOrigin.y, kPopupSize.w, kPopupSize.h};

// The words of a marked line, for the light that stands close round them.
void around_words(GuideAnswer& out, render::Rect words) {
    if (out.mark && !words.empty()) {
        out.mark->words = words;
    }
}

bool asks(const GuideAsk& ask, GuideButton button) {
    return ask.part == GuidePart::button && ask.button == button;
}

// How many cells of the battlefield a ship takes in each direction.
std::int32_t cells_of(int hull) {
    return hull == 0 ? 1 : (hull < 3 ? 2 : 3);
}

bool has(std::span<const std::uint16_t> ships, int ship) {
    return std::ranges::any_of(ships, [ship](std::uint16_t s) { return static_cast<int>(s) == ship; });
}

}  // namespace

// ---- the screens of a new game ----

void NewGameOptionsScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    const std::vector<HeldButton> buttons = held_buttons();
    if (asks(ask, GuideButton::accept)) {
        give(out, buttons, buttons.size() - 1);
    } else if (asks(ask, GuideButton::back)) {
        give(out, buttons, buttons.size() - 2);
    }
}

void RulesScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (asks(ask, GuideButton::accept) || asks(ask, GuideButton::back)) {
        give(out, TutorialMarkKind::button, rules_button_rect(ask.button == GuideButton::accept ? 1 : 0, place()));
        const render::Size canvas = place();
        if (canvas.w <= kScreenSize.w) {
            return;
        }
        // The list reaches up to the frame, so there is no empty place: the box lies over the lower end of the list at
        // the right. The scroll bar, the line at the bottom, the presets and the first of two columns stay in sight.
        constexpr std::int32_t kPipe = 36;
        out.inside = {kPipe, kPipe, scroller_.bar().x - kPipe, rules_bottom_line_y(canvas.h) - kPipe};
        const render::Rect first = rules_line_rect(0, canvas);
        const std::int32_t end = rules_list_columns(canvas.w) == 2 ? first.x + first.w : first.x;
        out.rather.push_back({0, first.y, end, canvas.h - first.y});
    }
}

void RaceSelectScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (ask.part != GuidePart::line || ask.number < 0 || static_cast<std::size_t>(ask.number) >= kRaceButtons) {
        return;
    }
    const auto b = static_cast<std::size_t>(ask.number);
    const render::Point at = race_button_origin(b);
    give(out, HeldButton{.field = {at.x, at.y, kRaceButtonWidth, kRaceButtonHeight},
                         .picture = art_->buttons[b][1].get(),
                         .at = at});
    // The portrait and the words about the race under the pointer.
    out.keep.push_back({kRaceDescriptionAt.x - 20, 60, kRaceDescriptionWidth, 380});
}

void RulerNameScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (asks(ask, GuideButton::accept) && art_->accept) {
        give(out, TutorialMarkKind::button,
             {kRulerAcceptAt.x, kRulerAcceptAt.y, art_->accept->size.w, art_->accept->size.h});
        if (art_->dialog) {
            out.keep.push_back({kRulerDialogAt.x, kRulerDialogAt.y, art_->dialog->size.w, art_->dialog->size.h});
        }
    }
}

void HomeStarPromptScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (asks(ask, GuideButton::accept) && art_->accept) {
        give(out, TutorialMarkKind::button,
             {place_.at.x + kHomePromptAcceptAt.x - kHomePromptAt.x,
              place_.at.y + kHomePromptAcceptAt.y - kHomePromptAt.y, art_->accept->size.w, art_->accept->size.h});
        if (art_->dialog) {
            out.keep.push_back({place_.at.x, place_.at.y, art_->dialog->size.w, art_->dialog->size.h});
        }
    }
}

void BannerScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (ask.part != GuidePart::line) {
        return;
    }
    std::vector<render::Rect> parts;
    render::Rect all{};
    for (std::size_t b = 0; b < kBannerAt.size(); ++b) {
        if (const auto& picture = art_->banners[b]; picture && !taken_[b]) {
            const render::Rect one{kBannerAt[b].x, kBannerAt[b].y, picture->size.w, picture->size.h};
            all = parts.empty() ? one
                                : render::Rect{all.x, all.y, std::max(all.w, one.x + one.w - all.x),
                                               std::max(all.h, one.y + one.h - all.y)};
            parts.push_back(one);
        }
    }
    if (!parts.empty()) {
        const render::Point first =
            middle(parts[std::min<std::size_t>(static_cast<std::size_t>(std::max(ask.number, 0)), parts.size() - 1)]);
        give(out, TutorialMarkKind::line, all, std::move(parts));
        out.click = first;
    }
}

// ---- the map and its boxes ----

void GalaxyMapScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    const MapLayout& places = map_layout_;
    const auto in_sight = [this](render::Point at) {
        const render::ClipRect area = map_area();
        return at.x >= area.x1 && at.x <= area.x2 && at.y >= area.y1 && at.y <= area.y2;
    };
    if (ask.part == GuidePart::star && ask.star >= 0 && static_cast<std::size_t>(ask.star) < view_.stars.size()) {
        const sim::StarSight& star = view_.stars[static_cast<std::size_t>(ask.star)];
        const auto number = static_cast<std::size_t>(ask.star);
        const render::Point at = viewport_.to_screen(star.x, star.y);
        if (in_sight(at)) {
            // The star stands exactly in the middle (#1805): the brackets reach as far to every side as there is room
            // above the name.
            constexpr std::int32_t kLeast = 8, kNameTop = 1;
            const FinePoint exact = growing_place(viewport_, star.x, star.y);
            const render::Point drawn = viewport_.fine ? render::Point{static_cast<std::int32_t>(std::floor(exact.x)),
                                                                       static_cast<std::int32_t>(std::floor(exact.y))}
                                                       : at;
            const std::int32_t star_half = shown_star_side(viewport_, view_, number) / 2;
            const std::int32_t half = std::max(kLeast, star_half - star.size - kNameTop);
            give(out, TutorialMarkKind::star, {drawn.x - half, drawn.y - half, 2 * half + 1, 2 * half + 1});
            const render::ClipRect map = map_area();
            out.mark->ring_in = render::Rect{map.x1, map.y1, map.x2 - map.x1 + 1, map.y2 - map.y1 + 1};
            if (access_look().calm || ask.light) {
                out.rather.push_back(star_ring_area(out.mark->place));
            }
            // The box leaves some room round the star, and its name.
            constexpr std::int32_t kRoom = 17;
            out.keep.push_back({at.x - kRoom, at.y - kRoom, 2 * kRoom + 1, 2 * kRoom + 1});
            if (art_ && has_map_name(view_, number)) {
                out.keep.push_back(map_name_box({canvas_width(), canvas_height()}, *art_, view_, viewport_, number));
            }
            out.field = {at.x - 8, at.y - 8, 17, 17};
            out.click = at;
        }
        return;
    }
    if (ask.part == GuidePart::fleet) {
        for (std::size_t i = 0; i < view_.fleets.size(); ++i) {
            const sim::FleetSight& fleet = view_.fleets[i];
            const auto icon = icon_position(i);
            if (icon && static_cast<int>(fleet.owner) == ask.ships_owner &&
                render::Point{fleet.x, fleet.y} == ask.ships_at) {
                const render::Size size = icon_size(i);
                if (in_sight(*icon)) {
                    give(out, TutorialMarkKind::fleet, {icon->x - 4, icon->y - 4, size.w + 8, size.h + 8});
                    out.field = {icon->x, icon->y, size.w, size.h};
                    const render::ClipRect map = map_area();
                    keep_light_in(out, {map.x1, map.y1, map.x2 - map.x1 + 1, map.y2 - map.y1 + 1});
                }
                return;
            }
        }
        return;
    }
    if (ask.part != GuidePart::button) {
        return;
    }
    render::Rect plate{};
    switch (ask.button) {
        case GuideButton::research:
            give(out, TutorialMarkKind::figure, places.place(kResearchReadout));
            return;
        case GuideButton::colonies:
            plate = kColoniesButton;
            break;
        case GuideButton::planets:
            plate = kPlanetsButton;
            break;
        case GuideButton::races:
            plate = kRacesButton;
            break;
        case GuideButton::turn:
            plate = kTurnButton;
            break;
        default:
            return;
    }
    const render::Rect field = places.place(plate);
    HeldButton found{.field = field};
    for (const HeldButton& b : held_buttons()) {
        if (b.field == field) {
            found = b;
        }
    }
    give(out, found, ask.button != GuideButton::turn);  // the plates of the bar go down as a whole
    if (ask.button == GuideButton::turn) {
        out.rather = own_flights();
    }
}

// What the end of a turn moves (#532): the player's ships that have a course, their way and the star they fly to.
std::vector<render::Rect> GalaxyMapScreen::own_flights() const {
    constexpr std::int32_t kPoint = 8, kStar = 20, kName = 14;
    constexpr int kPoints = 6;            // of the way between the two
    constexpr std::size_t kMostWays = 4;  // with more of them no corner of the map would be free
    std::vector<render::Rect> out;
    std::size_t ways = 0;
    for (std::size_t i = 0; i < view_.fleets.size() && ways < kMostWays; ++i) {
        const sim::FleetSight& fleet = view_.fleets[i];
        const std::size_t to = fleet.route_to != sim::kNoStar ? fleet.route_to : fleet.line_to;
        const auto icon = icon_position(i);
        if (fleet.owner != view_.viewer || to >= view_.stars.size() || !icon) {
            continue;
        }
        ++ways;
        const render::Size size = icon_size(i);
        const render::Point from{icon->x + size.w / 2, icon->y + size.h / 2};
        const render::Point star = viewport_.to_screen(view_.stars[to].x, view_.stars[to].y);
        out.push_back({icon->x - kPoint, icon->y - kPoint, size.w + 2 * kPoint, size.h + 2 * kPoint});
        for (int k = 1; k < kPoints; ++k) {
            const render::Point at{from.x + (star.x - from.x) * k / kPoints, from.y + (star.y - from.y) * k / kPoints};
            out.push_back({at.x - kPoint, at.y - kPoint, 2 * kPoint, 2 * kPoint});
        }
        out.push_back({star.x - kStar, star.y - kStar, 2 * kStar, 2 * kStar + kName});
    }
    return out;
}

void StarSystemPopup::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (asks(ask, GuideButton::back)) {
        give(out, held_buttons(), 0);
    }
    const render::Rect window{origin_.x, origin_.y, kPopupSize.w, kPopupSize.h};
    keep_light_in(out, window);
    out.keep.push_back(window);
}

void PlanetChoiceScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (asks(ask, GuideButton::back)) {
        give(out, close_of(*art_, origin_));
    }
    const render::Rect window{origin_.x, origin_.y, kPopupSize.w, kPopupSize.h};
    keep_light_in(out, window);
    out.keep.push_back(window);
}

void ArrivalReportScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (asks(ask, GuideButton::back) && !find_ && popup_art_) {
        give(out, close_of(*popup_art_, kArrivalReportOrigin));
        keep_light_in(out, kReportWindow);
    }
    out.keep.push_back(report_box());
}

void FleetPanel::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    out.keep.push_back(layout_.box);
    if (asks(ask, GuideButton::back)) {
        give(out, held_buttons(), 0);
        keep_light_in(out, layout_.box);
        return;
    }
    if (ask.part != GuidePart::ships || !takes_orders()) {
        return;
    }
    out.done = true;
    for (std::size_t i = 0; i < view_.ships.size() && i < state_.marked.size(); ++i) {
        const auto row = static_cast<std::int32_t>(i) / kPanelColumns - state_.first_row;
        if (has(ask.ships, view_.ships[i].slot) == static_cast<bool>(state_.marked[i])) {
            continue;
        }
        out.done = false;
        if (row >= 0 && (!layout_.large || row < kPanelRows)) {
            const render::Point cell = layout_.cell(static_cast<std::int32_t>(i) - state_.first_row * kPanelColumns);
            give(out, TutorialMarkKind::planet, {cell.x, cell.y, kPanelCellPitchX, kPanelCellPitchY});
            keep_light_in(out, layout_.box);
            return;
        }
    }
}

void ResearchBoxScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (asks(ask, GuideButton::back) && !advisor()) {
        give(out, TutorialMarkKind::button, kResearchCancelRect);
        return;
    }
    if (ask.part != GuidePart::line || state_.list) {
        return;
    }
    for (std::size_t p = 0; p < sim::kResearchColumns; ++p) {
        const sim::ResearchSlot& slot = view_.slots[p];
        const render::Point origin = research_slot_origin(mode(), p);
        for (std::size_t i = 0; slot.present && i < slot.lines.size(); ++i) {
            if (static_cast<int>(slot.lines[i].app) != ask.number) {
                continue;
            }
            // The rows of the slot that belong to the line: the hit test itself says which.
            const render::Rect box = research_slot_box(origin);
            std::int32_t top = -1, bottom = -1;
            for (std::int32_t y = box.y; y < box.y + box.h; ++y) {
                if (y >= origin.y + kResearchLineDy &&
                    research_line_at(origin, slot.lines.size(), {origin.x + 1, y}) == i) {
                    top = top < 0 ? y : top;
                    bottom = y;
                }
            }
            if (top >= 0) {
                give(out, TutorialMarkKind::line, {origin.x, top, box.x + box.w - origin.x, bottom - top + 1});
                around_words(out, line_words(p, i));
                out.keep.push_back(box);
            }
            return;
        }
    }
}

// ---- lists and colonies ----

void ColoniesListScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (asks(ask, GuideButton::back)) {
        give(out, held_buttons(), 0);
        return;
    }
    const std::size_t rows = std::min(view_.rows.size(), layout_.rows());
    for (std::size_t row = 0; ask.part == GuidePart::line && row < rows; ++row) {
        const sim::ColoniesListRow* shown = row_at(row);
        if (shown != nullptr && static_cast<int>(shown->star) == ask.star) {
            const render::Rect field = list_name_field(row, layout_);
            // The words without the lines of the table.
            give(out, TutorialMarkKind::line, field, {{field.x, field.y + 3, field.w - 3, field.h - 7}});
            // The frame goes along the lines of the whole cell, at the left as far out as the name needs (#2613).
            constexpr std::int32_t kOut = 4, kLineDown = 1, kLineHigh = 27;
            out.mark->frame = render::Rect{field.x - kOut, field.y + kLineDown, field.w + 1, kLineHigh};
            if (state_.summary) {  // a right click has opened it: the next click anywhere only closes it
                out.field = {0, 0, canvas_width(), canvas_height()};
            }
            return;
        }
    }
}

void ColonyScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    const ColonyPlaces& at = places_;
    // Everything about the colony stands in the upper part.
    out.keep.push_back({0, 0, canvas_width(), 192});
    if (asks(ask, GuideButton::back)) {
        give(out, held_buttons(), 0);
    } else if (asks(ask, GuideButton::change)) {
        give(out, change_button());
    } else if (ask.part == GuidePart::colonist && art_) {
        out.done = frame_.carrying;
        const std::vector<render::Rect> people = colonist_places();
        for (std::size_t k = 0, shown = 0; k < art_->pops.size() && k < art_->pop_index.size(); ++k) {
            if (!art_->pops[k].sprite) {
                continue;
            }
            const std::size_t who = art_->pop_index[k];
            if (who < view_.pops.size() && view_.pops[who].employed &&
                static_cast<int>(view_.pops[who].job) == ask.job && shown < people.size()) {
                give(out, TutorialMarkKind::planet, people[shown]);  // the last one wins
            }
            ++shown;
        }
    } else if (ask.part == GuidePart::job && ask.job >= 0 && ask.job < 3) {
        out.done = !frame_.carrying;
        constexpr std::int32_t kFirstRow = 62, kPitch = 30, kHigh = 25;
        const render::Rect row{kPopRowX + at.colonists_x(), kFirstRow + ask.job * kPitch, kPopFieldWidth + at.colonists,
                               kHigh};
        std::vector<render::Rect> people;
        for (const render::Rect& r : colonist_places()) {
            if (r.y >= row.y - 3 && r.y < row.y + row.h) {
                people.push_back(r);
            }
        }
        give(out, TutorialMarkKind::planet, row, std::move(people));
    }
}

void BuildScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (!art_) {
        return;
    }
    // What is chosen, with its cost and words; before OK the list of what will be built too.
    const std::int32_t middle_x = kBuildQueueSlotX + layout_.panel_x();
    out.keep.push_back({middle_x, 0, kBuildQueueSlotWidth + layout_.middle, 200});
    if (asks(ask, GuideButton::accept)) {
        out.keep.push_back(
            {middle_x, kBuildQueueTextTop + layout_.bottom_y() - 30, kBuildQueueSlotWidth + layout_.middle, 60});
    }
    if (asks(ask, GuideButton::accept) || asks(ask, GuideButton::back)) {
        give(out, held_buttons(), ask.button == GuideButton::accept ? 1 : 0);
        return;
    }
    if (ask.part != GuidePart::line) {
        return;
    }
    const auto code = static_cast<std::int16_t>(ask.number);
    if (editor_.in_queue(code)) {
        out.done = true;
        return;
    }
    const auto line = [&](const BuildListPlace& list, std::size_t i) {
        const render::Point at = list.at(i);
        give(out, TutorialMarkKind::line, {at.x, at.y, list.width, list.pitch});
        around_words(out, line_words(list, at, code));
    };
    const std::vector<std::int16_t> buildings = build_building_list(art_->texts, view_);
    const std::vector<sim::BuildListEntry> ships = build_ship_list(view_, editor_);
    if (const auto found = std::ranges::find(buildings, code); found != buildings.end()) {
        line(layout_.buildings(buildings.size()), static_cast<std::size_t>(found - buildings.begin()));
    } else if (const auto ship = std::ranges::find(ships, code, &sim::BuildListEntry::code); ship != ships.end()) {
        line(layout_.ships(ships.size()), static_cast<std::size_t>(ship - ships.begin()));
    }
}

void PlanetsListScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (asks(ask, GuideButton::back)) {
        give(out, held_buttons(), 0);
        return;
    }
    if (asks(ask, GuideButton::send_colony)) {
        out.done = state_.ship_button == 0;
        if (state_.colony_button != 0 && art_->colony_button[1]) {
            const render::Point at{kPlanetColonyButtonAt.x + layout_.extra(), kPlanetColonyButtonAt.y + layout_.down()};
            const render::Size size = art_->colony_button[1]->size;
            give(out,
                 HeldButton{.field = {at.x, at.y, size.w, size.h}, .picture = art_->colony_button[2].get(), .at = at});
        }
        return;
    }
    for (std::size_t r = 0; ask.part == GuidePart::planet && r < layout_.rows(); ++r) {
        const std::size_t at = state_.first + r;
        if (at < state_.list.order.size() &&
            static_cast<int>(view_.planets[state_.list.order[at]].planet) == ask.planet) {
            constexpr std::int32_t kRowHigh = 50;
            const render::Rect row{kPlanetFieldLeft, kPlanetFieldTop + layout_.row_delta(r),
                                   kPlanetFieldRight - kPlanetFieldLeft + layout_.extra(),
                                   kRowHigh + layout_.row_growth(r)};
            // The frame stands round the planet (#1812), the whole line reacts and stays in sight.
            give(out, TutorialMarkKind::planet, planet_place(r));
            out.field = row;
            out.click = middle(row);
            out.keep.push_back(row);
            return;
        }
    }
}

// ---- other empires ----

void RacesScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    const std::vector<HeldButton> buttons = held_buttons();
    if (asks(ask, GuideButton::back)) {
        give(out, buttons, 0);
    } else if (asks(ask, GuideButton::audience)) {
        out.done = state_.mode == RacesMode::audience;
        give(out, buttons, 1);
    } else if (asks(ask, GuideButton::declare_war)) {
        out.done = state_.mode == RacesMode::declare_war;
        give(out, buttons, 3);
    }
    if (ask.part != GuidePart::empire) {
        return;
    }
    // Only the page in sight has panels; for an empire on another page the button that leads to it is marked (#1920).
    for (std::size_t i = 0; i < view_.rows.size(); ++i) {
        if (static_cast<int>(view_.rows[i].empire) != ask.empire) {
            continue;
        }
        const std::size_t page = i / sim::kRacePanels;
        if (page == state_.page) {
            const std::size_t k = i % sim::kRacePanels;
            give(out, TutorialMarkKind::planet, races_portrait_rect(k, state_.places));
            out.keep.push_back(races_field_rect(k, state_.places));
        } else {
            give(out, TutorialMarkKind::planet, races_page_button(page > state_.page ? 1 : 0, state_.places));
        }
        return;
    }
}

void AudienceScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    // The face, and the words at the lower edge.
    constexpr std::int32_t kWords = 400;
    out.keep.push_back({230, 95, 160, 165});
    out.keep.push_back({0, kWords, kScreenSize.w, kScreenSize.h - kWords});
    out.inside = render::Rect{0, 0, kScreenSize.w, kWords};
    if (!asks(ask, GuideButton::leave)) {
        return;
    }
    // Only when the menu is there: before that a click ends the entrance.
    if (state_.level == AudienceLevel::main && lines_act() && !held_buttons().empty() && entry_count() > 0) {
        // Round the words, as far on every side (#1806): the fields reach much farther to the right.
        constexpr std::int32_t kRound = 5;
        const std::size_t last = entry_count() - 1;
        give(out, TutorialMarkKind::planet, grown(entry_words(last), kRound));
        out.field = entry_field(last);
        out.click = middle(out.field);
        render::Rect all = entry_field(0);  // the whole menu with the line above it
        all.w = 0;
        for (std::size_t i = 0; i <= last; ++i) {
            all.w = std::max(all.w, entry_words(i).w);
        }
        all.h = out.field.y + out.field.h - all.y;
        // With long words the box may find no room beside all of them (German): then it hides the ends of the longest.
        constexpr std::int32_t kWide = 180;
        out.rather.push_back({all.x - 10, all.y - 30, all.w + 14, all.h + 35});
        out.keep.push_back({all.x - 10, all.y - 30, std::min(all.w, kWide) + 14, all.h + 35});
    }
}

// The question for the star's name stands on the still scene and is no screen of its own.
void LandingScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (!overlay_) {
        out.done = asks(ask, GuideButton::accept);  // it is not there yet: the scene waits for a click
        // Free stay the title and the facts, the way the two landers come down and the ground they stand on (#1811).
        const std::int32_t left = places_.middle(), low = places_.rows;
        out.keep.push_back({0, 0, canvas_width(), 150});
        out.keep.push_back({200 + left, 0, 270, 330 + low});
        out.keep.push_back({200 + left, 330 + low, 150, kScreenSize.h - 330});
        return;
    }
    overlay_->guide_place(ask, out);
    out.typing = overlay_->takes_text();
    const auto moved = [this](render::Rect& r) { r = overlay_->in_picture(r); };
    moved(out.field);
    out.click = overlay_->in_picture(out.click);
    std::ranges::for_each(out.keep, moved);
    if (out.mark) {
        moved(out.mark->place);
        std::ranges::for_each(out.mark->parts, moved);
        out.mark->lit_at = overlay_->in_picture(out.mark->lit_at);
        if (out.mark->light_in) {
            moved(*out.mark->light_in);
        }
    }
}

void ConfirmBoxScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    out.keep.push_back({145, 150, 350, 185});
    if (asks(ask, GuideButton::yes)) {
        give(out, held_buttons(), 0);
    }
}

// ---- war ----

void TargetDialog::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    out.keep.push_back(report_box());
    if (ask.part != GuidePart::planet) {
        return;
    }
    for (const PopupPlanet& planet : art_->planets) {
        if (static_cast<int>(planet.orbit) != ask.orbit) {
            continue;
        }
        // The brackets lie on those the box itself draws under the pointer (#1807); its field is what reacts.
        give(out, TutorialMarkKind::planet, popup_planet_brackets(planet, kArrivalReportOrigin));
        keep_light_in(out, kReportWindow);
        const render::Rect field = popup_planet_field(*art_, planet);
        out.field = {kArrivalReportOrigin.x + field.x, kArrivalReportOrigin.y + field.y, field.w, field.h};
        out.click = middle(out.field);
        return;
    }
}

void ColonyPopup::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    out.keep.push_back(kColonyPopupBox);
    if (ask.part != GuidePart::button ||
        (model_.drop && bombing_ == sim::BombingState::falling)) {  // bombs fall: watch
        return;
    }
    const auto wanted = ask.button == GuideButton::invade    ? sim::ColonyPopupButton::invade
                        : ask.button == GuideButton::bombard ? sim::ColonyPopupButton::bomb
                                                             : sim::ColonyPopupButton::cancel;
    const sim::ColonyPopupButtons list = buttons();
    // Nobody is left there: only the button that closes the window goes on.
    out.done = list.count == 1 && list.list.front() != wanted;
    for (int k = 0; k < list.count; ++k) {
        if (list.list.at(static_cast<std::size_t>(k)) == wanted) {
            give(out, held_buttons(), static_cast<std::size_t>(k));
        }
    }
    keep_light_in(out, kColonyPopupBox);
}

// The numbers of both sides at the top, and the ground the troops walk and fall on (#1811).
void GroundScreen::guide_place(const GuideAsk& /*ask*/, GuideAnswer& out) const {
    const std::int32_t w = canvas_width();
    out.keep.push_back({0, 0, w, kGroundBoxY + kGroundBoxH});
    const std::int32_t top = kGroundTroopsTop + places_.rows;
    out.keep.push_back({0, top, w, canvas_height() - top});
    out.inside = render::Rect{0, kGroundBoxY + kGroundBoxH, w, top - kGroundBoxY - kGroundBoxH};
    // "Click to go on": the middle, where most would click, stays free.
    constexpr std::int32_t kMiddle = 10;
    out.rather.push_back({w / 2 - kMiddle, 0, 2 * kMiddle, canvas_height()});
}

void TacticalScreen::guide_place(const GuideAsk& ask, GuideAnswer& out) const {
    if (!run_ || !battle_) {
        return;
    }
    const sim::TacticalState& s = run_->state;
    const sim::RecordTable& ships = s.combat.ships;
    const render::Point corner = camera_->corner(s);
    constexpr int kCampaignShip = 0x1E;  // the ship's slot in the game
    const auto cell_place = [&](int x, int y, std::int32_t size) {
        return render::Rect{(x - corner.x) * kTacticalCell, (y - corner.y) * kTacticalCell, size * kTacticalCell,
                            size * kTacticalCell};
    };
    const auto place_of = [&](int ship) {
        return cell_place(ships.u8(ship, sim::sf::grid_x), ships.u8(ship, sim::sf::grid_y),
                          cells_of(ships.u8(ship, sim::sf::hull_class)));
    };
    const render::Rect map{0, 0, canvas_width(), tactical_map_height(canvas_height())};
    // The box stands over empty space: no ship under it, and the panel stays free.
    out.inside = map;
    out.keep.push_back({0, map.h, canvas_width(), canvas_height() - map.h});
    int target = -1;
    for (int i = 1; i < s.combat.count; ++i) {
        if (ships.u8(i, sim::sf::removed) != 0) {
            continue;
        }
        out.keep.push_back(grown(place_of(i), 12));
        if (target < 0 && has(ask.ships, ships.i16(i, kCampaignShip))) {
            target = i;
        }
    }
    const bool gone = target < 0 && !ask.ships.empty();
    if (ask.part == GuidePart::current && s.current > 0 && s.current < s.combat.count) {
        give(out, TutorialMarkKind::fleet, grown(place_of(s.current), 8));
        keep_light_in(out, map);
        out.field = {};  // only to look at: a click on its rim would move it
        return;
    }
    if (ask.part == GuidePart::button) {
        const TacticalButton button = ask.button == GuideButton::done        ? TacticalButton::done
                                      : ask.button == GuideButton::wait      ? TacticalButton::wait
                                      : ask.button == GuideButton::auto_play ? TacticalButton::auto_play
                                                                             : TacticalButton::options;
        if (button != TacticalButton::options && waiting() && !options_.shown()) {
            give(out, held_buttons(), static_cast<std::size_t>(button));
        }
        return;
    }
    if ((ask.part != GuidePart::ship && ask.part != GuidePart::near_ship && ask.part != GuidePart::radar) || gone ||
        target < 0) {
        out.done = gone;
        return;
    }
    // From the mouse to the point that counts (#1091): a cell answers there.
    const std::int32_t from_mouse = hot();
    const render::Rect enemy = place_of(target);
    const render::Rect seen = render::intersect(enemy, map);
    const bool in_sight = seen.w == enemy.w && seen.h == enemy.h;
    if (ask.part == GuidePart::radar || !in_sight) {  // first it must be in sight
        out.done = in_sight;
        // A missile warning stands where the radar is: a click there would ignore it (#1920).
        if (!in_sight && s.step_word == 1 && tactical_human_ship(s)) {
            out.players_choice = true;
            return;
        }
        if (!in_sight && waiting() && !options_.shown()) {
            // A cell is one and a half pixels there.
            const TacticalPanelPlaces panel =
                TacticalPanelPlaces::for_tiles({canvas_width(), canvas_height()}, tiles());
            const render::Point dot = panel.on_canvas({kTacticalRadarAt.x + ships.u8(target, sim::sf::grid_x) * 3 / 2,
                                                       kTacticalRadarAt.y + ships.u8(target, sim::sf::grid_y) * 3 / 2});
            give(out, TutorialMarkKind::planet, {dot.x - 7, dot.y - 7, 16, 16});
            out.click = {dot.x + 1, dot.y + 1};
        }
        return;
    }
    if (ask.part == GuidePart::ship) {
        // Every shot is spent and it still flies: this ship is done, the next one goes on.
        const auto fires = [&](int slot) {
            return ships.i16(s.current, sim::sf::weapon(slot, sim::sf::w_id)) != 0 &&
                   ships.u8(s.current, sim::sf::weapon(slot, sim::sf::w_shots)) > 0 &&
                   battle_->slot_bears(slot, target, false);
        };
        constexpr std::array<int, 8> kSlots{0, 1, 2, 3, 4, 5, 6, 7};
        if (waiting() && !options_.shown() && std::ranges::none_of(kSlots, fires)) {
            give(out, held_buttons(), static_cast<std::size_t>(TacticalButton::done));
            return;
        }
        if (seen.empty()) {
            return;
        }
        give(out, TutorialMarkKind::fleet, grown(enemy, 8));
        keep_light_in(out, map);
        out.field = {enemy.x - from_mouse + 1, enemy.y - from_mouse + 1, enemy.w - 2, enemy.h - 2};
        out.click = middle(out.field);
        return;
    }
    if (!waiting() || options_.shown() || s.current <= 0) {
        return;
    }
    // The cell the current ship can reach that is nearest to the enemy, with a cell of space between them.
    const std::int32_t size = cells_of(ships.u8(s.current, sim::sf::hull_class));
    const int ex = ships.u8(target, sim::sf::grid_x), ey = ships.u8(target, sim::sf::grid_y);
    const int cx = ships.u8(s.current, sim::sf::grid_x), cy = ships.u8(s.current, sim::sf::grid_y);
    std::optional<render::Point> best;
    int best_way = std::numeric_limits<int>::max();
    for (int x = 0; x < sim::kTacticalGridW; ++x) {
        for (int y = 0; y < sim::kTacticalGridH; ++y) {
            if (s.grid[static_cast<std::size_t>(x) * sim::kTacticalGridH + static_cast<std::size_t>(y)] !=
                    sim::kGridLegal ||
                !render::intersect(cell_place(x, y, size), map)
                     .contains({cell_place(x, y, size).x + 1, cell_place(x, y, size).y + 1})) {
                continue;
            }
            const int far = std::max(std::abs(x - ex), std::abs(y - ey));
            // Straight on is nicer than a zigzag.
            const int way = std::abs(far - 3) * 1000 + std::abs(y - ey) * 10 + std::abs(x - cx) + std::abs(y - cy);
            if (way < best_way) {
                best_way = way;
                best = render::Point{x, y};
            }
        }
    }
    if (best) {
        const render::Rect cell = cell_place(best->x, best->y, size);
        give(out, TutorialMarkKind::planet, cell);
        keep_light_in(out, map);
        out.field = {cell.x - from_mouse + 1, cell.y - from_mouse + 1, cell.w - 2, cell.h - 2};
        out.click = middle(out.field);
    } else {
        // It has no way left: its turn ends, the next ship goes on.
        give(out, held_buttons(), static_cast<std::size_t>(TacticalButton::done));
    }
}

}  // namespace openmoo2::ui
