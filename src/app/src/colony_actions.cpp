// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colony screen of the running game and what its clicks do (issues #244, #245): colonists picked up, put down and
// sent away, buildings sold, the choice about conquered people (issue #264), the way to the other colonies and the
// leaders.
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "colony_boxes.hpp"
#include "game_inputs.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/colonist_orders.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/build_screen.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/colony_panel.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/player_marks.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/colonist_transport.hpp"
#include "openmoo2/sim/colony_orders.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/colony_send_box.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "settings_effects.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace {

// E strings of the boxes (docs/re/colony-screen.md "Orders on the screen").
constexpr std::size_t kEItemDone = 0x39;  // planet, item
constexpr std::size_t kEFounded = 0x40;   // these three: planet
constexpr std::size_t kEConquered = 0x41;
constexpr std::size_t kELiberated = 0x42;
constexpr std::size_t kEAnnihilateQuestion = 0xB4;
constexpr std::size_t kESellQuestion = 0x107;
constexpr std::size_t kENativeStays = 0x17E;
constexpr std::size_t kENoColony = 0x210;
constexpr std::size_t kESoldThisTurn = 0x243;

// Offsets in a colony record of the save.
constexpr std::size_t kColonyOwner = 0x00;
constexpr std::size_t kColonyPlanet = 0x02;
constexpr std::size_t kColonyOutpost = 0x06;
constexpr std::size_t kColonyQueue = 0x115;
constexpr std::size_t kColonyAutobuild = 0x129;
constexpr std::size_t kColonyConquered = 0x12F;
constexpr std::uint8_t kConqueredNotAsked = 4;
constexpr std::uint8_t kRuin = 8;  // what stands in the grid where a building was sold

std::int16_t colony_word(const save::SaveFile& game, std::uint16_t colony, std::size_t at) {
    const auto& raw = game.colonies[colony].raw;
    return static_cast<std::int16_t>(raw[at] | (raw[at + 1] << 8));
}

// The word of one colonist of a colony.
std::uint32_t colonist_word(const save::SaveFile& game, std::uint16_t colony, std::uint8_t pop) {
    return static_cast<std::uint16_t>(
        colony_word(game, colony, save::kColonyPopOffset + 4 * static_cast<std::size_t>(pop)));
}

// The open screen: the pictures it shows now, and the placing of the buildings, which the original works out only when
// the screen is entered (a sold building leaves a ruin until then).
struct Visit {
    Session& session;
    std::uint16_t colony = 0;
    std::shared_ptr<const ui::ColonyScreenArt> art{};
    sim::ColonyView view{};
    std::optional<ui::ColonyLayout> layout{};  // empty = place the buildings again
    std::uint64_t seen = 0;                    // Session::revision of `art`
    bool hold = false;                         // the picture stays as it is under the box that is open
    bool show = false;                         // `art` is new to the screen although the game has not changed
    bool stale = false;                        // load everything anew: back from another screen, or another hand
    // The colonists in the player's hand: the first one's place in the list and his word. The game itself does not
    // know of them; the screen shows `lifted`, a copy in which they do not work.
    std::optional<std::uint8_t> hand{};
    std::uint32_t in_hand = 0;
    std::size_t held = 0;  // how many there are
    std::optional<save::SaveFile> lifted{};

    [[nodiscard]] const save::SaveFile& game() const { return lifted ? *lifted : *session.save; }
    [[nodiscard]] std::string text(std::size_t number, std::vector<FormatArg> args = {}) const {
        return art && art->panel ? format_game_text(art->panel->texts.e_string(number), args) : std::string{};
    }
};
using VisitPtr = std::shared_ptr<Visit>;

// Picks up (or with nullopt puts back) the colonists in hand; the screen is rebuilt.
void hold_colonists(Visit& v, std::optional<std::uint8_t> pop) {
    v.hand = pop;
    v.held = pop ? save::colonists_like(*v.session.save, v.colony, *pop, v.in_hand) : 0;
    OPENMOO2_LOG_DEBUG("app", "colony {}: colonists in hand from {}", v.colony, pop ? static_cast<int>(*pop) : -1);
    v.stale = true;
}

// Finds the colonists in hand again after an order changed the list under them: a sale mixes it (#1473).
void follow_hand(Visit& v) {
    if (!v.hand) {
        return;
    }
    const auto now = save::last_colonists_like(*v.session.save, v.colony, v.in_hand, v.held);
    if (now != v.hand) {
        OPENMOO2_LOG_DEBUG("app", "colony {}: the {} colonists in hand stand at {} now, not at {}", v.colony, v.held,
                           now ? static_cast<int>(*now) : -1, *v.hand);
    }
    v.hand = now;
    v.held = now ? save::colonists_like(*v.session.save, v.colony, *now, v.in_hand) : 0;
}

// The game with the last `count` colonists like those in hand off their work; nullopt = nobody is in hand (any more).
std::optional<save::SaveFile> lift(const Visit& v, const save::SaveFile& game, std::size_t count) {
    const auto pop = save::last_colonists_like(game, v.colony, v.in_hand, count);
    if (!pop) {
        return std::nullopt;
    }
    auto lifted = save::with_colonists_lifted(game, *play_rules(v.session), v.session.viewer, v.colony, *pop,
                                              v.session.save_name);
    if (!lifted) {
        OPENMOO2_LOG_WARN("app", "colonists in hand: {}", lifted.error().message);
        return std::nullopt;
    }
    return std::move(*lifted);
}

// Loads the screen's view and pictures from the game again; false with the reason in `error`.
bool load_visit(Visit& v, std::string& error) {
    const Session& s = v.session;
    follow_hand(v);
    v.lifted = lift(v, *s.save, v.held);
    if (!v.lifted) {
        v.hand.reset();
        v.held = 0;
    }
    auto view = save::to_colony_view(v.game(), v.colony, s.viewer, session_view_options(s));
    if (!view) {
        error = view.error().message;
        return false;
    }
    const auto rules = play_rules(s);
    auto panel =
        save::to_colony_panel_view(v.game(), rules->economy, v.colony, s.viewer, s.save_name, session_view_options(s));
    if (!panel) {
        error = panel.error().message;
        return false;
    }
    show_names(s, *panel);
    panel->tiny_planets_sorted = rule_option_on(s, "fix.ui.star_and_planet_icons");
    v.hold = false;
    v.show = false;
    if (v.layout && ui::building_came_back(v.view, *view)) {
        v.layout.reset();  // placed again as on entry: the ruin of a sale that was taken back goes
    }
    auto art = ui::load_colony_screen_art(*s.assets, *view, &*panel, v.layout ? &*v.layout : nullptr);
    if (!art) {
        error = art.error();
        return false;
    }
    v.view = std::move(*view);
    v.art = std::move(*art);
    v.layout = v.art->layout;
    v.session.ground_horizon = ui::ground_horizon(*v.layout);
    v.seen = s.revision;
    v.stale = false;
    return true;
}

// The picture under the refusal box when `sent` colonists are on their way already: they are gone, but the colony's
// numbers are still those from before.
void show_half_sent(Visit& v, std::uint16_t to, std::uint8_t sent) {
    const Session& s = v.session;
    const auto rules = play_rules(s);
    auto state = save::to_turn_state(*s.save, s.save_name);
    if (!state || !v.hand || !v.art || !v.art->panel ||
        !sim::send_colonists(*state, *rules, s.viewer,
                             {.from = v.colony, .pop = *v.hand, .to = to, .job = sim::kKeepJob, .count = sent})
             .ok()) {
        return;
    }
    save::SaveFile game = *s.save;
    if (const auto failed = save::apply_turn_state(game, *state, s.save_name)) {
        OPENMOO2_LOG_WARN("app", "colonists on their way: {}", failed->message);
        return;
    }
    if (auto rest = lift(v, game, v.held - std::min<std::size_t>(v.held, sent))) {
        game = std::move(*rest);
    }
    auto view = save::to_colony_view(game, v.colony, s.viewer, session_view_options(s));
    auto panel =
        save::to_colony_panel_view(game, rules->economy, v.colony, s.viewer, s.save_name, session_view_options(s));
    if (!view || !panel) {
        return;
    }
    show_names(s, *panel);
    sim::ColonyView half = v.view;
    half.pops = view->pops;
    sim::ColonyPanelView numbers = v.art->panel->view;
    numbers.planets = panel->planets;
    if (auto art = ui::load_colony_screen_art(*s.assets, half, &numbers, v.layout ? &*v.layout : nullptr)) {
        v.view = std::move(half);
        v.art = std::move(*art);
        v.hold = true;
        v.show = true;
    }
}

// The picture under the report of colonists who left: the colony's new numbers. Without a question before it the
// planets keep their old ones and the panel its picture for idle colonists; the button of the box with the colonies is
// still there. After that box the button is gone, and the satellites are not drawn (captures M2, V4, D2).
enum class TripWas : std::uint8_t { sent_at_once, asked, chosen_in_box };
void show_report_picture(Visit& v, TripWas trip) {
    if (!v.art || !v.art->panel) {
        return;
    }
    const auto before = v.art;
    if (std::string error; !load_visit(v, error)) {
        return;  // the next refresh reports it
    }
    sim::ColonyPanelView numbers = v.art->panel->view;
    if (trip == TripWas::sent_at_once) {
        numbers.planets = before->panel->view.planets;
    }
    if (auto loaded = ui::load_colony_screen_art(*v.session.assets, v.view, &numbers, &*v.layout)) {
        auto art = std::make_shared<ui::ColonyScreenArt>(**loaded);
        if (trip == TripWas::sent_at_once) {
            art->frame = before->frame;
        }
        if (trip == TripWas::chosen_in_box) {
            art->satellites.clear();
            art->satellite_slot.clear();
        } else if (art->panel) {
            auto panel = std::make_shared<ui::ColonyPanelArt>(*art->panel);
            panel->transport_button = before->panel->transport_button;
            art->panel = std::move(panel);
        }
        v.art = std::move(art);
        v.hold = true;
        v.show = true;
    }
    v.stale = true;
}

// Gives one order for the viewer.
sim::CommandResult order(const Visit& v, decltype(sim::Command::order) what) {
    return issue_command(v.session, sim::Command{.player = v.session.viewer, .order = std::move(what)});
}

// The boxes over the colony screen.
ui::Transition notice(const Visit& v, std::string text) {
    auto art = ui::load_notice_box_art(*v.session.assets);
    auto fonts = v.session.assets->fonts();
    if (!art || !fonts) {
        OPENMOO2_LOG_WARN("app", "colony screen notice: {}", !art ? art.error() : fonts.error());
        return ui::Transition::stay();
    }
    return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(*art, *fonts, std::move(text)));
}

// `then` gets the answer and says what follows the box.
ui::Transition question(const Visit& v, std::string text, std::function<ui::Transition(bool)> then,
                        ui::ScreenHelp help = {}) {
    auto art = ui::load_confirm_box_art(*v.session.assets);
    auto fonts = v.session.assets->fonts();
    if (!art || !fonts) {
        return cannot_open(v.session, !art ? art.error() : fonts.error());
    }
    auto box = std::make_unique<ui::ConfirmBoxScreen>(*art, *fonts, std::move(text), [](bool) {});
    box->set_follow_up(std::move(then));
    box->set_help(std::move(help));
    return ui::Transition::push(std::move(box));
}

ui::Transition open_or_stay(Session& session, Expected<std::unique_ptr<ui::Screen>, std::string> screen, bool replace) {
    if (!screen) {
        return cannot_open(session, screen.error());
    }
    return replace ? ui::Transition::replace(std::move(*screen)) : ui::Transition::push(std::move(*screen));
}

// ---- colonists ----

// Picking up: natives refuse with a notice.
ui::ColonyScreen::Actions::Picked pick_up(Visit& v, std::uint8_t pop) {
    const std::uint32_t word = colonist_word(*v.session.save, v.colony, pop);
    if (sim::EmpireLayout::kind_of(word) == sim::layout_for_slots(v.session.save->players.size()).native()) {
        OPENMOO2_LOG_DEBUG("app", "colony {}: colonist {} is a native and stays", v.colony, pop);
        return {.next = notice(v, v.text(kENativeStays))};
    }
    v.in_hand = word;
    hold_colonists(v, pop);
    return {.carrying = true};
}

// The colonists in hand go to a colony: this one (as `job`) or another one. `chosen` = in the box with the colonies.
ui::Transition put_down(const VisitPtr& visit, std::uint16_t to, std::int8_t job, bool chosen) {
    Visit& v = *visit;
    follow_hand(v);
    if (!v.hand) {
        return ui::Transition::stay();
    }
    const auto refused = std::make_shared<bool>(false);
    OPENMOO2_LOG_DEBUG("app", "colony {}: put colonists {} to colony {}, job {}, chosen in the box {}", v.colony,
                       *v.hand, to, static_cast<int>(job), chosen);
    return drop_carried(v.session, {.colony = v.colony, .pop = *v.hand}, to, job,
                        {.done =
                             [visit, refused, to, chosen](std::optional<ui::CarriedColonists> left, bool asked) {
                                 Visit& w = *visit;
                                 w.hold = false;
                                 hold_colonists(w, left ? std::optional{left->pop} : std::nullopt);
                                 if (to != w.colony && !*refused && w.seen != w.session.revision) {
                                     show_report_picture(w, chosen  ? TripWas::chosen_in_box
                                                            : asked ? TripWas::asked
                                                                    : TripWas::sent_at_once);
                                 }
                             },
                         .refused =
                             [visit, refused, to](std::uint8_t sent) {
                                 *refused = true;
                                 OPENMOO2_LOG_DEBUG("app", "colonists refused at colony {} after {} were sent", to,
                                                    sent);
                                 show_half_sent(*visit, to, sent);
                             },
                         .reported = [visit] { visit->hold = false; }});
}

// A click on a colony of the send box; none when the empire has no other.
ui::Transition send_to(const VisitPtr& visit, std::optional<std::uint16_t> to, bool chosen) {
    return to ? put_down(visit, *to, sim::kKeepJob, chosen) : notice(*visit, visit->text(kENoColony));
}

// The box with the empire's colonies, in the order of their records (the colony on the screen is one of them).
ui::Transition choose_target(const VisitPtr& visit, render::Point pointer) {
    const Visit& v = *visit;
    const save::SaveFile& game = v.game();
    if (!v.art || !v.art->panel) {
        return ui::Transition::stay();
    }
    const auto rules = play_rules(v.session);
    std::vector<ui::SendRow> rows;
    const std::size_t count = std::min<std::size_t>(game.header.colony_slot_high_water, game.colonies.size());
    for (std::uint16_t c = 0; c < count; ++c) {
        const auto& raw = game.colonies[c].raw;
        if (raw[kColonyOwner] != v.session.viewer || raw[kColonyOutpost] != 0 ||
            colony_word(game, c, kColonyPlanet) < 0) {
            continue;
        }
        auto view = save::to_colony_view(game, c, v.session.viewer, session_view_options(v.session));
        auto panel = save::to_colony_panel_view(game, rules->economy, c, v.session.viewer, v.session.save_name,
                                                session_view_options(v.session));
        if (!view || !panel) {
            OPENMOO2_LOG_WARN("app", "send box: colony {}: {}", c,
                              !view ? view.error().message : panel.error().message);
            continue;
        }
        rows.push_back({.colony = c,
                        .name = v.art->panel->texts.planet_name(*panel),
                        .alarm = panel->blockaded || panel->plague,
                        .pops = std::move(view->pops)});
    }
    auto art = ui::load_colony_send_art(*v.session.assets, rows, v.art->panel);
    if (!art) {
        return cannot_open(v.session, art.error());
    }
    return ui::Transition::push(std::make_unique<ui::ColonySendBox>(
        std::move(*art), std::move(rows), [visit](std::uint16_t to) { return send_to(visit, to, true); }, pointer,
        v.session.colony_scroll));
}

// ---- buildings ----

// A click on a building: the sell question, or the notice that one was sold this turn.
ui::Transition sell(const VisitPtr& visit, std::uint8_t building, bool satellite) {
    const Visit& v = *visit;
    const auto rules = play_rules(v.session);
    auto state = save::to_turn_state(*v.session.save, v.session.save_name);
    if (!state || !v.art || !v.art->panel) {
        OPENMOO2_LOG_WARN("app", "selling building {} of colony {}: {}", building, v.colony,
                          !state ? state.error().message : std::string{"the colony's texts are not loaded"});
        return ui::Transition::stay();
    }
    // Asked on a copy: the box comes only when the building can be sold.
    const log::Mark mark{"[preview, nothing is changed] "};
    state->movement_shell.nebulae_asked = true;  // nobody reads the trips of this copy
    const sim::CommandResult r = sim::apply_command(
        *state, *rules,
        sim::Command{.player = v.session.viewer, .order = sim::SellBuilding{.colony = v.colony, .building = building}});
    if (r.refusal == sim::CommandRefusal::already_sold) {
        OPENMOO2_LOG_DEBUG("app", "colony {}: a building was sold this turn already", v.colony);
        return notice(v, v.text(kESoldThisTurn));
    }
    if (!r.ok()) {
        OPENMOO2_LOG_INFO("app", "building {} of colony {} is not for sale ({}): {}", building, v.colony,
                          sim::to_string(r.refusal), r.message);
        return ui::Transition::stay();
    }
    const std::string name = v.art->panel->texts.building_name(building);
    return question(v, v.text(kESellQuestion, {std::string_view{name}, sim::building_refund(*rules, building)}),
                    [visit, building, satellite](bool yes) {
                        OPENMOO2_LOG_DEBUG("app", "selling building {} of colony {}: yes={}", building, visit->colony,
                                           yes);
                        if (!yes) {
                            return ui::Transition::stay();
                        }
                        Visit& w = *visit;
                        // The screen is drawn again only after this box, so the ruin is there before the new picture.
                        if (satellite) {
                            w.layout.reset();
                        } else if (w.layout) {
                            for (auto& line : w.layout->cell) {
                                std::ranges::replace(line, building, kRuin);
                            }
                        }
                        (void)order(w, sim::SellBuilding{.colony = w.colony, .building = building});
                        return ui::Transition::stay();
                    });
}

// ---- notice on entry ----

// What the colony has to tell since its screen was open last: the item it has finished, or that it is new, conquered or
// set free. It counts as read when the box closes. `recalculated` = the choice about conquered people was made just
// now: the picture under the box has the new numbers, but no satellites (captures of 2026-12-22).
ui::Transition entry_notice(const VisitPtr& visit, bool recalculated) {
    Visit& v = *visit;
    const std::int16_t code = save::colony_notice(*v.session.save, v.colony);
    if (code == save::kNoColonyNotice || !v.art || !v.art->panel) {
        return ui::Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("app", "colony {}: notice on entry, code {}", v.colony, code);
    const ui::ColonyPanelTexts& texts = v.art->panel->texts;
    const std::string planet = texts.planet_name(v.art->panel->view);
    std::string line;
    switch (code) {
        case save::kNoticeFounded:
            line = v.text(kEFounded, {std::string_view{planet}});
            break;
        case save::kNoticeConquered:
            line = v.text(kEConquered, {std::string_view{planet}});
            break;
        case save::kNoticeLiberated:
            line = v.text(kELiberated, {std::string_view{planet}});
            break;
        default: {
            sim::QueueHead done = save::queue_item(*v.session.save, v.colony, code);
            done.ship_kind = 0;  // a finished ship is called what its record says, also with the names of a mod
            const std::string item = texts.item_name(done);
            line = v.text(kEItemDone, {std::string_view{planet}, std::string_view{item}});
            break;
        }
    }
    ui::Transition box = notice(v, std::move(line));
    if (auto* screen = dynamic_cast<ui::NoticeBoxScreen*>(box.next.get())) {
        screen->set_on_close([visit] {
            clear_colony_notice(visit->session, visit->colony);
            visit->hold = false;
        });
        if (std::string error; recalculated && load_visit(v, error)) {
            auto art = std::make_shared<ui::ColonyScreenArt>(*v.art);
            art->satellites.clear();
            art->satellite_slot.clear();
            v.art = std::move(art);
            v.hold = true;
            v.show = true;
            v.stale = true;
        }
    }
    return box;
}

// ---- conquered people ----

// The answer about conquered people: annihilate or keep.
void treat_conquered(const VisitPtr& visit, bool annihilate) {
    (void)order(*visit, sim::TreatConquered{.colony = visit->colony, .annihilate = annihilate});
    OPENMOO2_LOG_DEBUG("app", "conquered people of colony {}: annihilate={}", visit->colony, annihilate);
    visit->stale = true;
}

// Governments that kill nobody are not asked: their conquered people become citizens.
// `then` follows the answer.
ui::Transition ask_conquered(const VisitPtr& visit, const std::function<ui::Transition()>& then) {
    const Visit& v = *visit;
    auto state = save::to_economy_state(*v.session.save, v.session.save_name);
    if (!state) {
        OPENMOO2_LOG_WARN("app", "conquered people: {}", state.error().message);
        return ui::Transition::stay();
    }
    // A government that may not annihilate is not asked.
    if (!sim::may_annihilate(*state, v.session.viewer)) {
        // The program's own order, not a step the player could take back.
        v.session.undo.observe(v.session);
        treat_conquered(visit, false);
        v.session.undo.absorb(v.session, [colony = v.colony](Session& s) {
            (void)issue_command(s, {.player = s.viewer, .order = sim::TreatConquered{.colony = colony}});
        });
        return then();
    }
    return question(
        v, v.text(kEAnnihilateQuestion),
        [visit, then](bool yes) {
            treat_conquered(visit, yes);
            return then();
        },
        ui::help::whole_screen(ui::help::kConqueredPeople, ui::HelpLook::colony));
}

// The screen opens with the question while nobody has answered it and somebody conquered lives here (the original
// counts androids as well).
bool question_on_entry(const Visit& v) {
    const auto& raw = v.session.save->colonies[v.colony].raw;
    if (raw[kColonyConquered] != kConqueredNotAsked) {
        return false;
    }
    return std::ranges::any_of(v.view.pops,
                               [](const sim::PopSight& p) { return p.conquered || p.kind == sim::PopKind::android; });
}

// ---- leaving ----

// An empty slot 0 of the viewer's own colony turns into trade goods (docs/re/build-queue.md).
void fill_empty_slot(Session& s, std::uint16_t colony) {
    if (!s.save || colony >= s.save->colonies.size() || s.save->colonies[colony].raw[kColonyOwner] != s.viewer) {
        return;
    }
    if (colony_word(*s.save, colony, kColonyQueue) != sim::kQueueEmpty) {
        return;
    }
    sim::SetBuildQueue queue{
        .colony = colony, .items = {}, .autobuild = s.save->colonies[colony].raw[kColonyAutobuild] != 0};
    queue.items.fill(sim::kQueueEmpty);
    // The queue is compacted: the first item that is not empty moves to slot 0, else trade goods.
    std::size_t out = 0;
    for (std::size_t k = 0; k < sim::kQueueSlots; ++k) {
        if (const std::int16_t q = colony_word(*s.save, colony, kColonyQueue + 2 * k); q != sim::kQueueEmpty) {
            queue.items[out++] = q;
        }
    }
    if (out == 0) {
        queue.items[0] = sim::kQueueTradeGoods;
    }
    OPENMOO2_LOG_DEBUG("app", "colony {}: empty build list filled, first item {}", colony, queue.items[0]);
    (void)issue_command(s, sim::Command{.player = s.viewer, .order = queue});
}

// Leaving the colony: the colonists in hand work on, and an empty build list is filled.
void tidy_up(Visit& v) {
    hold_colonists(v, std::nullopt);
    // The program's own order, not a step of its own. Taking back an order may empty the list again: once more then.
    v.session.undo.observe(v.session);
    fill_empty_slot(v.session, v.colony);
    v.session.undo.absorb(v.session, [colony = v.colony](Session& s) { fill_empty_slot(s, colony); },
                          {.own = UndoHistory::Own::empty_list, .number = v.colony});
}

// The autobuild switch of the screen.
ui::Transition set_autobuild(const Visit& v, bool autobuild) {
    sim::SetBuildQueue queue{.colony = v.colony, .items = {}, .autobuild = autobuild};
    OPENMOO2_LOG_DEBUG("app", "colony {}: autobuild={}", v.colony, autobuild);
    for (std::size_t k = 0; k < sim::kQueueSlots; ++k) {
        queue.items[k] = colony_word(*v.session.save, v.colony, kColonyQueue + 2 * k);
    }
    (void)order(v, queue);
    return ui::Transition::stay();
}

// The leaders screen on the colony leaders, with this colony's star chosen.
ui::Transition leaders(Visit& v) {
    const save::SaveFile& game = *v.session.save;
    const auto planet = static_cast<std::size_t>(colony_word(game, v.colony, kColonyPlanet));
    v.layout.reset();  // the way back enters the colony screen again
    v.stale = true;
    *v.session.leaders_page = 1;  // the way from a colony always leads to the colony page, which then stays
    return open_or_stay(
        v.session,
        open_leaders_screen(v.session, planet < game.planets.size()
                                           ? std::optional{static_cast<std::int16_t>(game.planets[planet].star)}
                                           : std::nullopt),
        false);
}

}  // namespace

// The colony screen with all its actions; orders only for the viewer's own colony.
Expected<std::unique_ptr<ui::Screen>, std::string> open_colony_screen(Session& session, std::uint16_t colony) {
    OPENMOO2_LOG_SCOPE("app::open_colony_screen", "colony={}", colony);
    if (!session.save || !session.assets || !session.rules) {
        return Unexpected<std::string>{"colony screen: no save, data or rules are loaded"};
    }
    auto visit = std::make_shared<Visit>(Visit{.session = session, .colony = colony});
    if (std::string error; !load_visit(*visit, error)) {
        return Unexpected<std::string>{std::move(error)};
    }
    session.shown_colony = colony;
    auto buy = [&session](std::uint16_t c) { return buy_flow(session, c); };
    auto change = [visit](std::uint16_t c) {
        visit->layout.reset();  // the buildings are placed again after the build screen
        visit->stale = true;
        return open_or_stay(visit->session, open_build_screen(visit->session, c), false);
    };
    auto screen = std::make_unique<ui::ColonyScreen>(visit->view, visit->art, std::move(buy), std::move(change));
    ui::ColonyScreen::Actions actions;
    // Orders only for the viewer's own colony.
    const bool own = session.save->colonies[colony].raw[kColonyOwner] == session.viewer;
    if (own) {
        actions.pick_up = [visit](std::uint16_t, std::uint8_t pop) { return pick_up(*visit, pop); };
        actions.drop = [visit](std::uint16_t, std::int8_t job) { return put_down(visit, visit->colony, job, false); };
        actions.send = [visit](std::uint16_t, std::optional<std::uint16_t> to) { return send_to(visit, to, false); };
        actions.transport = [visit](std::uint16_t, render::Point at) { return choose_target(visit, at); };
        actions.sell = [visit](std::uint16_t, std::uint8_t building, bool satellite) {
            return sell(visit, building, satellite);
        };
        actions.autobuild = [visit](std::uint16_t, bool on) { return set_autobuild(*visit, on); };
        actions.conquered = [visit](std::uint16_t) { return ask_conquered(visit, ui::Transition::stay); };
        actions.leaders = [visit](std::uint16_t) { return leaders(*visit); };
    }
    // What a click on a number, a building or the garrison explains.
    const auto shown = [visit]() {
        return ColonyOnScreen{
            .session = visit->session, .game = visit->game(), .colony = visit->colony, .panel = *visit->art->panel};
    };
    actions.number = [shown](std::uint16_t, ui::ColonyNumber n) { return colony_number_box(shown(), n); };
    actions.describe = [shown](std::uint16_t, std::uint8_t building) { return building_box(shown(), building); };
    actions.garrison = [shown](std::uint16_t) { return garrison_box(shown()); };
    // Only a change from colony to colony is noted in the star, not the way in from another screen
    // (docs/re/formats/save.md `last_colony`).
    actions.go_to = [&session](std::uint16_t, std::uint16_t to) {
        note_colony_opened(session, to);
        OPENMOO2_LOG_DEBUG("app", "colony screen: from colony to colony {}", to);
        return open_or_stay(session, open_colony_screen(session, to), true);
    };
    actions.next = [&session](std::uint16_t from, bool forward) {
        const std::uint16_t to = save::next_colony_of_owner(*session.save, from, forward);
        if (to == from) {
            return ui::Transition::stay();
        }
        note_colony_opened(session, to);
        return open_or_stay(session, open_colony_screen(session, to), true);
    };
    screen->set_actions(std::move(actions));
    screen->set_enter_clicks(session.program_is_classic());
    if (own) {
        screen->set_opening([visit] {
            return question_on_entry(*visit) ? ask_conquered(visit, [visit] { return entry_notice(visit, true); })
                                             : entry_notice(visit, false);
        });
    }
    screen->set_close_handler([visit](std::uint16_t) { tidy_up(*visit); });
    // The screen is rebuilt from the game after every command.
    screen->set_refresh([visit]() -> std::optional<ui::ColonyScreen::Update> {
        if (visit->show) {
            visit->show = false;
            return ui::ColonyScreen::Update{.view = visit->view, .art = visit->art};
        }
        if (visit->hold || (visit->seen == visit->session.revision && !visit->stale) || !visit->session.save ||
            !visit->session.assets) {
            return std::nullopt;
        }
        if (std::string error; !load_visit(*visit, error)) {
            OPENMOO2_LOG_WARN("app", "colony screen: {}", error);
            visit->seen = visit->session.revision;
            visit->stale = false;
            return std::nullopt;
        }
        return ui::ColonyScreen::Update{.view = visit->view, .art = visit->art};
    });
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

}  // namespace openmoo2::app
