// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The guide of a campaign (campaign_guide.hpp): which step it is, what it marks, what reacts, and doing a step.
#include "openmoo2/app/campaign_guide.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "campaign_boxes.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::app {
namespace {

using campaign::GuideEnd;
using campaign::GuideMark;

constexpr int kClickEvery = 24;      // screen ticks between two clicks of a step the guide does: they can be followed
constexpr int kMostClicks = 80;      // of one step; then the player goes on alone
constexpr int kCampaignShip = 0x1E;  // of a battle's ship record: its slot in the game

// Screens the player opens on the way to something: when a step does not speak of one, its way back is marked.
constexpr std::array<std::string_view, 7> kWays{"star-system-popup", "fleet-panel", "colonies-list", "colony", "build",
                                                "planets-list",      "races"};
// The screens of a new game stand in a frame of pipes.
constexpr std::array<std::string_view, 5> kPipes{"new-game-options", "rules", "race-select", "ruler-name",
                                                 "banner-select"};
// Windows that only tell something: a step the guide does goes on over them.
constexpr std::array<std::string_view, 16> kNotes{
    "titled-box",     "notice-box",      "report",        "turn-summary", "combat-report", "bombing-report",
    "arrival-report", "battle-attacked", "ground-combat", "landing",      "news",          "portrait-box",
    "room-audience",  "room-news",       "room-invaders", "room-council"};

// What stands on the way back of a screen (#1808): painted, the same English word in the data of every language.
constexpr std::string_view back_label(std::string_view screen) {
    if (screen == "star-system-popup" || screen == "fleet-panel") {
        return "CLOSE";
    }
    return screen == "build" ? "CANCEL" : "RETURN";
}

template <class List>
bool among(const List& list, std::string_view name) {
    return std::ranges::find(list, name) != list.end();
}

ui::GuidePart part_of(GuideMark mark) {
    using P = ui::GuidePart;
    switch (mark) {
        case GuideMark::none:
            break;
        case GuideMark::button:
            return P::button;
        case GuideMark::star:
            return P::star;
        case GuideMark::fleet:
            return P::fleet;
        case GuideMark::ships:
            return P::ships;
        case GuideMark::line:
            return P::line;
        case GuideMark::planet:
            return P::planet;
        case GuideMark::empire:
            return P::empire;
        case GuideMark::colonist:
            return P::colonist;
        case GuideMark::job:
            return P::job;
        case GuideMark::ship:
            return P::ship;
        case GuideMark::near_ship:
            return P::near_ship;
        case GuideMark::current:
            return P::current;
        case GuideMark::radar:
            return P::radar;
        case GuideMark::anywhere:
            return P::anywhere;
    }
    return P::none;
}

// Both lists have the same buttons in the same order.
ui::GuideButton button_of(campaign::GuideButton button) {
    static_assert(static_cast<int>(campaign::GuideButton::bombard) == static_cast<int>(ui::GuideButton::bombard));
    static_assert(static_cast<int>(campaign::GuideButton::leave) == static_cast<int>(ui::GuideButton::leave));
    return static_cast<ui::GuideButton>(button);
}

}  // namespace

CampaignGuide::CampaignGuide(Session& session, ui::ScreenStack& stack, const ComfortSettings& settings, Act act,
                             int play_every, int play_choice)
    : session_(session),
      stack_(stack),
      settings_(settings),
      act_(std::move(act)),
      play_every_(play_every),
      play_choice_(play_choice) {}

// ---- where the player is ----

// Takes the guide of the campaign that is played, or being started; another map or attempt begins at its first step.
void CampaignGuide::follow_campaign() {
    if (session_.campaign_start && !stack_.empty() && !stack_.fading() && stack_.top()->name() == "main-menu") {
        session_.campaign_start.reset();  // CANCEL on the screens of the new game
    }
    const std::shared_ptr<const campaign::Package>* package = nullptr;
    const campaign::Run* run = nullptr;
    if (session_.campaign) {
        package = &session_.campaign->package;
        run = &session_.campaign->run;
    } else if (session_.campaign_start) {
        package = &session_.campaign_start->package;
        run = &session_.campaign_start->run;
    }
    const campaign::Station* station = run != nullptr ? (*package)->campaign.station(run->station) : nullptr;
    const campaign::Map* map =
        station != nullptr && station->kind == campaign::StationKind::map ? &station->map : nullptr;
    if (map != nullptr && map == map_ && run->attempts == attempt_) {
        return;
    }
    if (map == nullptr && map_ == nullptr) {
        return;
    }
    package_ = package != nullptr ? *package : nullptr;
    map_ = map;
    guide_ = map != nullptr && !map->guide.empty() ? &map->guide : nullptr;
    level_ = run != nullptr ? run->level : campaign::Level::easy;
    attempt_ = run != nullptr ? run->attempts : 0;
    ended_ = false;
    tell_goals_ = false;
    index_ = 0;
    page_ = 0;
    part_ = 0;
    parts_ = 1;
    split_of_.clear();
    pieces_.clear();  // else an empty page would show those of the step before
    read_ = seen_ = chosen_ = doing_ = pressed_ = blocked_ = gave_up_ = false;
    map_look_ = Look::waits;
    on_map_ = 0;
    started_.reset();
    shown_for_ = clicks_ = 0;
    layer_.hide();
    if (session_.campaign && session_.campaign->guide_step > 0 && guide_ != nullptr) {
        index_ = static_cast<std::size_t>(session_.campaign->guide_step);  // a loaded game goes on where it was
        ended_ = index_ >= guide_->steps.size();
    }
    if (guide_ != nullptr) {
        OPENMOO2_LOG_INFO("app", "guide: {} steps, begins at {}", guide_->steps.size(), index_ + 1);
    }
}

const campaign::GuideStep* CampaignGuide::current() const noexcept {
    return running() && index_ < guide_->steps.size() ? &guide_->steps[index_] : nullptr;
}

bool CampaignGuide::last_page() const noexcept {
    const campaign::GuideStep* step = current();
    // The guide's own clicks go on whatever piece of a long page is shown.
    return step == nullptr || (page_ + 1 >= step->pages.size() && (doing_ || part_ + 1 >= parts_));
}

bool CampaignGuide::only_reads() const noexcept {
    const campaign::GuideStep* step = current();
    return step != nullptr && step->end == GuideEnd::read;
}

const sim::TurnState* CampaignGuide::game() {
    if (!session_.in_game || !session_.save) {
        return nullptr;
    }
    if (state_of_ != session_.save) {
        state_of_ = session_.save;
        state_.reset();
        if (auto state = save::to_turn_state(*session_.save, session_.save_name)) {
            state_ = std::make_unique<sim::TurnState>(std::move(*state));
        } else {
            OPENMOO2_LOG_WARN("app", "guide: the game cannot be read: {}", state.error().message);
        }
    }
    return state_.get();
}

int CampaignGuide::star_of(const std::string& place) const {
    return map_ != nullptr && !place.empty() ? campaign::place_star(*map_, place) : -1;
}

int CampaignGuide::planet_of(const std::string& place, int orbit) {
    constexpr int kOrbits = 0x4A;
    const int star = star_of(place);
    const sim::TurnState* state = game();
    return state != nullptr && star >= 0 && star < state->num_stars && orbit >= 0
               ? static_cast<int>(state->stars.i16(star, kOrbits + 2 * orbit))
               : -1;
}

// The slots of the ships of a group that are left.
std::vector<std::uint16_t> CampaignGuide::ships_of(const std::string& group) {
    std::vector<std::uint16_t> out;
    const sim::TurnState* state = game();
    if (state == nullptr || map_ == nullptr || group.empty()) {
        return out;
    }
    const std::vector<std::string> groups = campaign::ship_groups(*map_);
    const auto index = static_cast<int>(std::ranges::find(groups, group) - groups.begin());
    const int marked = std::min(static_cast<int>(state->ships.marks().size()), state->ships.count());
    for (int s = 0; s < marked; ++s) {
        if (sim::ship_group(state->ships, s) == index) {
            out.push_back(static_cast<std::uint16_t>(s));
        }
    }
    return out;
}

// ---- when a step is over ----

// No ship of the group is left; in a battle the records of the battle say so.
bool CampaignGuide::beaten(const std::string& group) {
    const std::vector<std::uint16_t> ships = ships_of(group);
    const auto* battle = dynamic_cast<const ui::TacticalScreen*>(stack_.top());
    if (battle == nullptr || battle->run() == nullptr) {
        const auto groups = campaign::ship_groups(*map_);
        const auto index = static_cast<std::size_t>(std::ranges::find(groups, group) - groups.begin());
        return ships.empty() && session_.campaign && index < session_.campaign->state.groups.size() &&
               session_.campaign->state.groups[index] > 0;
    }
    const sim::CombatState& combat = battle->run()->state.combat;
    for (int i = 1; i < combat.count; ++i) {
        const int slot = combat.ships.i16(i, kCampaignShip);
        if (combat.ships.u8(i, sim::sf::removed) == 0 &&
            std::ranges::any_of(ships, [slot](std::uint16_t s) { return static_cast<int>(s) == slot; })) {
            return false;
        }
    }
    return !battle->animating();
}

// The ship whose turn it was when the step began stands on another cell.
bool CampaignGuide::moved() {
    const auto* battle = dynamic_cast<const ui::TacticalScreen*>(stack_.top());
    if (battle == nullptr || battle->run() == nullptr || !battle->waiting()) {
        return false;
    }
    const sim::TacticalState& s = battle->run()->state;
    const std::array<int, 3> now{s.current, s.combat.ships.u8(s.current, sim::sf::grid_x),
                                 s.combat.ships.u8(s.current, sim::sf::grid_y)};
    if (!started_) {
        started_ = now;
    }
    return now != *started_;
}

// A step of the screens before a map does not wait for them when the map began without them: a second attempt, a loaded
// game (#1085). The question for the name of the home star comes with the map or not at all.
bool CampaignGuide::passed_by(const campaign::GuideStep& step) const {
    constexpr std::string_view kStarName = "home-star-prompt";
    constexpr int kComesWithMap = 60;
    if (!session_.campaign || step.way.empty()) {
        return false;
    }
    bool name = false;
    for (const campaign::GuidePlace& place : step.way) {
        if (place.screen == kStarName) {
            name = true;
        } else if (!among(kPipes, place.screen)) {
            return false;
        }
    }
    return !name || map_alone_ >= kComesWithMap;
}

bool CampaignGuide::done(const campaign::GuideStep& step) {
    if (passed_by(step)) {
        return true;
    }
    const std::string_view screen = stack_.top()->name();
    const auto open = [this](std::string_view name) { return stack_.holds(name); };
    // A step of a battle ends with it, however it was fought.
    constexpr std::string_view kBattle = "tactical";
    if (!open(kBattle) && !step.way.empty() &&
        std::ranges::all_of(step.way, [&](const campaign::GuidePlace& p) { return p.screen == kBattle; })) {
        return true;
    }
    switch (step.end) {
        case GuideEnd::read:
            return read_;
        case GuideEnd::screen:
            return screen == step.screen;
        case GuideEnd::chosen:
            return chosen_;
        case GuideEnd::left:
            seen_ = seen_ || screen == step.screen || (!step.instead.empty() && screen == step.instead);
            return seen_ && !open(step.screen) &&
                   (step.instead.empty() || !open(step.instead));  // a question over it does not close it
        case GuideEnd::beaten:
            return beaten(step.group);
        case GuideEnd::moved:
            return moved();
        default:
            break;
    }
    const sim::TurnState* state = game();
    if (state == nullptr || !session_.campaign || !session_.rules) {
        return false;
    }
    switch (step.end) {
        case GuideEnd::condition:
            return !step.when.empty() &&
                   sim::holds(*state, session_.campaign->mission, session_.campaign->state,
                              campaign::resolve_condition(package_->campaign, *map_, level_, step.when.front()));
        case GuideEnd::sent: {
            // The star, + 500 under way to it, + 1000 with an order that begins at the end of the turn.
            constexpr int kShipStar = 0x65, kUnderWay = 500;
            const std::vector<std::uint16_t> ships = ships_of(step.group);
            const int star = star_of(step.place);
            return !ships.empty() && std::ranges::all_of(ships, [&](std::uint16_t s) {
                const int at = state->ships.u16(s, kShipStar);
                return at % kUnderWay == star;
            });
        }
        case GuideEnd::war_declared: {
            constexpr int kFirstWar = 4;
            const int other = campaign::empire_number(*map_, step.who);
            return state->players.u8_of(session_.viewer, sim::dip::kPending, other) == 0 ||
                   state->players.u8_of(session_.viewer, sim::dip::kTreaty, other) >= kFirstWar;
        }
        case GuideEnd::researching: {
            constexpr int kTargetApp = 0x322;
            return state->players.u8(session_.viewer, kTargetApp) == step.number;
        }
        case GuideEnd::building:
        case GuideEnd::works: {
            const auto list =
                save::to_colonies_list_view(*session_.save, session_.viewer, play_rules(session_)->economy,
                                            session_.save_name, session_view_options(session_));
            const int star = star_of(step.place);
            return list && std::ranges::any_of(list->rows, [&](const sim::ColoniesListRow& row) {
                       if (static_cast<int>(row.star) != star) {
                           return false;
                       }
                       return step.end == GuideEnd::building
                                  ? static_cast<int>(row.item) == step.number
                                  : std::ranges::count_if(row.view.pops, [&](const sim::PopSight& p) {
                                        return p.employed && static_cast<int>(p.job) == step.job;
                                    }) >= step.count;
                   });
        }
        default:
            return false;
    }
}

// The step wants to send ships that were there and are not any more: scrapped, or lost in a battle.
bool CampaignGuide::ships_gone(const campaign::GuideStep& step) {
    if (step.end != GuideEnd::sent || !session_.campaign || game() == nullptr) {
        return false;
    }
    const auto groups = campaign::ship_groups(*map_);
    const auto index = static_cast<std::size_t>(std::ranges::find(groups, step.group) - groups.begin());
    const auto& made = session_.campaign->state.groups;
    return index < made.size() && made[index] > 0 && ships_of(step.group).empty();
}

void CampaignGuide::next_step() {
    const campaign::GuideStep* was = current();
    ++index_;
    page_ = 0;
    part_ = 0;
    parts_ = 1;
    split_of_.clear();
    pieces_.clear();  // else an empty page would show those of the step before
    read_ = seen_ = chosen_ = doing_ = gave_up_ = false;
    map_look_ = Look::waits;
    on_map_ = 0;
    started_.reset();
    shown_for_ = clicks_ = 0;
    if (session_.campaign) {  // a save of a campaign that allows one goes on here
        auto after = std::make_shared<CampaignGame>(*session_.campaign);
        after->guide_step = static_cast<int>(index_);
        after->guide_to_end = index_ >= guide_->steps.size() && campaign_map_ended(session_);
        tell_goals_ = index_ >= guide_->steps.size() && !after->guide_to_end;
        session_.campaign = std::move(after);
    }
    OPENMOO2_LOG_INFO("app", "guide: step {} ({}) is done at screen '{}', stardate {}, next {}", index_,
                      was != nullptr ? was->id : "", stack_.empty() ? "" : stack_.top()->name(),
                      session_.save && session_.in_game ? save::full_stardate(*session_.save) : 0U,
                      index_ < guide_->steps.size() ? guide_->steps[index_].id : "none");
    ended_ = index_ >= guide_->steps.size();
}

void CampaignGuide::tick() {
    ++ticks_;
    layer_.tick();
    follow_campaign();
    // An enlarged box would leave no room for the guide's own, and its places would lie elsewhere.
    stack_.set_plain_boxes(ui::access_look().large_boxes && running() && !stack_.empty() &&
                           look().where == Now::Where::on_way);
    // The keys belong to the box while only the marked place reacts, and while the frame stands on it.
    stack_.allow_mark(!running() || stack_.finished() || stack_.empty() || !(shut(look()) || layer_.frame_shown()));
    if (tell_goals_ && !stack_.finished() && !stack_.empty() && !stack_.fading() &&
        stack_.top()->name() == "galaxy-map") {
        tell_goals_ = false;
        if (session_.campaign && !campaign_map_ended(session_)) {
            stack_.request(open_campaign_goals(session_, stack_.top()));
        }
        return;
    }
    if (!running() || stack_.finished() || stack_.empty() || stack_.fading()) {
        return;
    }
    map_alone_ = stack_.top()->name() == "galaxy-map" ? map_alone_ + 1 : 0;
    // A new map brings its state along; a step may end by what was there already.
    while (const campaign::GuideStep* step = current()) {
        if (!done(*step)) {
            break;
        }
        next_step();
    }
    if (!running()) {
        return;
    }
    if (!gave_up_ && stack_.top()->name() == "galaxy-map" && ships_gone(*current())) {
        cannot_go_on();
        return;
    }
    tick_look();
    if (map_looks()) {
        return;
    }
    if (doing_) {
        if (--wait_ <= 0) {
            wait_ = kClickEvery;
            do_step();
        }
        return;
    }
    ++shown_for_;
    if (play_every_ > 0 && shown_for_ >= play_every_) {
        shown_for_ = 0;
        if (layer_.shown()) {
            press(0);
        } else {
            doing_ = true;  // a window of the game between two boxes
        }
    }
}

// ---- the map shows where a place is ----

bool CampaignGuide::map_looks() const {
    const campaign::GuideStep* step = current();
    return step != nullptr && !step->look_at.empty() && map_look_ != Look::over && !stack_.empty() &&
           stack_.top()->name() == "galaxy-map";
}

// Begins the look once the map has stood for a moment, and notes its end. A window over the map ends it.
void CampaignGuide::tick_look() {
    const campaign::GuideStep* step = current();
    if (step->look_at.empty() || map_look_ == Look::over) {
        return;
    }
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(stack_.top());
    if (map == nullptr) {
        on_map_ = 0;
        if (map_look_ == Look::runs) {
            end_look();
        }
        return;
    }
    constexpr int kSettled = 3;
    if (map_look_ == Look::runs) {
        if (!map->visiting()) {
            map_look_ = Look::over;
        }
    } else if (++on_map_ >= kSettled) {
        const int star = star_of(step->look_at);
        const bool begun = star >= 0 && map->visit(static_cast<std::size_t>(star));
        OPENMOO2_LOG_DEBUG("app", "guide: tick {}: the map looks at '{}' (star {}): {}", ticks_, step->look_at, star,
                           begun);
        map_look_ = begun ? Look::runs : Look::over;
    }
}

void CampaignGuide::end_look() {
    map_look_ = Look::over;
    for (ui::Screen* screen : {stack_.top(), stack_.under()}) {
        if (auto* map = dynamic_cast<ui::GalaxyMapScreen*>(screen); map != nullptr && map->visiting()) {
            OPENMOO2_LOG_DEBUG("app", "guide: tick {}: the look at the map ends early", ticks_);
            map->end_visit();
        }
    }
}

// ---- what is marked ----

ui::GuideAnswer CampaignGuide::ask(const campaign::GuidePlace& place, campaign::GuideButton button) {
    const std::vector<std::uint16_t> ships = ships_of(place.group);
    ui::GuideAsk question{.part = part_of(place.mark),
                          .button = button_of(button),
                          .star = star_of(place.place),
                          .planet = planet_of(place.place, place.orbit),
                          .orbit = place.orbit,
                          .number = place.number,
                          .empire = place.who.empty() ? -1 : campaign::empire_number(*map_, place.who),
                          .job = place.job,
                          .ships = ships,
                          .light = settings_.comforts.tutorial_light};
    if (const sim::TurnState* state = ships.empty() ? nullptr : game()) {
        constexpr int kOwner = 0x63, kX = 0x67, kY = 0x69;
        const int first = ships.front();
        question.ships_at = {state->ships.u16(first, kX), state->ships.u16(first, kY)};
        question.ships_owner = state->ships.i8(first, kOwner);
    }
    ui::Screen* screen = stack_.top();
    ui::GuideAnswer own;  // what the screen on top says
    screen->guide_place(question, own);
    const auto shift = [](const ui::Screen& of, ui::GuideAnswer& answer) {
        const auto rect = [&of](render::Rect& r) { r = of.in_picture(r); };
        rect(answer.field);
        answer.click = of.in_picture(answer.click);
        std::ranges::for_each(answer.keep, rect);
        std::ranges::for_each(answer.rather, rect);
        if (answer.inside) {
            rect(*answer.inside);
        }
        if (answer.mark) {  // in the dots the screen itself is drawn with (#454)
            const auto drawn = [&of](render::Rect& r) { r = of.in_boxes(r); };
            drawn(answer.mark->place);
            std::ranges::for_each(answer.mark->parts, drawn);
            answer.mark->lit_at = of.in_boxes(answer.mark->lit_at);
            if (answer.mark->ring_in) {
                drawn(*answer.mark->ring_in);
            }
            if (answer.mark->words) {
                drawn(*answer.mark->words);
            }
            if (answer.mark->light_in) {
                drawn(*answer.mark->light_in);
            }
            if (answer.mark->frame) {
                drawn(*answer.mark->frame);
            }
            answer.mark->on_boxes = of.on_boxes();
        }
    };
    shift(*screen, own);
    // A star under the box of a fleet: the map below has it.
    if (question.part == ui::GuidePart::star && !own.mark && screen->live_box()) {
        if (const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(stack_.under())) {
            ui::GuideAnswer below;
            map->guide_place(question, below);
            shift(*map, below);
            below.keep.insert(below.keep.end(), own.keep.begin(), own.keep.end());
            if (below.mark) {  // the ring of the star goes on behind that box, and behind the strip that hangs on it
                below.mark->ring_out.push_back(screen->in_picture(screen->live_box()->box));
                const auto* fleet = dynamic_cast<const ui::FleetPanel*>(screen);
                if (const auto strip = fleet != nullptr ? fleet->footer() : std::nullopt) {
                    below.mark->ring_out.push_back(screen->in_picture(strip->second));
                }
                // Under the box nothing would be seen of the ring: a frame over it, as the corners are (#2501).
                const render::Rect& star = below.mark->place;
                const render::Point centre{star.x + star.w / 2, star.y + star.h / 2};
                if (question.light && std::ranges::any_of(below.mark->ring_out, [centre](const render::Rect& r) {
                        return r.contains(centre);
                    })) {
                    below.mark->light_in = below.mark->ring_in;
                    below.mark->ring_in.reset();
                }
            }
            return below;
        }
    }
    return own;
}

// Buttons of one choice that stand side by side get one frame round all of them, not one each (#2617).
void CampaignGuide::frame_together(const ui::Screen& screen, std::vector<ui::GuideAnswer>& answers) {
    std::vector<render::Rect> places, others;
    for (const ui::GuideAnswer& a : answers) {
        places.push_back(a.mark->place);
    }
    if (places.size() < 2) {
        return;
    }
    const auto holds = [](const render::Rect& r, const render::Rect& in) { return render::intersect(r, in) == in; };
    for (const ui::HeldButton& button : screen.held_buttons()) {
        const render::Rect field = screen.in_boxes(button.field);
        // Not the marked ones themselves, and not the field over the whole picture.
        if (std::ranges::none_of(places, [&](const render::Rect& place) { return holds(field, place); })) {
            others.push_back(field);
        }
    }
    if (const auto line = ui::common_frame(places, others)) {
        for (ui::GuideAnswer& a : answers) {
            a.mark->framed = true;
        }
        answers.front().mark->framed = false;
        answers.front().mark->frame = line;
    }
}

CampaignGuide::Now CampaignGuide::look() {
    Now now;
    const campaign::GuideStep* step = current();
    if (step == nullptr || stack_.empty()) {
        return now;
    }
    const ui::Screen& top = *stack_.top();
    const std::string_view name = top.name();
    // Every question of the program has the same box: it belongs to the step only when a screen of its way asks it.
    if (const auto* question = dynamic_cast<const ui::ConfirmBoxScreen*>(&top)) {
        const ui::Screen* asker = stack_.under();
        const auto of_way = [asker](const campaign::GuidePlace& p) { return p.screen == asker->name(); };
        if (question->beside_game() || asker == nullptr || std::ranges::none_of(step->way, of_way)) {
            return now;
        }
    }
    const auto put = [&now](ui::GuideAnswer answer) {
        now.keep.insert(now.keep.end(), answer.keep.begin(), answer.keep.end());
        now.rather.insert(now.rather.end(), answer.rather.begin(), answer.rather.end());
        now.inside = answer.inside ? answer.inside : now.inside;
        now.players_choice = now.players_choice || answer.players_choice;
        if (answer.mark) {
            now.answers.push_back(std::move(answer));
        }
    };
    for (const campaign::GuidePlace& place : step->way) {
        if (place.screen != name) {
            continue;
        }
        Now here{.where = Now::Where::on_way, .place = &place};
        now = std::move(here);
        now.anywhere = place.mark == GuideMark::anywhere;
        bool ready = false;
        if (place.mark == GuideMark::button) {
            for (const campaign::GuideButton button : place.buttons) {
                ui::GuideAnswer answer = ask(place, button);
                ready = ready || answer.done;
                put(std::move(answer));
            }
            frame_together(top, now.answers);
        } else {
            ui::GuideAnswer answer = ask(place, campaign::GuideButton::none);
            ready = answer.done;
            put(std::move(answer));
        }
        if (!ready) {
            return now;
        }
    }
    if (now.where == Now::Where::free && among(kWays, name)) {
        static const campaign::GuidePlace kBack{.mark = GuideMark::button};
        now.where = Now::Where::go_back;
        put(ask(kBack, campaign::GuideButton::back));
    }
    return now;
}

// ---- what reacts ----

bool CampaignGuide::shut(const Now& now) const {
    if (!running() || !guide_->only_marked || now.where == Now::Where::free || now.players_choice) {
        return false;
    }
    // What is not in sight cannot be clicked: then nothing is locked, so nobody is stuck. In a battle there is always a
    // place soon: while ships fly nothing is open to a stray key.
    return !last_page() || only_reads() || now.marked() || stack_.top()->name() == "tactical";
}

bool CampaignGuide::may_react(const Now& now, render::Point at) {
    if (stack_.top()->name() == "galaxy-map") {
        const render::Size picture = stack_.picture_size();
        if (ui::MapLayout::for_canvas(picture).place(ui::kGameButton).contains(at)) {
            return true;  // the game menu always opens
        }
    }
    if (!last_page()) {
        return false;
    }
    if (now.anywhere) {
        return true;
    }
    return std::ranges::any_of(now.answers, [&](const ui::GuideAnswer& a) {
        if (!a.field.contains(at)) {
            return false;
        }
        // Of a place made of parts only the parts react (the banners).
        const render::Point there = a.mark->on_boxes ? stack_.box_scale().to_box(at) : at;
        return a.mark->kind != ui::TutorialMarkKind::line || a.mark->parts.size() < 2 ||
               std::ranges::any_of(a.mark->parts, [&](const render::Rect& r) { return r.contains(there); });
    });
}

// F10 is the settings on every screen; help is what the player has put on a key, not the key itself (#1080).
bool CampaignGuide::always_open(const ui::InputEvent& key) const {
    constexpr int kSettings = 10;
    if (key.key == ui::Key::function && key.number == kSettings) {
        return true;
    }
    const ui::Screen& top = *stack_.top();
    if (top.takes_text() && (key.key == ui::Key::character || key.key == ui::Key::space)) {
        return false;  // a letter of a name
    }
    const auto meant = ui::apply_key_bindings(top.name(), key, settings_.keys);
    return meant && ui::comfort_action(top.name(), *meant, settings_.comforts) == ui::ComfortAction::help;
}

bool CampaignGuide::key(const ui::InputEvent& event) {
    if (!running() || event.type != ui::InputEvent::Type::key_down || stack_.finished() || stack_.empty()) {
        return false;
    }
    if (map_looks()) {
        end_look();
        return true;
    }
    if (always_open(event)) {
        return false;
    }
    if (doing_) {
        return true;  // the guide is at work
    }
    const Now now = look();
    if (!shut(now)) {
        // Nothing is locked: the box has its keys only while its frame is shown, and Escape gives them to the window.
        if (!layer_.frame_shown() || stack_.top()->takes_text()) {
            return false;
        }
        if (event.key == ui::Key::escape) {
            layer_.drop_frame();
            stack_.allow_mark(true);
            return true;
        }
        const ui::TutorialLayer::Answer got = layer_.key(event);
        if (got.button) {
            press(*got.button);
            stack_.rest_keys();  // a second quick Enter must not reach the window under the box
        }
        return got.taken;
    }
    if (event.key == ui::Key::function) {
        return true;
    }
    const ui::Screen& top = *stack_.top();
    if (top.takes_text() || std::ranges::any_of(now.answers, &ui::GuideAnswer::typing)) {
        return event.key == ui::Key::escape;
    }
    const bool menu_or_back = now.where == Now::Where::go_back || among(kWays, top.name()) ||
                              top.name() == "galaxy-map" || top.name() == "tactical" || top.name() == "research-box";
    if (event.key == ui::Key::escape && menu_or_back) {
        return false;
    }
    // The box can be used without a mouse (#1412): NEXT, the step done by the guide, or the end.
    const ui::TutorialLayer::Answer got = layer_.key(event);
    if (got.button) {
        press(*got.button);
        stack_.rest_keys();
    } else if (!got.taken && event.key != ui::Key::other) {
        layer_.point_again();
    }
    return true;
}

bool CampaignGuide::covers(render::Point at) const {
    return running() && !stack_.finished() && !stack_.empty() && layer_.covers(at);
}

bool CampaignGuide::mouse(ui::InputEvent& event) {
    using Type = ui::InputEvent::Type;
    if (std::exchange(moves_, stack_.moves()) != stack_.moves()) {
        press_lost();  // the box and the marked place stand elsewhere now (#1920)
    }
    if (layer_.second_click(event)) {  // also right after END GUIDE
        return true;
    }
    if (!running() || stack_.finished() || stack_.empty()) {
        return false;
    }
    if (map_looks() && event.type != Type::mouse_move && event.type != Type::mouse_up) {
        if (event.type == Type::mouse_down) {  // it ends the look and does nothing else
            end_look();
            blocked_ = event.button == ui::MouseButton::left;
        }
        return true;
    }
    const ui::TutorialLayer::Answer got = layer_.handle(event);
    if (got.button && layer_.shown()) {
        press(*got.button);
    }
    if (got.taken) {
        return true;
    }
    if (event.type == Type::mouse_move) {
        return false;
    }
    if (event.type == Type::mouse_up && event.button == ui::MouseButton::left) {
        if (std::exchange(blocked_, false)) {
            return true;
        }
        if (std::exchange(pressed_, false) && !stack_.fading()) {
            const Now now = look();
            if (const bool there = may_react(now, event.pos); shut(now) && !there) {
                event.pos = {-1, -1};  // let go beside the place: nothing there gets the click
            } else {
                chosen_ = chosen_ || (there && now.where == Now::Where::on_way && now.place->buttons.size() > 1);
            }
        }
        return false;
    }
    if (stack_.fading()) {
        return false;
    }
    if (doing_) {
        blocked_ = event.type == Type::mouse_down && event.button == ui::MouseButton::left;
        return true;
    }
    const Now now = look();
    if (!shut(now)) {
        return false;
    }
    const std::string_view name = stack_.top()->name();
    if (event.button == ui::MouseButton::right) {
        // In a battle it turns the ship, and some screens it leaves. Everywhere else it only explains.
        return name == "tactical" ||
               (event.type == Type::mouse_down && stack_.top()->left_by_right_click(stack_.top()->in_frame(event.pos)));
    }
    if (event.type != Type::mouse_down || event.button != ui::MouseButton::left) {
        return true;  // the wheel and the middle button would move what is marked
    }
    pressed_ = may_react(now, event.pos);
    blocked_ = !pressed_;
    if (blocked_) {
        OPENMOO2_LOG_DEBUG("app", "guide: a click at {},{} on '{}' does nothing in this step", event.pos.x, event.pos.y,
                           name);
        layer_.point_again();
    }
    return blocked_;
}

// ---- the buttons of the box, and a step the guide does ----

void CampaignGuide::press(std::size_t button) {
    if (button != 0) {
        leave();
        return;
    }
    if (look().players_choice) {
        // The box speaks of the missiles, so no page of the step was read: it stays, and the box lights up instead.
        doing_ = false;
        play_every_ = 0;  // a test run stops here
        layer_.point_again();
        return;
    }
    shown_for_ = 0;
    if (part_ + 1 < parts_) {
        ++part_;
        OPENMOO2_LOG_DEBUG("app", "guide: page {} of step {}, piece {}", page_ + 1, index_ + 1, part_ + 1);
    } else if (!last_page()) {
        ++page_;
        part_ = 0;
        parts_ = 1;
        OPENMOO2_LOG_DEBUG("app", "guide: page {} of step {}", page_ + 1, index_ + 1);
    } else if (only_reads()) {
        read_ = true;
    } else {
        OPENMOO2_LOG_INFO("app", "guide: does step {} ({})", index_ + 1, current()->id);
        doing_ = true;
        clicks_ = 0;
        wait_ = 1;
    }
    layer_.hide();  // the next drawing puts up what follows
}

void CampaignGuide::click(render::Point at) {
    for (const auto type :
         {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
        act_({.type = type, .pos = at, .button = ui::MouseButton::left});
    }
}

void CampaignGuide::do_step() {
    if (++clicks_ > kMostClicks) {
        OPENMOO2_LOG_WARN("app", "guide: step {} ({}) is not done after {} clicks, the player goes on at '{}'",
                          index_ + 1, current()->id, kMostClicks, stack_.top()->name());
        doing_ = false;
        play_every_ = 0;  // a test run stops here
        return;
    }
    if (!last_page()) {
        page_ = current()->pages.size() - 1;
    }
    const Now now = look();
    const std::string_view name = stack_.top()->name();
    if (only_reads() && now.where == Now::Where::on_way) {
        read_ = true;  // nothing to click: what is marked is only shown
        return;
    }
    if (now.where == Now::Where::free) {
        if (among(kNotes, name)) {
            // In the report the first Enter may only show the light; Escape closes it at once.
            const bool box = name == "arrival-report";
            stack_.next_key_counts();
            act_({.type = ui::InputEvent::Type::key_down, .key = box ? ui::Key::escape : ui::Key::enter});
        } else if (name != "turn-battles" && name != "video") {
            OPENMOO2_LOG_DEBUG("app", "guide: '{}' waits for the player", name);
            doing_ = false;
        }
        return;
    }
    if (now.players_choice) {
        OPENMOO2_LOG_DEBUG("app", "guide: '{}' waits for the player's decision", name);
        doing_ = false;
        play_every_ = 0;  // a test run stops here, it would press the same button for ever
        return;
    }
    if (now.marked()) {
        const std::size_t way = std::min(static_cast<std::size_t>(std::max(play_choice_, 0)), now.answers.size() - 1);
        const render::Point at = now.answers[way].click;
        OPENMOO2_LOG_DEBUG("app", "guide: clicks {},{} on '{}'", at.x, at.y, name);
        click(at);
        chosen_ = chosen_ || (now.where == Now::Where::on_way && now.place->buttons.size() > 1);
    } else if (now.anywhere) {
        const render::Size picture = stack_.picture_size();
        click({picture.w / 2, picture.h / 2});
    } else if (name == "audience") {
        const render::Size picture = stack_.picture_size();
        click({picture.w / 2, picture.h / 2});  // ends the entrance
    } else {
        OPENMOO2_LOG_DEBUG("app", "guide: nothing to click on '{}', {} ships of the group", name,
                           now.place != nullptr ? ships_of(now.place->group).size() : 0U);
    }
}

// END GUIDE: asks, then the main menu; in a campaign that can be saved only the guide ends and the game goes on.
void CampaignGuide::leave() {
    doing_ = false;
    // On the screens before the map there is no game to go on with, and without the guide they would not be locked.
    if (package_->campaign.saving != campaign::Saving::never && session_.campaign) {
        OPENMOO2_LOG_INFO("app", "guide: ended by the player at step {}", index_ + 1);
        end_here();
        return;
    }
    ask_to_leave(campaign_leave_text(session_));
}

// The guide is over, the game is not.
void CampaignGuide::end_here() {
    ended_ = true;
    // The map's mark goes at once: the goals window opens before the next picture and would keep it behind it.
    if (!stack_.empty()) {
        for (ui::Screen* screen : {stack_.top(), stack_.under()}) {
            if (auto* map = dynamic_cast<ui::GalaxyMapScreen*>(screen)) {
                map->point_out(std::nullopt, std::nullopt);
                pointed_ = false;
            }
        }
    }
    if (session_.campaign) {
        auto after = std::make_shared<CampaignGame>(*session_.campaign);
        after->guide_step = static_cast<int>(guide_->steps.size());
        session_.campaign = std::move(after);
        tell_goals_ = true;
    }
    layer_.hide();
}

// A step nobody can do any more must not stand there for ever (#1079): the player hears why, and goes on without the
// guide or, where nothing is saved, back to the main menu.
void CampaignGuide::cannot_go_on() {
    OPENMOO2_LOG_INFO("app", "guide: the ships of step {} ({}) are gone", index_ + 1, current()->id);
    doing_ = false;
    gave_up_ = true;
    layer_.hide();
    if (package_->campaign.saving == campaign::Saving::never) {
        ask_to_leave(render::utf8_to_font_text(campaign_words(
            session_, "The ships for this step are gone, so it goes no further here. Back to the main menu?",
            "Die Schiffe für diesen Schritt gibt es nicht mehr, hier geht es nicht weiter. Zurück zum "
            "Hauptmenü?")));
        return;
    }
    const std::string title = campaign_words(session_, "The guide ends here", "Hier endet die Führung");
    const std::string text = campaign_words(session_, "The ships for its next step are gone. Your game goes on.",
                                            "Die Schiffe für den nächsten Schritt gibt es nicht mehr. Dein Spiel geht "
                                            "weiter.");
    end_here();
    stack_.request(show_campaign_boxes(session_, {{title, text}}, {}));
}

void CampaignGuide::ask_to_leave(const std::string& text) {
    auto art = ui::load_confirm_box_art(*session_.assets);
    auto fonts = session_.assets->fonts();
    if (!art || !fonts) {
        OPENMOO2_LOG_WARN("app", "guide: no question before leaving: {}", !art ? art.error() : fonts.error());
        return;
    }
    auto box = std::make_unique<ui::ConfirmBoxScreen>(*art, *fonts, text, nullptr,
                                                      ui::box_text_base(ui::kQuestionKindBase, 0));
    box->set_beside_game();
    box->set_follow_up([this](bool yes) -> ui::Transition {
        if (!yes || !session_.main_menu) {
            return ui::Transition::stay();
        }
        OPENMOO2_LOG_INFO("app", "guide: the player leaves the campaign at step {}", index_ + 1);
        session_.campaign.reset();
        session_.campaign_start.reset();
        return session_.main_menu();
    });
    stack_.request(ui::Transition::push(std::move(box)));
}

// ---- the picture ----

void CampaignGuide::load_art() {
    if (!session_.assets || session_.assets->pictures_number() == art_of_) {
        return;
    }
    art_of_ = session_.assets->pictures_number();
    auto art = ui::load_metal_art(*session_.assets);
    auto marks = ui::load_tutorial_mark_art(*session_.assets);
    has_art_ = art.has_value();
    metal_ = art ? *art : nullptr;
    if (!art || !marks) {
        OPENMOO2_LOG_WARN("app", "guide: {}", !art ? art.error() : marks.error());
    }
    layer_.set_art(art ? std::move(*art) : nullptr, marks ? std::move(*marks) : nullptr);
}

// The box of the step on this screen; none over a window the step says nothing about.
std::optional<ui::TutorialBox> CampaignGuide::box(const Now& now, render::Size picture) {
    if (now.where == Now::Where::free || !package_) {
        return std::nullopt;
    }
    const campaign::GuideStep& step = *current();
    const bool german = session_.language == Language::german;
    const auto words = [&](std::string_view wanted) {
        // The sentences that say how a place is marked have a second text for the light (#2501).
        const std::string key = settings_.comforts.tutorial_light
                                    ? package_->texts.with_light(wanted, german ? "de" : "en")
                                    : std::string{wanted};
        const campaign::Run& run = session_.campaign ? session_.campaign->run : session_.campaign_start->run;
        return campaign_say(session_, *package_, run,
                            session_.campaign ? session_.campaign->state.variables : run.variables, key);
    };
    ui::TutorialBox out;
    out.title = std::format("{} {}/{}", words(package_->campaign.title), index_ + 1, guide_->steps.size());
    if (now.where == Now::Where::go_back) {
        const std::string_view label = back_label(stack_.top()->name());
        out.text = german ? std::format("Hier ist alles getan. Drücke {}, dann geht es weiter.", label)
                          : std::format("All is done here. Press {} to go on.", label);
    } else {
        const bool own = page_ + 1 >= step.pages.size() && !now.place->text.empty();
        out.text = words(own ? now.place->text : step.pages[page_]);
    }
    if (now.players_choice) {  // a missile warning stands where the radar is: the box says what it is about (#1920)
        out.text = german ? "Raketen w\u00FCrden dieses Schiff treffen. Klicke auf die Warnung, um sie zu "
                            "ignorieren, oder weiche aus."
                          : "Missiles would hit this ship. Click the warning to ignore it, or move elsewhere.";
    } else {
        // Longer than the box with its names filled in: NEXT turns through the pieces. They are made once, not for
        // every picture.
        const bool other = out.text != split_of_;
        if (other || split_by_ != metal_ || pieces_.empty()) {
            pieces_ = metal_ ? ui::tutorial_text_pages(*metal_, out.text) : std::vector<std::string>{out.text};
            split_of_ = out.text;
            split_by_ = metal_;
        }
        part_ = other ? 0 : std::min(part_, pieces_.size() - 1);
        parts_ = pieces_.size();
        out.text = pieces_[part_];
    }
    const bool next = !last_page() || only_reads();
    const std::vector<std::string> labels = ui::tutorial_button_labels(german);
    out.buttons = {next ? (german ? "Weiter" : "Next") : labels[0], labels[1]};
    out.keep = ui::tutorial_keep_free(stack_.top()->name(), picture);
    if (stack_.top()->name() != "colony") {
        out.keep.box.clear();  // the screen itself has said what must stay free
    }
    out.keep.box.insert(out.keep.box.end(), now.keep.begin(), now.keep.end());
    out.keep.rather = now.rather;
    if (now.inside) {
        out.keep.inside = *now.inside;
    } else if (stack_.under() != nullptr && !stack_.top()->opaque() &&
               (stack_.under()->name() == "galaxy-map" || stack_.under()->name() == "turn-battles")) {
        out.keep.inside = ui::tutorial_inside("galaxy-map", picture);  // a window over the map: beside it, on the map
    } else if (among(kPipes, stack_.top()->name()) && picture.w > ui::kScreenSize.w && picture.h > ui::kScreenSize.h) {
        constexpr std::int32_t kPipe = 36;  // the frame of pipes; at the original's size there is no room beside it
        out.keep.inside = {kPipe, kPipe, picture.w - 2 * kPipe, picture.h - 2 * kPipe};
    }
    out.close_fit = true;
    out.screen = std::string{stack_.top()->name()};
    if (last_page()) {
        for (const ui::GuideAnswer& a : now.answers) {
            ui::TutorialMark& mark = out.mark ? out.more_marks.emplace_back() : out.mark.emplace();
            mark = *a.mark;
            mark.light = settings_.comforts.tutorial_light;  // off in Classic (#2501)
        }
    } else {
        for (const ui::GuideAnswer& a : now.answers) {
            out.keep.box.push_back(a.mark->on_boxes ? stack_.box_scale().to_whole(a.mark->place) : a.mark->place);
        }
    }
    return out;
}

// The map marks a star or fleet as if the pointer were on it.
void CampaignGuide::point_on_map(const Now& now) {
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(stack_.top());
    if (map == nullptr) {
        return;
    }
    std::optional<std::size_t> star, fleet;
    if (now.where == Now::Where::on_way && now.marked() && last_page()) {
        if (now.place->mark == GuideMark::star) {
            star = static_cast<std::size_t>(star_of(now.place->place));
        } else if (now.place->mark == GuideMark::fleet) {
            fleet = map->icon_at(now.answers.front().click);
        }
    }
    map->point_out(star, fleet);
    pointed_ = star || fleet;
}

void CampaignGuide::draw(ui::Surface& surface) {
    if (!running() || stack_.finished() || stack_.empty() || stack_.fading()) {
        layer_.hide();
        if (!running() && pointed_ && !stack_.empty()) {  // what the map marked last must not outlive the guide
            if (auto* map = dynamic_cast<ui::GalaxyMapScreen*>(stack_.top())) {
                map->point_out(std::nullopt, std::nullopt);
                pointed_ = false;
            }
        }
        return;
    }
    if (map_looks()) {
        layer_.hide();
        return;
    }
    load_art();
    const Now now = look();
    point_on_map(now);
    auto next = has_art_ ? box(now, surface.pixels().size()) : std::nullopt;
    if (!next) {
        layer_.hide();
        return;
    }
    if (next->text != told_) {  // for test runs: when to take a picture
        told_ = next->text;
        OPENMOO2_LOG_DEBUG("app", "guide: tick {}: step {} ({}) page {} on '{}'", ticks_, index_ + 1, current()->id,
                           page_ + 1, stack_.top()->name());
    }
    layer_.show(std::move(*next), surface.pixels().size(), stack_.box_scale());
    layer_.draw(surface);
}

}  // namespace openmoo2::app
