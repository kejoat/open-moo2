// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The clicks and keys of the leaders screen (docs/re/leaders-screen.md "Actions", issue #247).
#include <algorithm>
#include <format>
#include <utility>
#include <vector>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/key_sounds.hpp"
#include "openmoo2/ui/leader_offer_screen.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/pointer.hpp"

namespace openmoo2::ui {
namespace {

// H string numbers of the questions and messages.
constexpr std::size_t kHInPool = 0x111;        // "where is": idle
constexpr std::size_t kHNoPlace = 0x112;       // "where is": unassigned or on offer
constexpr std::size_t kHShowFleet = 0x115;     // "where is": the display moves to the ship's fleet
constexpr std::size_t kHShowStar = 0x116;      // ... to the star
constexpr std::size_t kHInRefit = 0x113;       // ... the ship is being refitted: leader, ship, star
constexpr std::size_t kHNotLocated = 0x114;    // ... the ship is in no fleet shown on the map
constexpr std::size_t kHAssignTravel = 0x118;  // assign: turns, leader, post; Italian names the leader first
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

// The field of POOL or DISMISS, moved with the picture on a larger canvas.
render::Rect pool_field(render::Point at, std::int32_t dx, std::int32_t dy) noexcept {
    return {at.x + dx, at.y + dy, kLeaderPoolField.w, kLeaderPoolField.h};
}

// A text of the data with its numbers and names filled in.
std::string text_of(const LeadersTexts& texts, std::size_t number, std::initializer_list<FormatArg> args) {
    return format_game_text(texts.h_string(number), std::vector<FormatArg>{args});
}

// The fields of panel `s`: the name and skills, and the portrait.
bool on_panel(std::size_t s, render::Point at, const LeadersLayout& layout) {
    return layout.leader_field(s).contains(at) || layout.portrait_field(s).contains(at);
}

// The fleet icon of the small map under the pointer (the first of the list lies on top), -1 none.
std::int32_t fleet_icon_at(const sim::LeadersView& view, const LeadersArt& art, const FleetsMapLayout& map,
                           render::Point at) {
    if (!art.fleets) {
        return -1;
    }
    for (std::size_t i = 0; i < view.fleets.icons.size(); ++i) {
        if (fleets_icon_field(view.fleets, *art.fleets, i, map).contains(at)) {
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
    lay_out_page();
    state_.star = star;
    const auto i = static_cast<std::size_t>(star);
    // Without a colony of the viewer the system is only looked at: nobody is sent there.
    state_.chosen = star >= 0 && i < view_.has_colony.size() && view_.has_colony[i] ? star : std::int16_t{-1};
}

// The page of the last visit; called after `open_at_star`, before the screen is shown for the first time.
void LeadersScreen::keep_page(std::shared_ptr<std::size_t> kept) {
    kept_page_ = std::move(kept);
    if (kept_page_) {
        show_page(std::min<std::size_t>(*kept_page_, 1));
    }
}

// The app's hooks; the shown star gets its system pictures.
void LeadersScreen::set_host(LeadersHost host) {
    host_ = std::move(host);
    follow_extras();
    show_system(state_.star);
}

// ---- the wide canvas (#469)

// Takes over the settings when they have changed (F10 lies over this screen).
void LeadersScreen::follow_extras() {
    const LeadersExtras now = host_.extras ? host_.extras() : LeadersExtras{};
    if (now == extras_) {
        return;
    }
    const bool card = now.card != extras_.card;
    extras_ = now;
    if (card) {
        canvas_changed();
    } else {
        place_names();
    }
}

void LeadersScreen::place_names() {
    labels_ = extras_.names && art_ ? leaders_map_labels(view_, *art_, layout_) : std::vector<LeadersMapLabel>{};
}

// N and K switch the names and the card, where the window has room for them.
bool LeadersScreen::toggle_extra(char letter) {
    follow_extras();
    if (!extras_.keys || !host_.keep_extras) {
        return false;
    }
    LeadersExtras next = extras_;
    if (letter == 'n' && state_.page == 1 && layout_.panel() > 0) {
        next.names = !next.names;
    } else if (letter == 'k' && LeadersLayout::for_canvas(frame_size(), true, 1).card > 0) {
        next.card = !next.card;
    } else {
        return false;
    }
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: names on the map {}, card {}", next.names, next.card);
    host_.keep_extras(next);
    follow_extras();
    return true;
}

void LeadersScreen::scroll_posts(std::int32_t rows) noexcept {
    const auto count = static_cast<std::int32_t>(std::ranges::count(view_.has_colony, true));
    state_.post_bar.visible = std::max(posts_places(layout_, static_cast<std::size_t>(count)).visible, std::int32_t{1});
    state_.post_bar.follow(count, std::clamp(state_.first_post, 0, std::max(0, count - state_.post_bar.visible)));
    state_.post_bar.scroll(rows);
    state_.first_post = state_.post_bar.first;
}

std::int32_t LeadersScreen::post_at(render::Point at) const {
    if (state_.page != 1 || !layout_.posts_box().contains(at)) {
        return -1;
    }
    const std::vector<std::int16_t> posts = leader_posts(view_);
    const PostsPlaces places = posts_places(layout_, posts.size());
    if (!places.rows.contains(at)) {
        return -1;
    }
    const auto row = static_cast<std::size_t>(state_.first_post + (at.y - places.rows.y) / places.pitch);
    return row < posts.size() ? posts[row] : -1;
}

// The star of the map under a point; a name of the wide map stands for its star. The icons of the fleets lie over the
// stars.
std::int32_t LeadersScreen::star_at(render::Point at) const {
    const FleetsMapLayout map = layout_.map();
    if (!map.box.contains(at) || fleet_icon_at(view_, *art_, map, at) >= 0) {
        return -1;
    }
    std::vector<render::Rect> fields;
    fields.reserve(view_.stars.size());
    for (const sim::LeadersStar& star : view_.stars) {
        fields.push_back(small_map_star_field(map, view_.map_scale, star.map.x, star.map.y));
    }
    if (const std::int32_t star = star_field_at(fields, at, original_); star >= 0) {
        return star;
    }
    for (const LeadersMapLabel& label : labels_) {
        if (state_.page == 1 && label.box.contains(at)) {
            return label.star;
        }
    }
    return -1;
}

// Shows this star's system on the colony page.
void LeadersScreen::show_system(std::int16_t star) {
    if (star != state_.star) {
        state_.system_hover = {};  // its numbers belong to the other star
        state_.first_pass = original_;
    }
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
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: step action {} for leader {} refused", static_cast<int>(step.action),
                           step.leader);
        return false;
    }
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: step action {} for leader {}, target {}", static_cast<int>(step.action),
                       step.leader, step.target);
    steps_ = std::move(next);
    view_ = std::move(*view);
    scroll_posts(0);
    place_names();
    return true;
}

// The view again with the steps so far.
void LeadersScreen::refresh() {
    if (!host_.preview) {
        return;
    }
    if (auto view = host_.preview(steps_)) {
        view_ = std::move(*view);
        scroll_posts(0);
        place_names();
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
    if (row.no_place) {  // a game with a mod's numbers, saved before a limit was narrowed (#2117)
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: hire of leader {} refused, no place", row.record);
        const Bilingual text{"All places are taken. Dismiss a leader of this kind first.",
                             "Alle Plätze sind besetzt. Entlasse zuerst einen Anführer dieser Art."};
        follow_extras();
        return notice(render::utf8_to_font_text(std::string{text.in(extras_.language)}));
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
    auto box = std::make_unique<LeaderOfferScreen>(*art, row, page(), LeaderOfferMode::leaders_screen, view_.treasury,
                                                   std::string{}, std::move(answer));
    box->set_skill_help(host_.skill_help);
    follow_extras();
    if (extras_.gifts) {
        box->set_brings(gift_words(art_->texts, row.gifts, extras_.language));
    }
    if (host_.note_box) {
        (void)run({.action = sim::LeaderAction::ask, .leader = row.record});  // last: `row` belongs to the old view
    }
    return Transition::push(std::move(box));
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

// The pages share new rows of a tall canvas in different ways: their scroll bars have different lengths.
void LeadersScreen::lay_out_page() {
    layout_.page = page();
    ScrollBar& bar = page() == 0 ? state_.bar : state_.post_bar;
    const std::int32_t track = kLeaderScrollBar.h + layout_.upper();
    const std::int32_t visible = page() == 0 ? layout_.grid_rows() : bar.visible;
    if (track != bar.track || visible != bar.visible) {
        bar.previous = -1;  // another length: the bar stands anew where its list is (#1920)
        bar.track = track;
        bar.visible = visible;
    }
    if (layout_.down() > 0) {
        place_names();  // the map stands at another place
    }
}

// 0 = ship officers, 1 = colony leaders.
void LeadersScreen::show_page(std::size_t page) {
    if (state_.page == page) {
        return;
    }
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: page {} shown", page);
    state_.page = page;
    if (kept_page_) {
        *kept_page_ = page;
    }
    lay_out_page();
    state_.selected = -1;
    state_.selected_ship = -1;
    state_.hover_ship = -1;
    state_.hover = -1;
    state_.scanned = -1;
    state_.scanned_icon = -1;
    if (page == 0) {
        state_.fleet_icon = view_.fleets.first_own_icon();
        state_.first_row = 0;
        state_.bar_dead = false;
    } else {
        const auto star = static_cast<std::size_t>(state_.star);  // only looked at without an own colony (open_at_star)
        state_.chosen = star < view_.has_colony.size() && view_.has_colony[star] ? state_.star : std::int16_t{-1};
        state_.first_pass = original_;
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
        const std::int32_t row = state_.first_row;
        state_.fleet_icon = icon;
        state_.first_row = 0;
        state_.bar_dead = false;
        state_.hover_ship = -1;
        state_.selected_ship = -1;
        if (!fix_scroll_bar_) {  // the original keeps the first row of the fleet before (0x9562B)
            const auto* ships = shown_ships();
            ScrollBar now = state_.bar;
            now.total = layout_.rows_of(ships ? ships->size() : 0);
            state_.bar.misplace(now.total, row, now.height());
            state_.first_row = state_.bar.first;
        }
    }
}

// Scrolls the ship grid.
void LeadersScreen::scroll(std::int32_t rows) noexcept {
    if (state_.bar_dead) {
        return;
    }
    const auto* ships = shown_ships();
    const std::int32_t count = layout_.rows_of(ships ? ships->size() : 0);
    state_.bar.follow(count, std::clamp(state_.first_row, 0, std::max(0, count - layout_.grid_rows())));
    state_.bar.scroll(rows);
    state_.first_row = state_.bar.first;
}

PressUse LeadersScreen::press_use(render::Point at, MouseButton button) const {
    render::Rect bar = kLeaderBarField;
    bar.x += layout_.right();
    bar.h += layout_.upper();
    const bool on_bar = button == MouseButton::left && bar.contains(at);
    return on_bar ? PressUse::follows : PressUse::waits;
}

// Dragging the bar of the ship grid or of the posts; true when the event was taken.
bool LeadersScreen::hold_bar(const InputEvent& event) {
    render::Rect field = kLeaderBarField;
    field.h += layout_.upper();
    if (state_.page == 1) {
        const std::vector<std::int16_t> posts = leader_posts(view_);
        const bool on_posts = bar_hold_.takes(event, field, layout_.right());
        if (state_.mode != LeadersMode::none || !posts_places(layout_, posts.size()).bar) {
            return false;
        }
        if (!on_posts) {
            return bar_hold_.held() && event.type == InputEvent::Type::mouse_move;
        }
        scroll_posts(0);
        state_.post_bar.hold(event.pos.y - kLeaderBarField.y);
        state_.first_post = state_.post_bar.first;
        return true;
    }
    const auto* ships = shown_ships();
    const std::int32_t count = layout_.rows_of(ships ? ships->size() : 0);
    const bool on_bar = bar_hold_.takes(event, field, layout_.right());
    if (state_.page != 0 || state_.mode != LeadersMode::none || count <= layout_.grid_rows() || state_.bar_dead) {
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
    layout_ = LeadersLayout::for_canvas(frame_size(), extras_.card, page());
    lay_out_page();
    wide_backgrounds_ = {};
    state_.first_row = top_ship / layout_.columns;
    scroll(0);
    scroll_posts(0);
    place_names();
}

// What the pointer scans: a panel, the system display or a ship, and a star marker.
void LeadersScreen::track_pointer(render::Point at) {
    // The panel fields exist for the listed leaders only; the pointer on one scans it.
    state_.hover = -1;
    for (std::size_t s = 0; s < view_.rows[page()].size(); ++s) {
        if (on_panel(s, at, layout_)) {
            state_.hover = static_cast<std::int32_t>(s);
            state_.last_leader = view_.rows[page()][s].record;
        }
    }
    // The planets, fleet icons and gates of the system display (the pointer on them shows brackets and boxes). What was
    // scanned last stays when the pointer leaves it, until something else of the display is scanned.
    if (state_.page == 1) {
        if (const auto found = art_->systems.find(static_cast<std::uint16_t>(state_.star));
            found != art_->systems.end()) {
            const PopupHover on = popup_hover_at(*found->second, kLeadersSystemOrigin,
                                                 {at.x - layout_.system(), at.y - layout_.system_down()},
                                                 state_.system_hover, original_ ? kLeadersBeltShift : render::Point{});
            if (on.planet || on.ship || on.gate) {
                state_.system_hover = on;
            }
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
    // The pointer on a star of the map or on its row in the list of posts scans it; the scan stays.
    for (const std::int32_t star : {star_at(at), post_at(at)}) {
        if (star >= 0) {
            state_.scanned = star;
            state_.scanned_icon = -1;
            state_.hover_ship = -1;
        }
    }
    // A fleet of the map: the line under it tells its ships, on both pages.
    if (const std::int32_t icon = art_ ? fleet_icon_at(view_, *art_, layout_.map(), at) : -1; icon >= 0) {
        state_.scanned_icon = icon;
        state_.scanned = -1;
        state_.hover_ship = -1;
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
    const std::int32_t right = layout_.right();
    std::vector<HeldButton> out;
    const std::int32_t down_rows = layout_.down();
    const std::int32_t upper = layout_.upper();
    const auto add = [&](Picture picture, render::Point at, std::int32_t dx, std::int32_t dy) {
        out.push_back(held_button(art_->pressed.at(picture), {at.x + dx, at.y + dy}));
    };
    add(back, kLeaderReturnAt, layout_.extra(), down_rows);
    // The arrows look pressed in every mode, although they do nothing while one is on (verified 2026-12-23).
    add(prev, kLeaderPrevAt, left, upper);
    add(next, kLeaderNextAt, right, upper);
    const bool acts = host_.assets != nullptr && host_.preview;
    if (state_.mode == LeadersMode::hire) {
        if (acts) {
            add(cancel, kLeaderCancelAt, left, down_rows);
        }
        return out;
    }
    if (acts && !view_.rows[page()].empty()) {
        // POOL and DISMISS never look pressed (fields without a picture in the original, verified 2026-12-23).
        out.push_back({.field = pool_field(kLeaderPoolAt, left, down_rows)});
        out.push_back({.field = pool_field(kLeaderDismissAt, left, down_rows)});
        if (view_.offer_waiting[page()]) {
            add(hire_offer, kLeaderHireAt, left, down_rows);
        }
    }
    // A leader's panel and the small map count where the button is let go, as the fields of the original.
    for (std::size_t s = 0; acts && s < view_.rows[page()].size(); ++s) {
        out.push_back({.field = layout_.leader_field(s)});
        out.push_back({.field = layout_.portrait_field(s)});
    }
    if (state_.mode != LeadersMode::none) {
        return out;
    }
    out.push_back({.field = layout_.map().box});
    out.push_back({.field = shifted(kLeaderShipTabField, left)});  // the tabs have no pressed look
    out.push_back({.field = kLeaderColonyTabField});
    const PostsPlaces posts =
        posts_places(layout_, static_cast<std::size_t>(std::ranges::count(view_.has_colony, true)));
    if (state_.page == 1 && posts.visible > 0) {
        out.push_back({.field = posts.rows});
    }
    if (state_.page == 0 || posts.bar) {
        add(up, kLeaderScrollUpAt, right, 0);
        add(down, kLeaderScrollDownAt, right, upper);
    }
    return out;
}

// The fields that come and go: POOL and DISMISS with a leader on the page, HIRE with an offer, CANCEL while hiring, the
// arrows of the lists. The tabs and the arrows between the systems stay in every mode, also where they do nothing.
ClickSound LeadersScreen::key_sound(const InputEvent& event) const {
    const bool hires = state_.mode == LeadersMode::hire;
    bool there = true;
    switch (field_key(event)) {
        case 'p':
        case 'd':
            there = !hires && !view_.rows[page()].empty();
            break;
        case 'h':
            there = !hires && view_.offer_waiting[page()];
            break;
        case 'x':
            there = hires;
            break;
        case '+':
        case '-': {
            const std::vector<HeldButton> held = held_buttons();
            const render::Point up{kLeaderScrollUpAt.x + layout_.right(), kLeaderScrollUpAt.y};
            there = std::ranges::any_of(held, [up](const HeldButton& b) { return b.field.contains(up); });
            break;
        }
        default:
            break;
    }
    return there ? Screen::key_sound(event) : ClickSound::none;
}

// The sounds of the original's fields (docs/re/game-audio.md "The fields of the main screens and their sounds", #1422):
// the buttons with a pressed picture are buttons, POOL, DISMISS, the tabs, the leaders, planets, ships and stars
// fields.
ClickSound LeadersScreen::click_sound(render::Point at) const {
    const render::Rect map = layout_.map().box;
    for (const HeldButton& b : held_buttons()) {
        if (b.field != map && b.field.contains(at)) {
            return b.picture != nullptr ? ClickSound::button : ClickSound::field;
        }
    }
    // The tabs are fields in every mode, also where they do nothing.
    bool field = star_at(at) >= 0 || (art_ && fleet_icon_at(view_, *art_, layout_.map(), at) >= 0) ||
                 shifted(kLeaderShipTabField, layout_.rows_growth).contains(at) || kLeaderColonyTabField.contains(at);
    if (state_.page == 1) {
        if (const auto found = art_->systems.find(static_cast<std::uint16_t>(state_.star));
            found != art_->systems.end()) {
            const PopupHover on = popup_hover_at(*found->second, kLeadersSystemOrigin,
                                                 {at.x - layout_.system(), at.y - layout_.system_down()}, {},
                                                 original_ ? kLeadersBeltShift : render::Point{});
            field = field || on.ship || popup_planet_has_field(*found->second, on);
        }
    } else if (const auto* ships = shown_ships()) {
        for (std::int32_t cell = 0; cell < layout_.ships(); ++cell) {
            const auto k = static_cast<std::size_t>(state_.first_row * layout_.columns + cell);
            const render::Point corner = layout_.cell_at(cell);
            field = field || (k < ships->size() &&
                              render::Rect{corner.x, corner.y, kFleetsCellSize, kFleetsCellSize}.contains(at));
        }
    }
    return field ? ClickSound::field : ClickSound::none;
}

MarkFields LeadersScreen::mark_fields() const {
    // MarkFields::names: a leader's record, a ship's slot, a star, each with a range of its own.
    constexpr std::int64_t kShips = std::int64_t{1} << 32;
    constexpr std::int64_t kStars = std::int64_t{2} << 32;
    MarkFields out;
    const auto& rows = view_.rows[page()];
    const bool acts = host_.assets != nullptr && host_.preview;
    const bool free = state_.mode == LeadersMode::none;
    for (std::size_t s = 0; acts && s < rows.size(); ++s) {
        const render::Rect text = layout_.leader_field(s);
        out.add(text, rows[s].record);
        constexpr std::int32_t kPortraitLeft = 13, kRail = 4;  // the portrait belongs to the line
        out.lit_rows.push_back({kPortraitLeft, text.y + kRail, text.x + text.w - kPortraitLeft, text.h - kRail});
    }
    const std::vector<std::int16_t> posts = leader_posts(view_);
    const PostsPlaces list = posts_places(layout_, posts.size());
    if (const auto* ships = shown_ships(); free && state_.page == 0 && ships != nullptr) {
        const auto first = static_cast<std::size_t>(state_.first_row * layout_.columns);
        for (std::int32_t cell = 0; cell < layout_.ships() && first + static_cast<std::size_t>(cell) < ships->size();
             ++cell) {
            const render::Point o = layout_.cell_at(cell);
            out.add({o.x, o.y, kFleetsCellSize, kFleetsCellSize},
                    kShips + (*ships)[first + static_cast<std::size_t>(cell)].slot);
        }
        const render::Point top = layout_.cell_at(0);
        const render::Point end = layout_.cell_at(layout_.ships() - 1);
        out.list = render::Rect{top.x, top.y, end.x - top.x + kFleetsCellSize, end.y - top.y + kFleetsCellSize};
        out.lines = layout_.grid_rows();
    } else if (free && state_.page == 1 && list.visible > 0) {
        for (std::int32_t r = 0; r < list.visible; ++r) {
            if (const auto at = static_cast<std::size_t>(state_.first_post + r); at < posts.size()) {
                out.add(list.row(r), kStars + posts[at]);
                const render::Rect line = list.row(r);           // the box begins a column further left
                const std::int32_t up = list.two_lines ? 0 : 2;  // one row of letters stands high in its field
                out.lit_rows.push_back({line.x - 1, line.y - up, line.w + 1, line.h});
            }
        }
        out.list = list.rows;
        out.lines = list.visible;
    } else if (free && state_.page == 1) {  // the original's size: the own colonies are chosen on the map
        for (const std::int16_t star : posts) {
            const sim::PlanetsMapStar& map = view_.stars[static_cast<std::size_t>(star)].map;
            const render::Rect field = small_map_star_field(layout_.map(), view_.map_scale, map.x, map.y);
            if (star_at({field.x + field.w / 2, field.y + field.h / 2}) == star) {
                out.add(field, kStars + star);
            }
        }
    }
    // The buttons that do something now; the lists and the map have their places above, the arrows of a list are
    // not needed.
    const auto moved = [](render::Point p, std::int32_t dx, std::int32_t dy) {
        return render::Point{p.x + dx, p.y + dy};
    };
    const std::int32_t right = layout_.right();
    const std::int32_t upper = layout_.upper();
    const std::vector<render::Rect> left_out{layout_.map().box, list.rows,
                                             rect_of(art_->scroll_up, moved(kLeaderScrollUpAt, right, 0)),
                                             rect_of(art_->scroll_down, moved(kLeaderScrollDownAt, right, upper))};
    const std::vector<render::Rect> cycles{rect_of(art_->prev, moved(kLeaderPrevAt, layout_.rows_growth, upper)),
                                           rect_of(art_->next, moved(kLeaderNextAt, right, upper))};
    const auto same_place = [](const render::Rect& r) {
        return [&r](const render::Rect& o) { return o.x == r.x && o.y == r.y; };
    };
    for (const HeldButton& held : held_buttons()) {
        const render::Rect& r = held.field;
        bool leader = false;
        for (std::size_t s = 0; s < rows.size(); ++s) {
            leader = leader || r == layout_.leader_field(s) || r == layout_.portrait_field(s);
        }
        if (!leader && std::ranges::none_of(left_out, same_place(r)) &&
            (free || std::ranges::none_of(cycles, same_place(r)))) {
            out.add_button(r);
            if (std::ranges::any_of(cycles, same_place(r))) {
                out.steps.push_back(r);  // from ship to ship
            }
        }
    }
    // Last in the order of Tab: the skill lines, for their help by keys (#1872).
    for (std::size_t r = 0; host_.skill_help.open && free && r < rows.size(); ++r) {
        for (const render::Rect& line : skill_rects(r)) {
            out.add_button(line);
            // Only the line lights up, not its whole panel: which skill is meant must be seen.
            out.parts.push_back({.place = out.places.size() - 1, .area = line});
        }
    }
    return out;
}

std::int32_t LeadersScreen::scroll_list(std::int32_t lines) {
    std::int32_t& first = state_.page == 0 ? state_.first_row : state_.first_post;
    const std::int32_t before = first;
    if (state_.page == 0) {
        scroll(lines);
    } else {
        scroll_posts(lines);
    }
    return first - before;
}

// A right click asks for a leader at his portrait; a marked skill line explains itself (#1872).
render::Point LeadersScreen::explained_at(render::Point at) const {
    for (std::size_t s = 0; s < view_.rows[page()].size(); ++s) {
        const std::vector<render::Rect> lines = host_.skill_help.open ? skill_rects(s) : std::vector<render::Rect>{};
        if (std::ranges::any_of(lines, [at](const render::Rect& r) { return r.contains(at); })) {
            return at;
        }
        if (layout_.leader_field(s).contains(at)) {
            const render::Rect r = layout_.portrait_field(s);
            return {r.x + r.w / 2, r.y + r.h / 2};
        }
    }
    return at;
}

// A click on a star or its row in the list of posts: only one with a colony of the viewer counts.
void LeadersScreen::choose_star(std::size_t star) {
    if (star >= view_.has_colony.size() || !view_.has_colony[star]) {
        return;
    }
    show_system(static_cast<std::int16_t>(star));
    if (state_.chosen == state_.star) {
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: star {} unchosen", star);
        state_.chosen = -1;
    } else {
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: star {} chosen", star);
        state_.chosen = state_.star;
        state_.selected = -1;
    }
}

// A left click: RETURN, the buttons, a panel, then tabs, arrows, map and ships.
Transition LeadersScreen::click(render::Point at) {
    const std::int32_t left = layout_.rows_growth;
    const std::int32_t right = layout_.right();
    const std::int32_t upper = layout_.upper();
    const auto moved = [](render::Point p, std::int32_t dx, std::int32_t dy) {
        return render::Point{p.x + dx, p.y + dy};
    };
    // The buttons at the bottom.
    const auto low = [&](render::Point p, std::int32_t dx) { return moved(p, dx, layout_.down()); };
    if (rect_of(art_->return_button, low(kLeaderReturnAt, layout_.extra())).contains(at)) {
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: RETURN");
        return leave();
    }
    const auto& rows = view_.rows[page()];
    const bool acts = host_.assets != nullptr && host_.preview;
    if (acts && state_.mode == LeadersMode::hire && rect_of(art_->cancel, low(kLeaderCancelAt, left)).contains(at)) {
        state_.mode = LeadersMode::none;
        state_.selected = -1;
        state_.selected_ship = -1;
        return Transition::stay();
    }
    if (acts && state_.mode != LeadersMode::hire && !rows.empty()) {
        if (pool_field(kLeaderPoolAt, left, layout_.down()).contains(at)) {
            return press_pool();
        }
        if (pool_field(kLeaderDismissAt, left, layout_.down()).contains(at)) {
            toggle(LeadersMode::dismiss);
            return Transition::stay();
        }
        if (view_.offer_waiting[page()] && rect_of(art_->dull_hire, low(kLeaderHireAt, left)).contains(at)) {
            return press_hire();
        }
    }
    for (std::size_t s = 0; acts && s < rows.size(); ++s) {
        if (on_panel(s, at, layout_)) {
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
    } else if (rect_of(art_->prev, moved(kLeaderPrevAt, left, upper)).contains(at)) {
        cycle(-1);
    } else if (rect_of(art_->next, moved(kLeaderNextAt, right, upper)).contains(at)) {
        cycle(1);
    } else if (layout_.map().box.contains(at)) {
        if (const std::int32_t icon = fleet_icon_at(view_, *art_, layout_.map(), at); icon >= 0) {
            if (state_.page != 0) {
                return Transition::stay();  // the colony page only names the fleet
            }
            OPENMOO2_LOG_DEBUG("ui", "leaders screen: fleet icon {} chosen on the small map", icon);
            state_.fleet_icon = icon;
            state_.first_row = 0;
            state_.bar_dead = !fix_scroll_bar_;  // the original empties the bar's record
            state_.hover_ship = -1;
            state_.selected_ship = -1;
        } else if (state_.scanned >= 0 && state_.page == 1) {
            // A star with a colony of the viewer: its system is shown; a click on the chosen star un-chooses it, any
            // other star is chosen (the choice is where an assigned leader would go).
            if (const std::int32_t star = star_at(at); star >= 0) {
                choose_star(static_cast<std::size_t>(star));
            }
        }
    } else if (const std::int32_t post = post_at(at); post >= 0) {
        choose_star(static_cast<std::size_t>(post));
    } else if (state_.page == 1) {
        const bool bar =
            posts_places(layout_, static_cast<std::size_t>(std::ranges::count(view_.has_colony, true))).bar;
        if (bar && rect_of(art_->scroll_up, moved(kLeaderScrollUpAt, right, 0)).contains(at)) {
            scroll_posts(-1);
        } else if (bar && rect_of(art_->scroll_down, moved(kLeaderScrollDownAt, right, upper)).contains(at)) {
            scroll_posts(1);
        }
    } else if (state_.page == 0) {
        if (rect_of(art_->scroll_up, moved(kLeaderScrollUpAt, right, 0)).contains(at)) {
            scroll(-1);
        } else if (rect_of(art_->scroll_down, moved(kLeaderScrollDownAt, right, upper)).contains(at)) {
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
        const std::int16_t before = state_.star;
        const bool shown = before == row.place_index;
        show_system(row.place_index);
        state_.fleets_of = original_ && !shown ? before : std::int16_t{-1};
        state_.chosen = row.place_index;
        return shown ? Transition::stay() : notice(text_of(art_->texts, kHShowStar, {std::string_view{row.place}}));
    }
    if (!row.refit_at.empty()) {  // such a ship belongs to no fleet of the map
        return warning(text_of(art_->texts, kHInRefit,
                               {std::string_view{name}, std::string_view{row.place}, std::string_view{row.refit_at}}));
    }
    for (std::size_t icon = 0; icon < view_.fleets.ships.size(); ++icon) {
        const auto& ships = view_.fleets.ships[icon];
        for (std::size_t k = 0; k < ships.size(); ++k) {
            if (static_cast<std::int16_t>(ships[k].slot) != row.place_index) {
                continue;
            }
            const bool shown = state_.fleet_icon == static_cast<std::int32_t>(icon);
            state_.grid_of = original_ && !shown ? state_.fleet_icon : -1;
            state_.grid_first_row = state_.first_row;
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
        case '+':
            if (state_.page == 0) {
                scroll(letter == '+' ? 1 : -1);
            } else {
                scroll_posts(letter == '+' ? 1 : -1);
            }
            break;
        default:
            (void)toggle_extra(static_cast<char>(letter));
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
    if (event.type == InputEvent::Type::mouse_wheel) {
        if (state_.mode == LeadersMode::none && state_.page == 0) {
            scroll(-event.wheel);
        } else if (state_.mode == LeadersMode::none) {
            scroll_posts(-event.wheel);
        }
        track_pointer(event.pos);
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
        for (std::size_t s = 0; host_.skill_help.open && s < rows.size(); ++s) {
            const std::vector<render::Rect> lines = skill_rects(s);
            if (std::ranges::any_of(lines, [&](const render::Rect& r) { return r.contains(event.pos); })) {
                end_scan();
                return explain_skill(host_.skill_help, lines, event.pos, art_->rules, art_->texts, rows[s], page());
            }
        }
        for (std::size_t s = 0; s < rows.size(); ++s) {
            if (layout_.portrait_field(s).contains(event.pos)) {
                return locate(rows[s]);
            }
        }
    }
    return Transition::stay();
}

}  // namespace openmoo2::ui
