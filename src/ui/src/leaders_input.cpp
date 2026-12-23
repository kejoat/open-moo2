// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The clicks and keys of the leaders screen (docs/re/leaders-screen.md "Actions", issue #247).
#include <algorithm>
#include <format>
#include <utility>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/leader_offer_screen.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/pointer.hpp"

namespace openmoo2::ui {
namespace {

// H string numbers of the questions and messages.
constexpr std::size_t kHInPool = 0x111;        // "where is": idle
constexpr std::size_t kHNoPlace = 0x112;       // "where is": unassigned or on offer
constexpr std::size_t kHShowFleet = 0x115;     // "where is": the display moves to the ship's fleet
constexpr std::size_t kHShowStar = 0x116;      // ... to the star
constexpr std::size_t kHNotLocated = 0x114;    // ... the ship is in no fleet shown on the map
constexpr std::size_t kHAssignTravel = 0x118;  // assign: turns, leader, post
constexpr std::size_t kHAssign = 0x119;        // assign without travel: leader, post
constexpr std::size_t kHReplaceOnWay = 0x11A;  // the post is taken by a leader on its way there
constexpr std::size_t kHReplace = 0x11B;       // the post is taken
constexpr std::size_t kHInService = 0x122;     // HIRE mode: not an offered leader
constexpr std::size_t kHTooExpensive = 0x123;  // treasury, leader, cost
constexpr std::size_t kHDismiss = 0x126;       // question
constexpr std::size_t kHPoolRefused = 0x12B;   // an offered leader cannot go to the pool
constexpr std::size_t kHSupportShip = 0x12C;   // no officers on support ships
constexpr std::uint8_t kOffered = 4;
constexpr std::uint8_t kAtWork = 1;

// The clickable area of a picture at a place; empty without the picture.
render::Rect rect_of(const std::shared_ptr<const render::Sprite>& s, render::Point at) {
    return s ? render::Rect{at.x, at.y, s->size.w, s->size.h} : render::Rect{};
}

// A text of the data with its numbers and names filled in.
std::string text_of(const LeadersTexts& texts, std::size_t number, std::initializer_list<FormatArg> args) {
    return format_game_text(texts.h_string(number), std::vector<FormatArg>{args});
}

// The fields of panel `s`: the name and skills, and the portrait.
bool on_panel(std::size_t s, render::Point at, std::int32_t growth) {
    const std::int32_t y = kLeaderPanelTop + kLeaderPanelPitch * static_cast<std::int32_t>(s);
    return render::Rect{92, y, 205 + growth, 109}.contains(at) || render::Rect{8, y, 84, 97}.contains(at);
}
// The portrait alone.
bool on_portrait(std::size_t s, render::Point at) {
    return render::Rect{8, kLeaderPanelTop + kLeaderPanelPitch * static_cast<std::int32_t>(s), 84, 97}.contains(at);
}

// The fleet icon of the small map under the pointer (the first of the list lies on top), -1 none.
std::int32_t fleet_icon_at(const sim::LeadersView& view, const LeadersArt& art, const FleetsMapLayout& map,
                           render::Point at) {
    if (!art.fleets) {
        return -1;
    }
    for (std::size_t i = 0; i < view.fleets.icons.size(); ++i) {
        const auto& pictures =
            art.fleets->small_icons[std::min<std::size_t>(view.fleets.icons[i].picture, kFleetsSmallPictures - 1)];
        if (rect_of(pictures[0], fleets_icon_at(view.fleets, *art.fleets, i, map)).contains(at)) {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

}  // namespace

// The listed leader of a record number, on the shown page.
const sim::LeaderRow* LeadersScreen::row_of(std::int32_t record) const noexcept {
    for (const sim::LeaderRow& row : view_.rows[page()]) {
        if (row.record == record) {
            return &row;
        }
    }
    return nullptr;
}

// The ships of the fleet icon shown, only for an own fleet.
const std::vector<sim::FleetsShip>* LeadersScreen::shown_ships() const noexcept {
    const auto icon = static_cast<std::size_t>(state_.fleet_icon);
    if (state_.fleet_icon < 0 || icon >= view_.fleets.ships.size() || view_.fleets.icons[icon].owner != view_.viewer) {
        return nullptr;
    }
    return &view_.fleets.ships[icon];
}

// Opens the colony page at a star, to send a leader there.
void LeadersScreen::open_at_star(std::int16_t star) {
    state_.page = 1;
    state_.star = star;
    const auto i = static_cast<std::size_t>(star);
    // Without a colony of the viewer the system is only looked at: nobody is sent there.
    state_.chosen = star >= 0 && i < view_.has_colony.size() && view_.has_colony[i] ? star : std::int16_t{-1};
}

// The app's hooks; the shown star gets its system pictures.
void LeadersScreen::set_host(LeadersHost host) {
    host_ = std::move(host);
    show_system(state_.star);
}

// Shows this star's system on the colony page.
void LeadersScreen::show_system(std::int16_t star) {
    state_.star = star;
    if (state_.page == 1 && host_.star_shown) {
        host_.star_shown(star);
    }
}

int LeadersScreen::pointer_cursor(render::Point) const noexcept {
    return state_.mode == LeadersMode::none ? kPointerNormal : kPointerWho;
}

// ---- the steps of the visit

// Adds a step (hire, assign ...) if the app accepts it; the steps are applied on leaving.
bool LeadersScreen::run(const sim::LeaderStep& step) {
    if (!host_.preview) {
        return false;
    }
    std::vector<sim::LeaderStep> next = steps_;
    next.push_back(step);
    auto view = host_.preview(next);
    if (!view) {
        return false;
    }
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: step action {} for leader {} refused", static_cast<int>(step.action),
                       step.leader);
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: step action {} for leader {}, target {}", static_cast<int>(step.action),
                       step.leader, step.target);
    steps_ = std::move(next);
    view_ = std::move(*view);
    return true;
}

// The view again with the steps so far.
void LeadersScreen::refresh() {
    if (!host_.preview) {
        return;
    }
    if (auto view = host_.preview(steps_)) {
        view_ = std::move(*view);
    }
}

// Also without a step: leaving the screen recalculates the empire.
Transition LeadersScreen::leave() {
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: left with {} steps", steps_.size());
    if (host_.commit) {
        host_.commit(std::exchange(steps_, {}));
    }
    return Transition::pop();
}

// ---- boxes

// Opening a box ends the scan: nothing is lit under it but the selected leader.
void LeadersScreen::end_scan() noexcept {
    state_.hover = -1;
    state_.hover_ship = -1;
}

// A question box; `follow_up` gets the answer.
Transition LeadersScreen::ask(std::string text, std::function<Transition(bool)> follow_up) {
    end_scan();
    auto box = load_confirm_box_art(*host_.assets);
    if (!box) {
        OPENMOO2_LOG_WARN("ui", "leaders screen: no question box: {}", box.error());
        return Transition::stay();
    }
    auto screen = std::make_unique<ConfirmBoxScreen>(*box, art_->fonts, std::move(text), nullptr,
                                                     box_text_base(kQuestionKindBase, 0));
    screen->set_follow_up(std::move(follow_up));
    return Transition::push(std::move(screen));
}

// A message box with one OK.
Transition LeadersScreen::notice(std::string text) {
    end_scan();
    auto box = load_notice_box_art(*host_.assets);
    if (!box) {
        OPENMOO2_LOG_WARN("ui", "leaders screen: no notice box: {}", box.error());
        return Transition::stay();
    }
    return Transition::push(std::make_unique<NoticeBoxScreen>(*box, art_->fonts, std::move(text), kNoticeTextBaseMap));
}

// The warning box with the running lights.
Transition LeadersScreen::warning(std::string text) {
    end_scan();
    return Transition::push(std::make_unique<AttackNoticeScreen>(host_.assets, art_->fonts, std::move(text)));
}

// ---- hire, pool, dismiss, assign

// Refuses unless offered and affordable; else the offer box.
Transition LeadersScreen::hire(const sim::LeaderRow& row) {
    const std::string full = leader_full_name(art_->texts, row, page());
    state_.selected = row.record;  // the panel stays lit under the box
    state_.drop_selection = true;
    if (row.status != kOffered) {
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: hire of leader {} refused, not on offer (status {})", row.record,
                           row.status);
        return notice(text_of(art_->texts, kHInService, {std::string_view{full}}));
    }
    if (view_.treasury < row.cost) {
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: hire of leader {} refused, cost {} over treasury {}", row.record,
                           row.cost, view_.treasury);
        return notice(text_of(art_->texts, kHTooExpensive, {view_.treasury, std::string_view{full}, row.cost}));
    }
    auto art = load_leader_offer_art(*host_.assets, row, art_->rules, LeaderOfferMode::leaders_screen);
    if (!art) {
        OPENMOO2_LOG_WARN("ui", "leaders screen: {}", art.error());
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: offer of leader {} opened, cost {}", row.record, row.cost);
    state_.drop_selection = false;
    end_scan();
    state_.popup_open = true;
    auto answer = [this, record = row.record](bool yes) {
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: offer of leader {} answered {}", record, yes ? "hire" : "no");
        state_.selected = -1;
        state_.popup_open = false;
        if (yes && run({.action = sim::LeaderAction::hire, .leader = record})) {
            state_.mode = LeadersMode::none;
        }
    };
    return Transition::push(std::make_unique<LeaderOfferScreen>(*art, row, page(), LeaderOfferMode::leaders_screen,
                                                                view_.treasury, std::string{}, std::move(answer)));
}

// Sends a leader to the pool; an offered one cannot go there.
Transition LeadersScreen::pool(const sim::LeaderRow& row) {
    if (row.status == kOffered) {
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: leader {} is only on offer, not to the pool", row.record);
        return warning(
            text_of(art_->texts, kHPoolRefused, {std::string_view{leader_rank_name(art_->texts, row, page())}}));
    }
    run({.action = sim::LeaderAction::pool, .leader = row.record});
    state_.mode = LeadersMode::none;
    state_.selected = -1;
    return Transition::stay();
}

// Asks before sending a leader to a star or ship, and once more when the post is taken.
Transition LeadersScreen::assign(const sim::LeaderRow& row, std::int32_t post) {
    const bool ship = state_.page == 0;
    const auto index = static_cast<std::size_t>(post);
    std::string place;
    const sim::LeaderRow* holder = nullptr;
    if (ship) {
        if (const auto* ships = shown_ships()) {
            for (const sim::FleetsShip& s : *ships) {
                place = s.slot == post ? s.name : place;
            }
        }
    } else {
        place = view_.stars[index].map.name;
    }
    for (const sim::LeaderRow& other : view_.rows[page()]) {
        // The original also asks for an officer's own ship; a colony leader's own star is never asked.
        if (other.status == kAtWork && other.place_index == post && (ship || other.record != row.record)) {
            holder = &other;
        }
    }
    const std::int32_t turns = index < row.travel.size() ? row.travel[index] : 0;
    const std::string name = leader_rank_name(art_->texts, row, page());
    std::string question =
        turns == 0 ? text_of(art_->texts, kHAssign, {std::string_view{name}, std::string_view{place}})
                   : text_of(art_->texts, kHAssignTravel, {turns, std::string_view{name}, std::string_view{place}});
    std::string replace;
    if (holder != nullptr) {
        const std::string full = leader_full_name(art_->texts, *holder, page());
        replace = text_of(art_->texts, holder->timer < 1 ? kHReplace : kHReplaceOnWay,
                          {std::string_view{full}, std::string_view{place}});
    }
    const sim::LeaderStep step{
        .action = sim::LeaderAction::assign, .leader = row.record, .target = static_cast<std::uint16_t>(post)};
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: asks to send leader {} to post {} ({} turns, post taken {})", row.record,
                       post, turns, holder != nullptr);
    auto done = [this, step](bool yes) {
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: answer for leader {}: {}", step.leader, yes ? "send" : "no");
        if (yes) {
            run(step);
        }
        state_.selected = -1;
        state_.selected_ship = -1;
        return Transition::stay();
    };
    if (replace.empty()) {
        return ask(std::move(question), std::move(done));
    }
    return ask(std::move(question),
               [this, replace = std::move(replace), done](bool yes) { return yes ? ask(replace, done) : done(false); });
}

// A click on a leader's panel, by the mode (hire, dismiss, pool) or the selection.
Transition LeadersScreen::click_panel(std::int32_t record) {
    const sim::LeaderRow* row = row_of(record);
    if (row == nullptr || !host_.assets) {
        return Transition::stay();
    }
    if (state_.selected == record) {
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: leader {} deselected", record);
        state_.selected = -1;
        return Transition::stay();
    }
    state_.selected = record;
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: leader {} clicked, status {}, mode {}", record, row->status,
                       static_cast<int>(state_.mode));
    const bool idle = row->status == 0 || row->status == 2;
    switch (state_.mode) {
        case LeadersMode::hire:
            return hire(*row);
        case LeadersMode::dismiss:
            return ask(text_of(art_->texts, kHDismiss, {std::string_view{leader_full_name(art_->texts, *row, page())}}),
                       [this, leader = row->record](bool yes) {
                           if (yes && run({.action = sim::LeaderAction::dismiss, .leader = leader})) {
                               state_.mode = LeadersMode::none;
                               state_.selected = -1;
                           }
                           return Transition::stay();
                       });
        case LeadersMode::pool:
            if (idle) {
                state_.selected = -1;
                state_.mode = LeadersMode::none;
                return Transition::stay();
            }
            return pool(*row);
        case LeadersMode::none:
            break;
    }
    if (row->status == kOffered) {
        return hire(*row);
    }
    if (state_.page == 0) {
        return state_.selected_ship >= 0 ? assign(*row, state_.selected_ship) : Transition::stay();
    }
    if (state_.chosen < 0 || static_cast<std::size_t>(state_.chosen) >= view_.stars.size()) {
        return Transition::stay();
    }
    if (row->place_index == state_.chosen) {
        state_.selected = -1;
        return Transition::stay();
    }
    return assign(*row, state_.chosen);
}

// Selects a ship; with a leader selected the question to assign follows.
Transition LeadersScreen::click_ship(std::int32_t slot) {
    if (state_.selected_ship == slot) {
        state_.selected_ship = -1;
        return Transition::stay();
    }
    const auto* ships = shown_ships();
    const auto ship = std::find_if(ships->begin(), ships->end(), [&](const auto& s) { return s.slot == slot; });
    if (ship == ships->end()) {
        return Transition::stay();
    }
    if (ship->kind != 0) {
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: ship {} is a support ship, no officer", slot);
        return warning(art_->texts.h_string(kHSupportShip));
    }
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: ship {} selected", slot);
    state_.selected_ship = slot;
    const sim::LeaderRow* row = row_of(state_.selected);
    return row != nullptr && row->status != kOffered ? assign(*row, slot) : Transition::stay();
}

// Switches a mode on, or off when it is on.
void LeadersScreen::toggle(LeadersMode mode) noexcept {
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: mode {} {}", static_cast<int>(mode), state_.mode == mode ? "off" : "on");
    state_.mode = state_.mode == mode ? LeadersMode::none : mode;
}

// HIRE: hires the selected leader, else switches the mode.
Transition LeadersScreen::press_hire() {
    if (const sim::LeaderRow* row = row_of(state_.selected)) {
        return hire(*row);
    }
    toggle(LeadersMode::hire);
    state_.selected = -1;
    state_.selected_ship = -1;
    return Transition::stay();
}

// POOL: pools the selected leader, else switches the mode.
Transition LeadersScreen::press_pool() {
    const sim::LeaderRow* row = row_of(state_.selected);
    if (state_.mode != LeadersMode::pool && row != nullptr) {
        return pool(*row);
    }
    toggle(LeadersMode::pool);
    return Transition::stay();
}

// ---- the display

// 0 = ship officers, 1 = colony leaders.
void LeadersScreen::show_page(std::size_t page) {
    if (state_.page == page) {
        return;
    }
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: page {} shown", page);
    state_.page = page;
    state_.selected = -1;
    state_.selected_ship = -1;
    state_.hover_ship = -1;
    state_.hover = -1;
    state_.scanned = -1;
    if (page == 0) {
        state_.fleet_icon = view_.fleets.first_own_icon();
        state_.first_row = 0;
    } else {
        state_.chosen = state_.star;
    }
}

// The two arrows: the next star with a colony of the viewer (it is chosen too) or the next own fleet, round the ends.
void LeadersScreen::cycle(std::int32_t direction) {
    if (state_.page == 1) {
        const auto count = static_cast<std::int32_t>(view_.stars.size());
        for (std::int32_t k = 1; k <= count; ++k) {
            const std::int32_t star = ((state_.star + direction * k) % count + count) % count;
            if (static_cast<std::size_t>(star) < view_.has_colony.size() &&
                view_.has_colony[static_cast<std::size_t>(star)]) {
                show_system(static_cast<std::int16_t>(star));
                OPENMOO2_LOG_DEBUG("ui", "leaders screen: star {} shown and chosen", star);
                state_.chosen = state_.star;
                return;
            }
        }
        return;
    }
    const std::int32_t icon = view_.fleets.next_fleet(
        state_.fleet_icon, direction, [&](std::size_t i) { return view_.fleets.icons[i].owner == view_.viewer; });
    if (icon >= 0) {
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: fleet icon {} shown", icon);
        state_.fleet_icon = icon;
        state_.first_row = 0;
        state_.hover_ship = -1;
        state_.selected_ship = -1;
    }
}

// Scrolls the ship grid.
void LeadersScreen::scroll(std::int32_t rows) noexcept {
    const auto* ships = shown_ships();
    const std::int32_t count = layout_.rows_of(ships ? ships->size() : 0);
    state_.bar.follow(count, std::clamp(state_.first_row, 0, std::max(0, count - kLeaderGridRows)));
    state_.bar.scroll(rows);
    state_.first_row = state_.bar.first;
}

// Dragging the bar of the ship grid; true when the event was taken.
bool LeadersScreen::hold_bar(const InputEvent& event) {
    const auto* ships = shown_ships();
    const std::int32_t count = layout_.rows_of(ships ? ships->size() : 0);
    const bool on_bar = bar_hold_.takes(event, kLeaderBarField, layout_.extra());
    if (state_.page != 0 || state_.mode != LeadersMode::none || count <= kLeaderGridRows) {
        return false;
    }
    if (!on_bar) {
        // Nothing else reacts to a pointer that holds the bar.
        return bar_hold_.held() && event.type == InputEvent::Type::mouse_move;
    }
    state_.bar.follow(count, state_.first_row);
    state_.bar.hold(event.pos.y - kLeaderBarField.y);
    state_.first_row = state_.bar.first;
    return true;
}

void LeadersScreen::canvas_changed() {
    const std::int32_t top_ship = state_.first_row * layout_.columns;
    layout_ = LeadersLayout::for_width(canvas_width());
    state_.first_row = top_ship / layout_.columns;
    scroll(0);
}

// What the pointer scans: a panel, the system display or a ship, and a star marker.
void LeadersScreen::track_pointer(render::Point at) {
    // The panel fields exist for the listed leaders only; the pointer on one scans it.
    state_.hover = -1;
    for (std::size_t s = 0; s < view_.rows[page()].size(); ++s) {
        if (on_panel(s, at, layout_.rows_growth)) {
            state_.hover = static_cast<std::int32_t>(s);
        }
    }
    // The planets, fleet icons and gates of the system display (the pointer on them shows brackets and boxes).
    state_.system_hover =
        PopupHover{.bracket_frame = state_.system_hover.bracket_frame, .icon_frame = state_.system_hover.icon_frame};
    if (state_.page == 1) {
        if (const auto found = art_->systems.find(static_cast<std::uint16_t>(state_.star));
            found != art_->systems.end()) {
            state_.system_hover = popup_hover_at(*found->second, kLeadersSystemOrigin, {at.x - layout_.middle(), at.y},
                                                 state_.system_hover);
        }
    } else if (const auto* ships = shown_ships()) {
        state_.hover_ship = -1;
        for (std::int32_t cell = 0; cell < layout_.ships(); ++cell) {
            const auto k = static_cast<std::size_t>(state_.first_row * layout_.columns + cell);
            const render::Point corner = layout_.cell_at(cell);
            const render::Rect field{corner.x, corner.y, kFleetsCellSize, kFleetsCellSize};
            if (k < ships->size() && field.contains(at)) {
                state_.hover_ship = static_cast<std::int32_t>(k);
            }
        }
    }
    // A star marker's field (5 x 5 pixels, hypothesis): the pointer on it scans the star; the scan stays.
    for (std::size_t i = 0; i < view_.stars.size(); ++i) {
        const render::Point star = leaders_star_at(view_, i, layout_);
        if (render::Rect{star.x - 2, star.y - 2, 5, 5}.contains(at) && layout_.map().box.contains(at)) {
            state_.scanned = static_cast<std::int32_t>(i);
            state_.hover_ship = -1;
        }
    }
}

// ---- events

namespace {
render::Rect shifted(render::Rect r, std::int32_t dx) noexcept {
    return {r.x + dx, r.y, r.w, r.h};
}
}  // namespace

// Fields that act when let go; only some look pressed.
std::vector<HeldButton> LeadersScreen::held_buttons() const {
    enum Picture : std::uint8_t {
        up,
        down,
        prev,
        next,
        hire_offer,
        to_pool,
        dismiss,
        back,
        cancel
    };  // LeadersArt::pressed
    const std::int32_t left = layout_.rows_growth;
    const std::int32_t right = layout_.extra();
    std::vector<HeldButton> out;
    const auto add = [&](Picture picture, render::Point at, std::int32_t dx) {
        out.push_back(held_button(art_->pressed.at(picture), {at.x + dx, at.y}));
    };
    add(back, kLeaderReturnAt, right);
    // The arrows look pressed in every mode, although they do nothing while one is on (verified 2026-12-23).
    add(prev, kLeaderPrevAt, left);
    add(next, kLeaderNextAt, right);
    const bool acts = host_.assets != nullptr && host_.preview;
    if (state_.mode == LeadersMode::hire) {
        if (acts) {
            add(cancel, kLeaderCancelAt, left);
        }
        return out;
    }
    if (acts && !view_.rows[page()].empty()) {
        // POOL and DISMISS never look pressed (fields without a picture in the original, verified 2026-12-23).
        out.push_back({.field = {kLeaderPoolAt.x + left, kLeaderPoolAt.y, 75, 28}});
        out.push_back({.field = {kLeaderDismissAt.x + left, kLeaderDismissAt.y, 75, 28}});
        if (view_.offer_waiting[page()]) {
            add(hire_offer, kLeaderHireAt, left);
        }
    }
    // A leader's panel and the small map count where the button is let go, as the fields of the original.
    for (std::size_t s = 0; acts && s < view_.rows[page()].size(); ++s) {
        const std::int32_t y = kLeaderPanelTop + kLeaderPanelPitch * static_cast<std::int32_t>(s);
        out.push_back({.field = {92, y, 205 + layout_.rows_growth, 109}});
        out.push_back({.field = {8, y, 84, 97}});
    }
    if (state_.mode != LeadersMode::none) {
        return out;
    }
    out.push_back({.field = layout_.map().box});
    out.push_back({.field = shifted(kLeaderShipTabField, left)});  // the tabs have no pressed look
    out.push_back({.field = kLeaderColonyTabField});
    if (state_.page == 0) {
        add(up, kLeaderScrollUpAt, right);
        add(down, kLeaderScrollDownAt, right);
    }
    return out;
}

// A left click: RETURN, the buttons, a panel, then tabs, arrows, map and ships.
Transition LeadersScreen::click(render::Point at) {
    const std::int32_t left = layout_.rows_growth;
    const std::int32_t right = layout_.extra();
    const auto moved = [](render::Point p, std::int32_t dx) { return render::Point{p.x + dx, p.y}; };
    if (rect_of(art_->return_button, moved(kLeaderReturnAt, right)).contains(at)) {
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: RETURN");
        return leave();
    }
    const auto& rows = view_.rows[page()];
    const bool acts = host_.assets != nullptr && host_.preview;
    if (acts && state_.mode == LeadersMode::hire && rect_of(art_->cancel, moved(kLeaderCancelAt, left)).contains(at)) {
        state_.mode = LeadersMode::none;
        state_.selected = -1;
        state_.selected_ship = -1;
        return Transition::stay();
    }
    if (acts && state_.mode != LeadersMode::hire && !rows.empty()) {
        if (rect_of(art_->dull_pool, moved(kLeaderPoolAt, left)).contains(at)) {
            return press_pool();
        }
        if (rect_of(art_->dull_dismiss, moved(kLeaderDismissAt, left)).contains(at)) {
            toggle(LeadersMode::dismiss);
            return Transition::stay();
        }
        if (view_.offer_waiting[page()] && rect_of(art_->dull_hire, moved(kLeaderHireAt, left)).contains(at)) {
            return press_hire();
        }
    }
    for (std::size_t s = 0; acts && s < rows.size(); ++s) {
        if (on_panel(s, at, layout_.rows_growth)) {
            return click_panel(rows[s].record);
        }
    }
    if (state_.mode != LeadersMode::none) {
        return Transition::stay();  // everything else waits until the mode is left
    }
    if (shifted(kLeaderShipTabField, left).contains(at)) {
        show_page(0);
    } else if (kLeaderColonyTabField.contains(at)) {
        show_page(1);
    } else if (rect_of(art_->prev, moved(kLeaderPrevAt, left)).contains(at)) {
        cycle(-1);
    } else if (rect_of(art_->next, moved(kLeaderNextAt, right)).contains(at)) {
        cycle(1);
    } else if (layout_.map().box.contains(at)) {
        if (const std::int32_t icon = fleet_icon_at(view_, *art_, layout_.map(), at); icon >= 0 && state_.page == 0) {
            OPENMOO2_LOG_DEBUG("ui", "leaders screen: fleet icon {} chosen on the small map", icon);
            state_.fleet_icon = icon;
            state_.first_row = 0;
            state_.hover_ship = -1;
            state_.selected_ship = -1;
        } else if (state_.scanned >= 0 && state_.page == 1) {
            // A star with a colony of the viewer: its system is shown; a click on the chosen star un-chooses it, any
            // other star is chosen (the choice is where an assigned leader would go).
            const auto i = static_cast<std::size_t>(state_.scanned);
            const render::Point star = leaders_star_at(view_, i, layout_);
            if (render::Rect{star.x - 2, star.y - 2, 5, 5}.contains(at) && i < view_.has_colony.size() &&
                view_.has_colony[i]) {
                show_system(static_cast<std::int16_t>(i));
                if (state_.chosen == state_.star) {
                    OPENMOO2_LOG_DEBUG("ui", "leaders screen: star {} unchosen", i);
                    state_.chosen = -1;
                } else {
                    OPENMOO2_LOG_DEBUG("ui", "leaders screen: star {} chosen", i);
                    state_.chosen = state_.star;
                    state_.selected = -1;
                }
            }
        }
    } else if (state_.page == 0) {
        if (rect_of(art_->scroll_up, moved(kLeaderScrollUpAt, right)).contains(at)) {
            scroll(-1);
        } else if (rect_of(art_->scroll_down, moved(kLeaderScrollDownAt, right)).contains(at)) {
            scroll(1);
        } else if (const auto* ships = shown_ships(); acts && ships && state_.hover_ship >= 0) {
            const std::int32_t cell = state_.hover_ship - state_.first_row * layout_.columns;
            const render::Point corner = layout_.cell_at(cell);
            const render::Rect field{corner.x, corner.y, kFleetsCellSize, kFleetsCellSize};
            if (cell >= 0 && field.contains(at)) {
                return click_ship((*ships)[static_cast<std::size_t>(state_.hover_ship)].slot);
            }
        }
    }
    return Transition::stay();
}

// A right click on a portrait asks where the leader is: the display moves to its ship's fleet or its star.
Transition LeadersScreen::locate(const sim::LeaderRow& row) {
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: asks where leader {} is (status {})", row.record, row.status);
    const std::string name = leader_rank_name(art_->texts, row, page());
    if (row.status != kAtWork) {
        return warning(text_of(art_->texts, row.status == 0 ? kHInPool : kHNoPlace, {std::string_view{name}}));
    }
    if (state_.page == 1) {
        const bool shown = state_.star == row.place_index;
        show_system(row.place_index);
        state_.chosen = row.place_index;
        return shown ? Transition::stay() : notice(text_of(art_->texts, kHShowStar, {std::string_view{row.place}}));
    }
    for (std::size_t icon = 0; icon < view_.fleets.ships.size(); ++icon) {
        const auto& ships = view_.fleets.ships[icon];
        for (std::size_t k = 0; k < ships.size(); ++k) {
            if (static_cast<std::int16_t>(ships[k].slot) != row.place_index) {
                continue;
            }
            const bool shown = state_.fleet_icon == static_cast<std::int32_t>(icon);
            state_.fleet_icon = static_cast<std::int32_t>(icon);
            if (shown) {
                return Transition::stay();
            }
            state_.first_row = 0;
            scroll(static_cast<std::int32_t>(k) / layout_.columns);
            return notice(text_of(art_->texts, kHShowFleet, {std::string_view{row.place}}));
        }
    }
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: the ship of leader {} is in no fleet shown", row.record);
    return warning(text_of(art_->texts, kHNotLocated, {std::string_view{name}}));
}

// Hot keys.
Transition LeadersScreen::key(const InputEvent& event) {
    if (event.key == Key::escape) {
        return leave();
    }
    if (event.key != Key::character) {
        return Transition::stay();
    }
    const bool acts = host_.assets != nullptr && host_.preview;
    const bool listed = !view_.rows[page()].empty();
    const auto letter =
        event.character >= 'A' && event.character <= 'Z' ? event.character + ('a' - 'A') : event.character;
    if (acts && state_.mode == LeadersMode::hire) {
        if (letter == 'x') {
            state_.mode = LeadersMode::none;
            state_.selected = -1;
        }
        return Transition::stay();
    }
    if (acts && listed && letter == 'p') {
        return press_pool();
    }
    if (acts && listed && letter == 'd') {
        toggle(LeadersMode::dismiss);
        return Transition::stay();
    }
    if (acts && letter == 'h' && view_.offer_waiting[page()]) {
        return press_hire();
    }
    if (state_.mode != LeadersMode::none) {
        return Transition::stay();
    }
    switch (letter) {
        case 's':
            show_page(0);
            break;
        case 'c':
            show_page(1);
            break;
        case ',':
            cycle(-1);
            break;
        case '.':
            cycle(1);
            break;
        case '-':
            scroll(-1);
            break;
        case '+':
            scroll(1);
            break;
        default:
            break;
    }
    return Transition::stay();
}

// All input of the screen.
Transition LeadersScreen::handle(const InputEvent& event) {
    if (std::exchange(state_.drop_selection, false)) {
        state_.selected = -1;
    }
    if (event.type == InputEvent::Type::key_down) {
        return key(event);
    }
    if (hold_bar(event)) {
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_move) {
        track_pointer(event.pos);
        return Transition::stay();
    }
    if (event.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    track_pointer(event.pos);
    if (event.button == MouseButton::left) {
        return click(event.pos);
    }
    if (const auto* ships = shown_ships(); event.button == MouseButton::right && host_.ship_window && ships &&
                                           state_.page == 0 && state_.mode == LeadersMode::none) {
        track_pointer(event.pos);
        if (state_.hover_ship >= 0) {
            const auto k = static_cast<std::size_t>(std::exchange(state_.hover_ship, -1));
            return host_.ship_window((*ships)[k].slot, steps_);
        }
    }
    if (event.button == MouseButton::right && host_.assets != nullptr && state_.mode == LeadersMode::none) {
        const auto& rows = view_.rows[page()];
        for (std::size_t s = 0; s < rows.size(); ++s) {
            if (on_portrait(s, event.pos)) {
                return locate(rows[s]);
            }
        }
    }
    return Transition::stay();
}

}  // namespace openmoo2::ui
