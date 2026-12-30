// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Talks of two humans at one computer (docs/re/hotseat.md "Talks of two humans", #291): the scene of the audience with
// the sides changed for the answer.
#include <array>
#include <format>
#include <map>
#include <utility>
#include <variant>

#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/human_answer_screen.hpp"
#include "openmoo2/ui/planet_words.hpp"
#include "shown_names.hpp"
#include "switch_asks.hpp"

namespace openmoo2::app {

bool system_question_side_fixed(const Session& session) {
    return rule_option_on(session, "fix.ui.system_question_side");
}

// See hotseat.hpp: the live colonies on purpose, not what is kept for the others (save/before_orders.hpp).
int offered_colonists(const save::SaveFile& game, std::size_t owner, std::size_t star) {
    int out = 0;
    if (star >= game.stars.size()) {
        return out;
    }
    for (const std::uint16_t p : game.stars[star].orbit) {
        const std::size_t colony = p < game.planets.size() ? game.planets[p].colony : game.colonies.size();
        out += colony < game.colonies.size() && game.colonies[colony].owner == owner
                   ? int{game.colonies[colony].population}
                   : 0;
    }
    return out;
}

namespace {

// JIMTEXT2 messages; codes: 0x80 the one who speaks, 0x81 a star, 0x82 a number, 0x83 a technology, 0x84 a third
// empire.
constexpr std::size_t kHeader = 67, kSurrendered = 13, kWar = 14, kGiftTribute = 15, kGiftTech = 16, kGiftStar = 17,
                      kGiftMoney = 18, kFirstDemand = 19, kDemandTribute = 22, kDemandSpies = 23, kDemandTech = 24,
                      kDemandStar = 25, kDemandFleet = 26;
constexpr std::size_t kAnswerHeading = 74, kAccept = 79, kReject = 80, kBetter = 82, kCancel = 46;  // JIMTEXT
constexpr std::size_t kAcceptHeading = 9, kPickWanted = 4, kWouldLike = 48, kNeedsBetter = 51;      // JIMTEXT2
constexpr std::size_t kDemandHeading = 0;                                                           // JIMTEXT2
constexpr std::size_t kSystemHeading = 75, kSystemQuestion = 78;                                    // JIMTEXT
constexpr std::size_t kColonists = 56, kHomeworld = 57, kStarSystem = 58;                           // JIMTEXT2
constexpr std::size_t kFirstAppName = 83;

// Per kind of treaty: the question and the notice of its end.
struct TreatyTexts {
    std::size_t question = 0, ended = 0;
};
TreatyTexts treaty_texts(int kind) {
    switch (kind) {
        case 1:
            return {45, 30};
        case 2:
            return {46, 31};
        case 3:
            return {66, 0};
        case 7:
            return {42, 27};
        case 8:
            return {43, 28};
        default:
            return {44, 29};
    }
}

// A JIMTEXT2 message with its codes filled in; "" (logged) when missing.
std::string filled(Session& session, std::size_t number, const std::map<int, std::string>& values) {
    auto text = session.assets->language_message("JIMTEXT2.LBX", number);
    if (!text) {
        OPENMOO2_LOG_WARN("app", "talk of two humans: {}", text.error());
        return {};
    }
    std::string out;
    for (const char c : *text) {
        const int code = static_cast<unsigned char>(c);
        if (const auto it = values.find(code); it != values.end()) {
            out += it->second;
        } else if (code < 0x80 || code > 0x9F) {
            out += c;
        }
    }
    return out;
}

// Whether the empire is a living human of a hot seat.
bool is_human_seat(const Session& session, std::size_t empire) {
    if (!hotseat_game(session)) {
        return false;
    }
    for (const save::Seat& seat : save::living_seats(*session.save)) {
        if (seat.empire == empire) {
            return true;
        }
    }
    return false;
}

std::string leader_of(const Session& session, std::size_t empire) {
    return empire < session.save->players.size() ? session.save->players[empire].leader : std::string{};
}

std::string technology(Session& session, std::size_t app) {
    auto names = session.assets->shown_tech_names();
    return names && kFirstAppName + app < (*names)->size() ? (**names)[kFirstAppName + app] : std::string{};
}

std::string star(const Session& session, std::size_t number) {
    return number < session.save->stars.size() ? session.save->stars[number].name : std::string{};
}

constexpr std::uint8_t kSystemDemand = 7;  // sim::Demand::kind

// The question about the system `number` of `owner`, which he offers or is to give (the original's 0x1CA7C, 0xE5B69,
// 0x1C8D9).
ui::AudienceSystem describe_system(Session& session, std::size_t owner, std::size_t number) {
    constexpr std::size_t kCapitalFlag = 0x13F;  // colony byte: the capital stands here
    const auto jim = [&](std::size_t n) {
        auto text = session.assets->language_message("JIMTEXT.LBX", n);
        return text ? *text : std::string{};
    };
    ui::AudienceSystem out{.name = filled(session, kStarSystem, {{0x81, star(session, number)}}),
                           .heading = jim(kSystemHeading),
                           .accept = jim(kAccept),
                           .reject = jim(kReject),
                           .question = jim(kSystemQuestion)};
    const save::SaveFile& game = *session.save;
    const auto strings = session.assets->e_strings();
    const auto word = [&](const auto& table, std::size_t value) -> std::string {
        if (!strings || value >= table.size()) {
            return {};
        }
        auto text = (*strings)->at(table[value]);
        return text ? std::string{*text} : std::string{};
    };
    if (number < game.stars.size()) {
        for (const std::uint16_t p : game.stars[number].orbit) {
            if (p >= game.planets.size() || game.planets[p].colony >= game.colonies.size()) {
                continue;
            }
            const save::Planet& planet = game.planets[p];
            const save::Colony& colony = game.colonies[planet.colony];
            if (colony.owner != owner) {
                continue;
            }
            std::string line =
                word(ui::kPlanetSizeWords, planet.size) + ", " + word(ui::kPlanetClimateWords, planet.type);
            if (colony.raw[kCapitalFlag] != 0) {
                out.home = true;
                line += filled(session, kHomeworld, {});
            }
            out.planets.push_back(std::move(line));
        }
    }
    out.colonists = filled(session, kColonists, {{0x82, std::to_string(offered_colonists(game, owner, number))}});
    return out;
}

struct Shown {
    std::string text{};
    bool asks = false;  // the human answers yes or no
};

// What the human on the other side reads.
Shown shown_to_other(Session& session, const sim::Command& command) {
    std::map<int, std::string> v{{0x80, leader_of(session, command.player)}};
    if (const auto* o = std::get_if<sim::ProposeTreaty>(&command.order)) {
        return {filled(session, treaty_texts(o->kind).question, v), o->pay_kind == 0};
    }
    if (const auto* o = std::get_if<sim::ExchangeTech>(&command.order)) {
        v[0x85] = technology(session, o->take);
        return {filled(session, kWouldLike, v), false};
    }
    if (const auto* o = std::get_if<sim::BreakTreaty>(&command.order)) {
        return {filled(session, treaty_texts(o->which).ended, v), false};
    }
    if (std::holds_alternative<sim::DeclareWar>(command.order)) {
        return {filled(session, kWar, v), false};
    }
    if (std::holds_alternative<sim::Surrender>(command.order)) {
        return {filled(session, kSurrendered, v), false};
    }
    if (const auto* o = std::get_if<sim::OfferGift>(&command.order)) {
        const auto amount = static_cast<std::size_t>(o->amount);
        v[0x81] = star(session, amount);
        v[0x82] = std::to_string(o->kind <= 1 ? 5 * (o->kind + 1) : o->amount);
        v[0x83] = technology(session, amount);
        const std::size_t number = o->kind <= 1   ? kGiftTribute
                                   : o->kind == 2 ? kGiftTech
                                   : o->kind == 3 ? kGiftStar
                                                  : kGiftMoney;
        return {filled(session, number, v), false};
    }
    if (const auto* o = std::get_if<sim::Demand>(&command.order)) {
        v[0x81] = star(session, o->target);
        v[0x82] = std::to_string(o->kind == 3 ? 5 : 10);
        v[0x83] = technology(session, o->target);
        v[0x84] = leader_of(session, o->target);
        constexpr std::array<std::size_t, 9> kNumbers{kFirstDemand,   kFirstDemand + 1, kFirstDemand + 2,
                                                      kDemandTribute, kDemandTribute,   kDemandSpies,
                                                      kDemandTech,    kDemandStar,      kDemandFleet};
        return {o->kind < kNumbers.size() ? filled(session, kNumbers[o->kind], v) : std::string{}, true};
    }
    return {};
}

// The audience art with the header naming the other human.
Expected<std::shared_ptr<const ui::AudienceArt>, std::string> with_header(Session& session, std::size_t other,
                                                                          const ui::AudienceArt& art) {
    auto own = std::make_shared<ui::AudienceArt>(art);
    own->header = filled(session, kHeader, {{0x80, leader_of(session, other)}, {0x82, std::to_string(other + 1)}});
    return std::shared_ptr<const ui::AudienceArt>{std::move(own)};
}

// The scene in which `other` hears the human `speaker`: his ambassador, and his name at the top.
struct SpokenTo {
    sim::AudienceView view{};
    std::shared_ptr<ui::AudienceArt> art{};
};
Expected<SpokenTo, std::string> scene_of(Session& session, std::size_t other, std::size_t speaker) {
    auto view = save::to_audience_view(*session.save, static_cast<sim::PlayerId>(other), speaker, *play_rules(session),
                                       session.save_name, session_view_options(session));
    if (!view) {
        return Unexpected<std::string>{view.error().message};
    }
    view->talks = true;
    show_names(session, *view);
    auto art = ui::load_audience_art(*session.assets, *view);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto own = std::make_shared<ui::AudienceArt>(**art);
    own->header = filled(session, kHeader, {{0x80, leader_of(session, speaker)}, {0x82, std::to_string(speaker + 1)}});
    return SpokenTo{.view = std::move(*view), .art = std::move(own)};
}

// The map of the stars for a question about a system: that of the one who asks, as in the original (#2068).
std::vector<sim::AudienceStarDot> stars_of_asker(Session& session, std::size_t speaker, std::size_t other) {
    const auto rules = play_rules(session);
    auto view = save::to_audience_view(*session.save, static_cast<sim::PlayerId>(speaker), other, *rules,
                                       session.save_name, session_view_options(session));
    const auto error =
        view ? save::add_system_offers(*view, *session.save, *rules, session.save_name, session_view_options(session))
             : std::optional{view.error()};
    if (error) {
        OPENMOO2_LOG_WARN("app", "talk of two humans: no stars for the map: {}", error->message);
        return {};
    }
    return std::move(view->star_dots);
}

// Whether the one who proposes has anything a better offer could add (0x1B35A): a system, a technology of use to the
// other or money. Without it the other human can only accept or reject.
bool can_offer_more(Session& session, std::size_t speaker, std::size_t other) {
    const auto rules = play_rules(session);
    auto view = save::to_audience_view(*session.save, static_cast<sim::PlayerId>(speaker), other, *rules,
                                       session.save_name, session_view_options(session));
    if (!view) {
        OPENMOO2_LOG_WARN("app", "talk of two humans: what empire {} can add is not known: {}", speaker,
                          view.error().message);
        return true;
    }
    if (const auto error =
            save::add_system_offers(*view, *session.save, *rules, session.save_name, session_view_options(session))) {
        OPENMOO2_LOG_WARN("app", "talk of two humans: the systems of empire {} are not known: {}", speaker,
                          error->message);
        return true;
    }
    OPENMOO2_LOG_DEBUG("app", "talk of two humans: empire {} could add {} systems, {} technologies, money {}", speaker,
                       view->offers.gift_systems.size(), view->offers.gift_techs.size(), view->offers.gift[4]);
    return !view->offers.gift_systems.empty() || !view->offers.gift_techs.empty() || view->offers.gift[4];
}

// The scene as the human `other` sees it: the ambassador of the one who speaks, the order as a text, his answers.
Expected<std::unique_ptr<ui::Screen>, std::string> other_side(Session& session, std::size_t other,
                                                              const sim::Command& command,
                                                              const std::vector<std::uint16_t>& choices,
                                                              render::Point pointer, ui::HumanAnswer answered) {
    Shown shown = shown_to_other(session, command);
    auto scene = scene_of(session, other, command.player);
    if (!scene) {
        return Unexpected<std::string>{scene.error()};
    }
    const std::shared_ptr<ui::AudienceArt> own = std::move(scene->art);
    own->counter_menu = {};
    const auto jim = [&](std::size_t n) -> Expected<std::string, std::string> {
        auto text = session.assets->language_message("JIMTEXT.LBX", n);
        if (!text) {
            return Unexpected<std::string>{text.error()};
        }
        return *text;
    };
    const auto exchange = std::get_if<sim::ExchangeTech>(&command.order);
    const auto proposal = std::get_if<sim::ProposeTreaty>(&command.order);
    const bool pays = proposal != nullptr && proposal->pay_kind != 0;
    if (shown.asks) {  // accept or reject; a proposal lets him ask for more, a demand has a heading of its own
        std::vector<std::size_t> answers{kAccept, kReject};
        if (proposal != nullptr && can_offer_more(session, command.player, other)) {
            answers.push_back(kBetter);
        }
        for (const std::size_t n : answers) {
            auto text = jim(n);
            if (!text) {
                return Unexpected<std::string>{text.error()};
            }
            own->counter_menu.entries.push_back(*text);
        }
        auto heading = proposal != nullptr ? jim(kAnswerHeading)
                                           : Expected<std::string, std::string>{filled(session, kDemandHeading, {})};
        if (!heading) {
            return Unexpected<std::string>{heading.error()};
        }
        own->counter_menu.heading = *heading;
    } else if (pays) {  // the offer he is asked to take, which stays under the words about a better offer
        auto cancel = jim(kCancel);
        if (!cancel) {
            return Unexpected<std::string>{cancel.error()};
        }
        own->counter_menu.heading = filled(session, kAcceptHeading, {});
        own->counter_menu.entries.push_back("  " + (proposal->pay_kind == 1
                                                        ? std::format("{} BC", proposal->pay_value)
                                                        : technology(session, proposal->pay_value)));
        own->counter_menu.entries.push_back(*cancel);
        shown.text = filled(session, kNeedsBetter, {{0x80, leader_of(session, other)}});
    } else if (exchange != nullptr) {  // what he wants for it: a technology of the asker's
        auto cancel = jim(kCancel);
        if (!cancel) {
            return Unexpected<std::string>{cancel.error()};
        }
        own->counter_menu.heading = filled(session, kPickWanted, {});
        for (const std::uint16_t app : choices) {
            own->counter_menu.entries.push_back("  " + technology(session, app));
        }
        own->counter_menu.entries.push_back(*cancel);
    }
    // The demand of a system shows it, with the map (0x1B3B5; seen in the original on 2026-12-30, #2068).
    const auto demand = std::get_if<sim::Demand>(&command.order);
    const bool of_system = demand != nullptr && demand->kind == kSystemDemand;
    ui::AudienceSystem system;
    if (of_system) {
        scene->view.star_dots = stars_of_asker(session, command.player, other);
        system = describe_system(session, other, demand->target);
        own->counter_menu.heading = system.heading;  // that of an offered system, not of the other demands
    }
    auto screen = std::make_unique<ui::HumanAnswerScreen>(std::move(scene->view), own, shown.text, pointer,
                                                          std::move(answered), exchange != nullptr);
    if (of_system) {
        screen->show_system(std::move(system));
    }
    screen->hold(std::make_shared<AnswersInTalk>(session, other));
    screen->set_own_pictures(own_pictures(session, OwnPicture::audience));
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

}  // namespace

// The audience scene of two humans; unchanged for a computer player.
Expected<std::shared_ptr<const ui::AudienceArt>, std::string> talk_art(Session& session, std::size_t other,
                                                                       std::shared_ptr<const ui::AudienceArt> art) {
    if (!is_human_seat(session, other)) {
        return art;
    }
    return with_header(session, other, *art);
}

// Which entries the menu offers between two humans.
void limit_talk(const Session& session, std::size_t other, sim::AudienceView& view) {
    if (is_human_seat(session, other)) {
        // The exchange of two humans needs a technology each may take (hypothesis: the computer player's test).
        view.enabled[static_cast<std::size_t>(sim::AudienceEntry::exchange_tech)] =
            view.enabled[static_cast<std::size_t>(sim::AudienceEntry::demand)] && !view.offers.demand_techs.empty() &&
            !view.offers.gift_techs.empty();
        view.offers.exchange.clear();  // the lists the computer player's answer builds are not used
    }
}

// The audience's scene opens, with a human or a computer player: its draws from the game's generator.
void begin_talk(Session& session, std::size_t other) {
    note_campaign_talk(session, static_cast<int>(other));
    (void)issue_command(session, {.player = session.viewer,
                                  .order = sim::TalkScene{.other = static_cast<std::uint8_t>(other), .opens = true}});
}

// How the scene asks the other human and describes a system.
void set_talk_handlers(Session& session, std::size_t other, ui::AudienceHandlers& handlers) {
    if (!is_human_seat(session, other)) {
        return;
    }
    handlers.ask_human = [&session, other](const sim::Command& command, const std::vector<std::uint16_t>& choices,
                                           render::Point pointer,
                                           ui::HumanAnswer answered) -> std::unique_ptr<ui::Screen> {
        OPENMOO2_LOG_DEBUG("app", "talk of two humans: player {} asks player {}", session.viewer, other);
        auto screen = other_side(session, other, command, choices, pointer, std::move(answered));
        if (!screen) {
            OPENMOO2_LOG_WARN("app", "talk of two humans: {}", screen.error());
            return nullptr;
        }
        return std::move(*screen);
    };
    handlers.sides_changed = [&session, other] {
        sim::Rng rng(session.save->header.rng_seed);  // a copy tells now what the order draws
        rng.set_log(nullptr);
        (void)issue_command(
            session, {.player = session.viewer, .order = sim::TalkScene{.other = static_cast<std::uint8_t>(other)}});
        return sim::draw_hostile_theme(rng);
    };
    handlers.other_answers = [&session, other]() -> std::shared_ptr<void> {
        return std::make_shared<AnswersInTalk>(session, other);
    };
    handlers.describe_system = [&session, other](std::int32_t number) {
        ui::AudienceSystem out = describe_system(session, session.viewer, static_cast<std::size_t>(number));
        if (system_question_side_fixed(session)) {
            auto scene = scene_of(session, other, session.viewer);
            if (scene) {
                out.asks = std::move(scene->art);
                out.asks_colour = scene->view.colour;
            } else {
                OPENMOO2_LOG_WARN("app", "question about a system: {}", scene.error());
            }
        }
        return out;
    };
}

}  // namespace openmoo2::app
