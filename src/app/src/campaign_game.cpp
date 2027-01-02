// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The flow of a campaign (campaign_game.hpp): list, start, end of a turn, end of a map, save and load.
#include "openmoo2/app/campaign_game.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <system_error>
#include <utility>

#include "campaign_boxes.hpp"
#include "campaign_drop.hpp"
#include "campaign_leaders.hpp"
#include "campaign_runs.hpp"
#include "campaign_script.hpp"
#include "campaign_start.hpp"
#include "campaign_talk.hpp"
#include "game_inputs.hpp"
#include "home_star.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_editor.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/own_files.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/campaign/card.hpp"
#include "openmoo2/campaign/research.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/editor/work.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/room_screen.hpp"
#include "openmoo2/ui/titled_box.hpp"
#include "openmoo2/ui/tutorial_layer.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace {

constexpr std::int64_t kStartStardate = 35000;

bool is_classic(const Session& session) {
    return session.program_is_classic();
}

// The seed of a run without --seed.
std::uint32_t clock_seed() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

// The next station of a run: a map begins, an ending is told. For the callbacks after a map.
ui::Transition enter(Session& session, const std::shared_ptr<const campaign::Package>& package,
                     const campaign::Run& run) {
    if (!session.enter_station) {
        return ui::Transition::stay();
    }
    auto next = session.enter_station(package, run);
    return next ? std::move(*next) : stop_campaign_with(session, next.error());
}

// Behind the briefing and the talks of the start: what their answers did, one box after the other, then the name of the
// home star. An answer can end the map, too.
ui::Transition after_start(Session& session, ui::GalaxyMapScreen& map) {
    session.open_window.reset();  // the one before is closed: read
    refresh_map_view(session, map);
    if (campaign_map_ended(session)) {
        arm_campaign_end(session, map);
    } else if (!session.pending_reports.empty()) {
        map.set_start_prompt([&session](ui::GalaxyMapScreen& self) {
            OpenWindow before = before_window(session);  // a save made while it is open lets it come again (#2362)
            ui::Transition report = next_turn_report(session);
            window_opened(session, std::move(before));
            self.set_start_prompt([&session](ui::GalaxyMapScreen& again) { return after_start(session, again); });
            return report;
        });
    } else {
        ask_loaded_home_star_name(session, map);
    }
    return ui::Transition::stay();
}

// Briefing over the new map, then the name of the home star, as every new game asks it.
void arm_briefing(Session& session, ui::Screen& map) {
    auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(&map);
    if (galaxy == nullptr || !session.campaign) {
        return;
    }
    galaxy->set_start_prompt([&session](ui::GalaxyMapScreen& self) {
        self.set_turn_picture(false);
        return show_scenes_before_briefing(session, [&session, &self] {
            return show_campaign_boxes(session, briefing_boxes(session, *session.campaign), [&session, &self] {
                return show_waiting_scenes(session, [&session, &self] { return after_start(session, self); });
            });
        });
    });
}

// The rules of a map; the ships have their names in the player's language.
sim::Mission rules_of_map(const Session& session, const campaign::Package& package, const campaign::Map& map,
                          campaign::Level level) {
    sim::Mission out = campaign::make_mission(package.campaign, map, level);
    for (std::size_t i = 0; i < out.designs.size() && i < map.designs.size(); ++i) {
        out.designs[i].name = campaign_field_text(session, package, map.designs[i].name, sim::kDesignNameMax);
    }
    return out;
}

// The names of places that are wider than the game's own prompt lets a star's name be (docs/re/new-game.md): there a
// letter is taken while the text before it is at most 112 pixels wide. One sentence per mistake, empty = all fit.
std::string wide_names(const Session& session, const campaign::Package& package) {
    auto fonts = session.assets ? session.assets->fonts() : Unexpected<std::string>{std::string{"no data is open"}};
    if (!fonts) {
        OPENMOO2_LOG_WARN("app", "campaign: the names of places are not measured: {}", fonts.error());
        return {};
    }
    constexpr std::int32_t kWidest = 112;
    constexpr std::size_t kNameFont = 3;
    render::TextStyle style;
    style.font = kNameFont;
    std::vector<campaign::Problem> out;
    std::set<std::string_view> seen;
    for (const campaign::Station& s : package.campaign.stations) {
        for (const campaign::Place& p : s.map.places) {
            if (out.size() >= campaign::kMaxProblems || !seen.insert(p.name).second) {
                continue;
            }
            for (const std::string& language : package.campaign.languages) {
                if (p.name.empty() || !package.texts.has(p.name, language)) {
                    continue;
                }
                const std::string name = render::utf8_to_font_text(package.texts.find(p.name, language));
                const std::string_view before = std::string_view{name}.substr(0, name.empty() ? 0 : name.size() - 1);
                if (const std::int32_t width = render::text_width(**fonts, style, before); width > kWidest) {
                    out.push_back(
                        {.file = std::format("text/{}.json", language),
                         .line = package.texts.line(p.name, language),
                         .station = s.id,
                         .text = std::format("the name of the place {} ({}) is too wide for a star: take a shorter "
                                             "one or narrower letters ({} pixels before its last letter, {} are "
                                             "allowed)",
                                             p.id, p.name, width, kWidest),
                         .text_de = std::format("der Name des Ortes {} ({}) ist zu breit für einen Stern: Nimm einen "
                                                "kürzeren oder schmalere Buchstaben ({} Bildpunkte vor dem letzten "
                                                "Buchstaben, erlaubt sind {})",
                                                p.id, p.name, width, kWidest)});
                }
            }
        }
    }
    return campaign::sentences_of(out, session.language == Language::german);
}

// The pages of guides that no box can hold (#1088), measured as the author wrote them: a name in braces counts as its
// braces do. One sentence per mistake, empty = all fit.
std::string long_pages(const Session& session, const campaign::Package& package) {
    auto art = session.assets ? ui::load_metal_art(*session.assets)
                              : Expected<std::shared_ptr<const ui::MetalArt>, std::string>{
                                    Unexpected<std::string>{std::string{"no data is open"}}};
    if (!art) {
        OPENMOO2_LOG_WARN("app", "campaign: the pages of its guides are not measured: {}", art.error());
        return {};
    }
    std::vector<campaign::Problem> out;
    std::set<std::string> seen;
    const auto measure = [&](const std::string& key, const std::string& station) {
        if (key.empty() || out.size() >= campaign::kMaxProblems || !seen.insert(key).second) {
            return;
        }
        for (const std::string& language : package.campaign.languages) {
            if (package.texts.has(key, language) && !ui::tutorial_text_fits(**art, package.texts.find(key, language))) {
                out.push_back({.file = std::format("text/{}.json", language),
                               .line = package.texts.line(key, language),
                               .station = station,
                               .text = std::format("the text {} is too long for the box of the guide, which holds {} "
                                                   "lines: use a second page",
                                                   key, ui::kTutorialLines),
                               .text_de = std::format("der Text {} ist zu lang für das Feld der Anleitung, das {} "
                                                      "Zeilen fasst: Nimm eine zweite Seite",
                                                      key, ui::kTutorialLines)});
            }
        }
    };
    for (const campaign::Station& s : package.campaign.stations) {
        for (const campaign::GuideStep& step : s.map.guide.steps) {
            for (const std::string& page : step.pages) {
                measure(page, s.id);
                measure(page + std::string{campaign::kLightText}, s.id);
            }
            for (const campaign::GuidePlace& place : step.way) {
                measure(place.text, s.id);
                measure(place.text + std::string{campaign::kLightText}, s.id);
            }
        }
    }
    return campaign::sentences_of(out, session.language == Language::german);
}

// Why the script of a campaign does not start, as its author reads it; empty = it does, or there is none. Asked before
// anything is told: else a story before the first map is told for nothing.
std::string script_that_cannot_start(const Session& session, const campaign::Package& package, campaign::Level level) {
    campaign::Run run = campaign::start_run(package, level, 0);
    const std::vector<const campaign::Station*> maps = campaign::first_maps(package.campaign, run.station);
    if (campaign::script_of(package) == nullptr || maps.empty()) {
        return {};
    }
    run.station = maps.front()->id;
    const sim::Mission mission = campaign::make_mission(package.campaign, maps.front()->map, level);
    sim::MissionState state = campaign::start_map(run, mission);
    campaign::ScriptRun script_run{.mark = campaign::script_mark(package)};
    const campaign::MapScript script({.package = package,
                                      .station = *maps.front(),
                                      .mission = mission,
                                      .level = level,
                                      .mode = session.program_is_classic() ? GameMode::classic : GameMode::remake},
                                     state, script_run);
    return script.start_fault();
}

// For the author: names of his own for those who speak in a room that take more than one row (#1937), measured as he
// wrote them. The game can show them, so they are only written down.
void log_wide_speakers(const Session& session, const campaign::Package& package) {
    const auto fonts =
        session.assets ? session.assets->fonts() : Unexpected<std::string>{std::string{"no data is open"}};
    if (!fonts) {
        return;
    }
    std::set<std::pair<std::string, bool>> seen;
    const auto measure = [&](const campaign::Speaker& by, const campaign::Room& room) {
        const bool portrait = room.kind == campaign::RoomKind::leader;
        if (by.name.empty() || room.kind == campaign::RoomKind::box || !seen.insert({by.name, portrait}).second) {
            return;
        }
        for (const std::string& language : package.campaign.languages) {
            if (package.texts.has(by.name, language) &&
                !ui::speaker_fits(**fonts, portrait,
                                  render::utf8_to_font_text(package.texts.find(by.name, language)))) {
                OPENMOO2_LOG_WARN("app",
                                  "campaign {}: text/{}.json, line {}: the name {} of somebody who speaks takes more "
                                  "than one row, so it stands before the words: take a shorter one",
                                  package.campaign.id, language, package.texts.line(by.name, language), by.name);
            }
        }
    };
    for (const campaign::Scene& scene : package.campaign.scenes) {
        for (const campaign::TalkLine& line : scene.talk) {
            measure(line.by, scene.room);
        }
    }
    for (const campaign::Station& s : package.campaign.stations) {
        for (const campaign::Step& step : s.sequence.steps) {
            measure(step.by, step.room);
        }
    }
}

}  // namespace

std::string without_room(const Session& session, const campaign::Package& package) {
    std::string out = wide_names(session, package);
    const std::string pages = long_pages(session, package);
    if (!out.empty() && !pages.empty()) {
        out += '\n';
    }
    return out + pages;
}

namespace {

// Writes the author's names of the places into their stars, in the player's language; whether there was one.
bool name_places(const Session& session, const campaign::Package& package, const campaign::Map& map,
                 sim::TurnState& game) {
    bool named = false;
    for (const campaign::Place& p : map.places) {
        if (p.name.empty()) {
            continue;
        }
        const std::string name = campaign_field_text(session, package, p.name, sim::kStarNameMax);
        for (std::size_t k = 0; k <= sim::kStarNameMax; ++k) {  // the field with its end
            game.stars.w8(p.star, static_cast<int>(k), k < name.size() ? static_cast<unsigned char>(name[k]) : 0);
        }
        named = true;
    }
    return named;
}

// The orders of the campaign in the journal of the game, beside the player's.
void note_orders(Session& session, std::int64_t stardate, const sim::MissionStep& step) {
    for (const std::string& order : step.journal) {
        std::ranges::move(save::journal_lines(stardate, order), std::back_inserter(session.journal));
    }
}

// Why the galaxy is not the one this map needs; empty = it is. The log has its fingerprints, for the author.
std::string wrong_galaxy(const Session& session, const campaign::Station& station, const sim::TurnState& state) {
    if (const std::string error =
            campaign::check_places(station.map, state.num_stars, session.language == Language::german);
        !error.empty()) {
        return std::format("Station {}: {}", station.id, error);
    }
    // The author's places are star numbers: another galaxy would put the goals somewhere else.
    const std::string fingerprint = campaign::map_fingerprint(state);
    OPENMOO2_LOG_INFO("app", "campaign map {}: fingerprint {}, without the home planets {}", station.id, fingerprint,
                      campaign::map_fingerprint(state, campaign::FingerprintKind::without_homes));
    if (station.map.fingerprint.empty() || campaign::has_fingerprint(state, station.map.fingerprint)) {
        return {};
    }
    if (session.rules && session.rules.identity().own) {
        return campaign_words(session,
                              "You play with rule tables of your own. With them another galaxy comes out than this "
                              "campaign needs, so the map cannot be played. Start the game without them.",
                              "Du spielst mit eigenen Regeltabellen. Damit entsteht eine andere Galaxie, als diese "
                              "Kampagne sie braucht, und die Karte ist nicht spielbar. Starte das Spiel ohne sie.");
    }
    if (campaign::fingerprint_kind(station.map.fingerprint) == campaign::FingerprintKind::without_homes) {
        return campaign_words(session,
                              "With this race another galaxy comes out than this campaign needs, so the map cannot be "
                              "played. Please choose another race. If it is the same with every race, your version of "
                              "the game or of the game data is the reason.",
                              "Mit diesem Volk entsteht eine andere Galaxie, als diese Kampagne sie braucht, und die "
                              "Karte ist nicht spielbar. Bitte wähle ein anderes Volk. Ist es mit jedem Volk so, liegt "
                              "es an deiner Version des Spiels oder der Spieldaten.");
    }
    return campaign_words(session,
                          "With your version of the game or of the game data another galaxy comes out than this "
                          "campaign needs. The map cannot be played.",
                          "Mit deiner Version des Spiels oder der Spieldaten entsteht eine andere Galaxie, als diese "
                          "Kampagne sie braucht. Die Karte ist nicht spielbar.");
}

// The new game of the run's station; `prepare` gets it before anybody sees it, and its error ends the start there.
Expected<std::unique_ptr<ui::Screen>, std::string> generate_map(const Options& options, Session& session,
                                                                const campaign::Package& package,
                                                                const campaign::Run& run, const CampaignSeat& seat,
                                                                const PrepareCampaign& prepare) {
    const campaign::Campaign& c = package.campaign;
    const campaign::Station& station = *c.station(run.station);
    Options own = options;
    own.seed = campaign::map_seed(run, station);
    if (c.saving == campaign::Saving::never) {
        own.save_to.clear();
    }
    session.new_game_rule_options = campaign::options_for(c, station.map);
    session.new_game_mods = {};  // as in start_campaign(), for every further map
    const NewGameChoices human{.race = static_cast<std::uint8_t>(c.race),
                               .ruler_name = seat.ruler,
                               .banner = static_cast<std::uint8_t>(seat.banner),
                               .custom_picks = c.own_picks,
                               .custom_name = seat.race_name,
                               .names_unknown = seat.names_unknown};
    return start_new_game(own, session, campaign_map_settings(session, package, station.map, run.level, seat.banner),
                          std::span{&human, 1}, prepare);
}

// The maps behind the first one that have stars of their own and can still be reached.
std::vector<std::string> later_maps(const campaign::Package& package, const campaign::Run& run) {
    std::vector<std::string> out;
    std::set<std::string> seen{run.station};
    std::vector<std::string> open{run.station};
    while (!open.empty()) {
        const campaign::Station* const at = package.campaign.station(open.back());
        open.pop_back();
        if (at == nullptr) {
            continue;
        }
        if (at->map.seed && at->id != run.station) {
            out.push_back(at->id);
        }
        for (const campaign::Way& way : campaign::ways_of(*at)) {
            if (seen.emplace(way.to).second) {
                open.emplace_back(way.to);
            }
        }
    }
    return out;
}

// Before a campaign begins: whether a later map comes out as it must with this race. Else the campaign would end after
// a victory, hours later. Nothing of it is kept. The error is a sentence.
std::string look_at_later_map(const Options& options, Session& session, const campaign::Package& package,
                              campaign::Run run, const CampaignSeat& seat, const std::string& id) {
    run.station = id;
    bool looked = false;
    std::string error;
    const auto map =
        generate_map(options, session, package, run, seat, [&](save::SaveFile& game) -> PrepareCampaign::result_type {
            const auto state = save::to_turn_state(game, "new game");
            looked = true;
            error = state ? wrong_galaxy(session, *package.campaign.station(id), *state) : state.error().message;
            return Unexpected<std::string>{std::string{"it was only looked at"}};
        });
    if (!looked && !map) {
        error = map.error();
    }
    if (!error.empty()) {
        OPENMOO2_LOG_WARN("app", "campaign {}: the later map {} cannot be played", package.campaign.id, id);
    }
    return error;
}

// The same for many maps, a few at every step of the clock, with the number of those that are done: 200 large ones
// take seconds. Escape and CLOSE lead to the main menu.
class LaterMapsScreen final : public ui::Screen {
public:
    using Look = std::function<std::string(std::size_t map)>;
    using Then = std::function<ui::Transition(const std::string& error)>;
    LaterMapsScreen(Session& session, std::shared_ptr<const ui::NoticeBoxArt> art,
                    std::shared_ptr<const render::FontSet> fonts, std::size_t maps, Look look, Then then)
        : session_(session),
          art_(std::move(art)),
          fonts_(std::move(fonts)),
          maps_(maps),
          look_(std::move(look)),
          then_(std::move(then)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "campaign-maps"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    ui::Transition handle(const ui::InputEvent& e) override {
        const bool escape = e.type == ui::InputEvent::Type::key_down && e.key == ui::Key::escape;
        const bool click = e.type == ui::InputEvent::Type::mouse_down && e.button == ui::MouseButton::left &&
                           close_field().contains(e.pos);
        return escape || click ? leave_campaign(session_) : ui::Transition::stay();
    }
    ui::Transition tick() override {
        if (!std::exchange(shown_, true) || ended_) {
            return ui::Transition::stay();  // the box is drawn first
        }
        constexpr auto kStep = std::chrono::milliseconds{60};  // the number still runs
        const auto begin = std::chrono::steady_clock::now();
        while (done_ < maps_ && std::chrono::steady_clock::now() - begin < kStep) {
            if (const std::string error = look_(done_++); !error.empty()) {
                ended_ = true;
                return then_(error);
            }
        }
        ended_ = done_ == maps_;
        return ended_ ? then_({}) : ui::Transition::stay();
    }
    void draw(ui::Surface& surface) override {
        if (ended_) {
            return;  // a box about a wrong map stands here now
        }
        ui::draw_titled_box(surface, *art_, *fonts_,
                            render::utf8_to_font_text(campaign_words(session_, "Campaign", "Kampagne")), text(),
                            ui::kNoticeTextBase, ui::BoxPlace::screen);
    }

private:
    [[nodiscard]] std::string text() const {
        return render::utf8_to_font_text(
            session_.language == Language::german
                ? std::format("Die Karten dieser Kampagne werden geprüft: {} von {}", done_, maps_)
                : std::format("Checking the maps of this campaign: {} of {}", done_, maps_));
    }
    // The CLOSE button of the box, under its text.
    [[nodiscard]] render::Rect close_field() const {
        render::ParagraphStyle body;
        body.font = ui::kNoticeFont;
        const render::ParagraphLayout lines = render::fitted_paragraph(*fonts_, body, text(), ui::kNoticeTextWidth);
        const render::Point at =
            ui::titled_box_layout(static_cast<std::int32_t>(lines.lines.size()) * lines.pitch - 1, ui::BoxPlace::screen)
                .close_at;
        return {at.x, at.y, art_->close[0]->size.w, art_->close[0]->size.h};
    }

    Session& session_;
    std::shared_ptr<const ui::NoticeBoxArt> art_;
    std::shared_ptr<const render::FontSet> fonts_;
    std::size_t maps_ = 0, done_ = 0;
    Look look_;
    Then then_;
    bool shown_ = false, ended_ = false;
};

ui::Transition stop_after_map(const Options& options, Session& session, const std::string& text);
ui::Transition ask_to_leave(const Options& options, Session& session, const campaign::Package& package,
                            const campaign::Run& run);

// Generate the map from its seed. A choice pauses before any orders, scripts or saves.
Expected<ui::Transition, std::string> start_map(const Options& options, Session& session,
                                                const std::shared_ptr<const campaign::Package>& package,
                                                campaign::Run run, const CampaignSeat& seat, bool answered,
                                                const std::vector<int>* marked = nullptr) {
    campaign::release_officers(package->campaign, run);
    sim::MissionStep first;
    std::unique_ptr<ui::Screen> question;
    const campaign::NamesBehind behind = names_of_map(session, run);  // before the new map takes its place
    const auto prepare = [&](save::SaveFile& game) -> PrepareCampaign::result_type {
        const auto& here = package->campaign.station(run.station)->map;
        const auto& leaders = here.bring.leaders;
        if (!marked && session.program_is_remake() &&
            ((!run.bag.leaders.empty() && leaders && (!leaders->choose || leaders->choose->at(run.level) > 0)) ||
             (!run.bag.ships.empty() && here.bring.ships))) {
            const auto behind_it =
                campaign::taken_behind(package->campaign, run.station, run.level, new_game_rules(session));
            auto box = choose_leaders(
                session, game, rules_of_map(session, *package, here, run.level), run.bag, here, run.level,
                campaign::research_on(package->campaign, here), behind_it, story_place(session, run),
                [&options, &session, package, run, seat, answered](const std::vector<int>& ids) {
                    auto started = start_map(options, session, package, run, seat, answered, &ids);
                    return started ? std::move(*started) : stop_after_map(options, session, started.error());
                },
                [&options, &session, package, run] { return ask_to_leave(options, session, *package, run); });
            if (!box) {
                return Unexpected<std::string>{box.error()};
            }
            if (*box) {
                question = std::move(*box);
                return Unexpected<std::string>{"waiting for the choice of leaders"};
            }
        }
        return prepare_campaign_map(session, package, run, game, first, marked);
    };
    auto map = generate_map(options, session, *package, run, seat, prepare);
    if (question) {
        // Where he stands is written before he is asked: a program that is closed now must not cost him his answer at
        // the choice before this map. Only the marks are lost. A mere look at an old save moves nothing (enter_one).
        const bool decided =
            answered || (session.campaign && run.decisions.size() > session.campaign->run.decisions.size());
        note_station(session, *package, run, seat,
                     {.go = !session.in_game || decided || !nothing_played(session), .behind = behind});
        return ui::Transition::push(std::move(question));
    }
    if (!map) {
        return Unexpected<std::string>{map.error()};
    }
    const campaign::Campaign& c = package->campaign;
    OPENMOO2_LOG_INFO("app", "campaign {}: map {} starts, level {}, attempt {}, seed {}", c.id, run.station,
                      campaign::to_string(run.level), run.attempts, campaign::map_seed(run, *c.station(run.station)));
    session.campaign_start.reset();
    session.story_names.reset();
    note_orders(session, kStartStardate, first);
    note_station(session, *package, run, seat,
                 {.begins = true, .behind = behind});  // before the save: that one is the newer state
    save_start_of_map(session);
    arm_briefing(session, **map);
    return ui::Transition::restart(std::move(*map)).fading(true, true);
}

// Leaves for the main menu. The map behind the player is saved first, as when the window is closed.
ui::Transition leave_after_map(const Options& options, Session& session) {
    const auto then = [&session] { return leave_campaign(session); };
    return session.campaign ? leave_saved(options, session, then) : then();
}

// The next station cannot be entered: the player reads why, and does not lose the map he has just finished. It is
// written now, not only when the box is closed: the program may end while the box stands (#2002).
ui::Transition stop_after_map(const Options& options, Session& session, const std::string& text) {
    OPENMOO2_LOG_WARN("app", "campaign: {}", text);
    (void)save_ended_map(session);
    return show_campaign_boxes(session, {{campaign_words(session, "Campaign", "Kampagne"), text}},
                               [&options, &session] { return leave_after_map(options, session); });
}

// The player wants to leave at a choice. The map behind him is saved first, as when the window is closed; where he
// stands is in the file of the run (campaign_runs.hpp).
ui::Transition ask_to_leave(const Options& options, Session& session, const campaign::Package& package,
                            const campaign::Run& run) {
    const auto leave = [&options, &session] { return leave_after_map(options, session); };
    auto art = session.assets ? ui::load_confirm_box_art(*session.assets)
                              : Unexpected<std::string>{std::string{"no data folder is open"}};
    auto fonts = session.assets ? session.assets->fonts() : Unexpected<std::string>{std::string{"no fonts"}};
    if (!art || !fonts) {
        return leave();
    }
    std::string text;
    if (session.editor_test) {
        text = campaign_words(session, "Do you want to end the test and go back to the editor?",
                              "Willst du den Test beenden und zum Editor zurück?");
    } else if (package.campaign.saving == campaign::Saving::never) {
        text = campaign_words(session, "Do you want to end this and go back to the main menu? Nothing is saved.",
                              "Willst du aufhören und zum Hauptmenü zurück? Es wird nichts gespeichert.");
    } else if (run_is_kept(session, run)) {
        text = campaign_words(session,
                              "Do you want to leave the campaign? You can go on here later, with CONTINUE in the main "
                              "menu or with Go on in the list of campaigns.",
                              "Willst du die Kampagne verlassen? Du kannst später hier weiterspielen, mit CONTINUE "
                              "im Hauptmenü oder mit Weiterspielen in der Liste der Kampagnen.");
    } else if (run.results.empty()) {
        text = campaign_words(session, "Do you want to leave the campaign? Nothing is saved before the first map.",
                              "Willst du die Kampagne verlassen? Vor der ersten Karte wird nichts gespeichert.");
    } else {
        text = campaign_words(session,
                              "Do you want to leave the campaign? The map you have played is saved, what you have "
                              "decided since then is not.",
                              "Willst du die Kampagne verlassen? Die gespielte Karte wird gespeichert, was du seither "
                              "entschieden hast, nicht.");
    }
    auto question = std::make_unique<ui::ConfirmBoxScreen>(*art, *fonts, render::utf8_to_font_text(text), nullptr,
                                                           ui::box_text_base(ui::kQuestionKindBase, 0));
    question->set_beside_game();
    question->set_follow_up([leave](bool yes) { return yes ? leave() : ui::Transition::pop(); });
    return ui::Transition::push(std::move(question));
}

Expected<ui::Transition, std::string> enter_station(const Options& options, Session& session,
                                                    const std::shared_ptr<const campaign::Package>& package,
                                                    const campaign::Run& run, const CampaignSeat& seat,
                                                    bool answered = false);

// A map behind another one, whose script the player has not said yes to: it did not run on the map before, so nobody
// has asked. A no keeps the finished map in the slot of the automatic save, where CONTINUE finds it; when it cannot be
// saved the player is asked, and a no there comes back to the script.
Expected<ui::Transition, std::string> ask_before_map(const Options& options, Session& session,
                                                     const std::shared_ptr<const campaign::Package>& package,
                                                     const campaign::Run& run, const CampaignSeat& seat) {
    const auto go_on = [&options, &session, package, run, seat] {
        auto entered = enter_station(options, session, package, run, seat);
        return entered ? std::move(*entered) : stop_after_map(options, session, entered.error());
    };
    return ask_for_script(session, *package, [&options, &session, go_on](bool yes) {
        return yes ? go_on() : leave_saved(options, session, [&session] { return leave_campaign(session); }, go_on);
    });
}

// What comes behind a station that shows nothing: it is known while the station is still being entered.
struct AtOnce {
    bool entering = true;
    std::optional<campaign::Run> next{};
    bool answered = false;
};

// Enters one station; what comes behind it goes into `at_once` as long as that waits for it.
Expected<ui::Transition, std::string> enter_one(const Options& options, Session& session,
                                                const std::shared_ptr<const campaign::Package>& package,
                                                const campaign::Run& run, const CampaignSeat& seat, bool answered,
                                                const std::shared_ptr<AtOnce>& at_once) {
    const campaign::Station* station = package->campaign.station(run.station);
    if (station == nullptr) {
        return Unexpected<std::string>{std::format("the campaign has no station {}", run.station)};
    }
    if (station->kind == campaign::StationKind::map) {
        // Before the first map the question has been asked (start_campaign).
        const bool later = !run.results.empty() || run.attempts > 1;
        return later && !script_allowed(session, *package) ? ask_before_map(options, session, package, run, seat)
                                                           : start_map(options, session, package, run, seat, answered);
    }
    session.campaign_start.reset();
    if (run.results.empty()) {
        session.campaign.reset();  // of a game that was left for a new one: nobody plays a map here yet
    }
    // Whoever only reads on from an old save has not come here now: where the run stands stays as it is until he plays
    // or decides something.
    const bool decided =
        answered || (session.campaign && run.decisions.size() > session.campaign->run.decisions.size());
    note_station(session, *package, run, seat,
                 {.go = !session.in_game || decided || !nothing_played(session), .behind = names_of_map(session, run)});
    const auto go_on = [&options, &session, package, seat, decided, at_once](const campaign::Run& next,
                                                                             bool too = false) {
        if (at_once->entering) {
            at_once->next = next;
            at_once->answered = decided || too;
            return ui::Transition::stay();
        }
        auto entered = enter_station(options, session, package, next, seat, decided || too);
        return entered ? std::move(*entered) : stop_after_map(options, session, entered.error());
    };
    if (station->kind == campaign::StationKind::sequence) {
        return tell_sequence(
            session, package, run, seat,
            [package, go_on](const campaign::Run& told, bool asked) {
                return go_on(campaign::after_sequence(package->campaign, told), asked);
            },
            // He comes back to the beginning of the sequence, whatever he has answered in it.
            [&options, &session, package, run] { return ask_to_leave(options, session, *package, run); });
    }
    if (station->kind == campaign::StationKind::fork) {
        return show_campaign_fork(
            session, *package, run, seat,
            {.choose = [package, run, go_on](
                           std::size_t option) { return go_on(campaign::after_fork(package->campaign, run, option)); },
             .leave = [&options, &session, package, run] { return ask_to_leave(options, session, *package, run); }});
    }
    OPENMOO2_LOG_INFO("app", "campaign {}: the ending {} is reached", package->campaign.id, run.station);
    const auto done = [&session, run] {
        note_finished(session, run);
        return leave_campaign(session);
    };
    return show_campaign_boxes(
        session, ending_boxes(session, *package, run, seat),
        [&options, &session, package, run, seat, done] {
            if (!campaign::tells_card(package->campaign)) {
                return done();
            }
            const bool again = run_is_kept(session, run) && !runs_like(session, run).empty();
            return show_card_page(session, card_page(session, *package, run, seat, stations_seen(session, run), again),
                                  {.go = done, .other = [&options, &session, run] {
                                       note_finished(session,
                                                     run);  // he has read the ending: nothing to go on with any more
                                       return open_stations(options, session, runs_like(session, run));
                                   }});
        },
        story_place(session, run));
}

// Enters the station the run stands at; the campaign is settled (campaign/start.hpp). `answered`: the player has
// answered something in the story since the last map. Stations that show nothing are passed here one after the other,
// not each inside the one before: a campaign may have 200 of them, and the stack is small.
Expected<ui::Transition, std::string> enter_station(const Options& options, Session& session,
                                                    const std::shared_ptr<const campaign::Package>& package,
                                                    const campaign::Run& run, const CampaignSeat& seat, bool answered) {
    campaign::Run now = run;
    for (std::size_t passed = 0; passed <= package->campaign.stations.size(); ++passed) {
        const auto at_once = std::make_shared<AtOnce>();
        auto entered = enter_one(options, session, package, now, seat, answered, at_once);
        at_once->entering = false;
        if (!entered && passed > 0) {
            return stop_after_map(options, session, entered.error());
        }
        if (!at_once->next) {
            return entered;
        }
        now = std::move(*at_once->next);
        answered = at_once->answered;
    }
    // A guard: the reader and check_run() let no such circle through.
    return Unexpected<std::string>{
        campaign_words(session, std::format("The story goes round in a circle at the station {}.", now.station),
                       std::format("Die Geschichte geht bei der Station {} im Kreis.", now.station))};
}

// Whether the player is asked to stay on the map he has won. A guide to the end goes on by itself: it has said what was
// done. An answer may have closed the last open goal.
bool offers_to_play_on(const CampaignGame& game) {
    return !guide_speaks(game) && sim::asks_to_play_on(game.mission, game.state);
}

// The result of the map, then the next station; after a defeat without one the player may try again.
ui::Transition map_result(Session& session) {
    note_ended_map(session);           // nothing is asked any more: with all that was answered
    session.pending_invaders.reset();  // of the winning turn: who plays on still sees them
    session.pending_summary = false;
    const std::shared_ptr<const CampaignGame> game = session.campaign;
    const MapEnd end = after_running_map(session);
    const campaign::MapResult& result = end.result;
    const campaign::Run& next = end.next;
    // With a guide to the end the story goes on at once: it has said what was done. A defeat always has its box.
    if (guide_speaks(*game) && result.result != "lost" && next.station != game->run.station) {
        return enter(session, game->package, next);
    }
    // After a defeat without a way on the page asks: once more from the start of the map, or leave.
    return show_result_page(session, result_page(session, *game, result, next),
                            {.go = [&session, game, next] { return enter(session, game->package, next); },
                             .other = [&session] { return leave_campaign(session); }});
}

// The map is won and a goal the player need not reach is still open: he goes on with the story or plays on. Playing on
// can be ended at any time (key O), so leaving the question does that.
ui::Transition ask_to_play_on(Session& session, ui::GalaxyMapScreen* map, ui::GalaxyMapScreen* under = nullptr) {
    const CampaignGame& game = *session.campaign;
    const bool again = game.state.play_on == sim::PlayOn::chosen;
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return again ? ui::Transition::stay() : map_result(session);
    }
    const auto words = [&](std::string_view en, std::string_view de) {
        return render::utf8_to_font_text(campaign_words(session, en, de));
    };
    const std::string open = open_goals_text(session, game);  // may be nothing: an answer can close the last one
    const std::string text =
        campaign_words(session, "The map is won, nothing takes that away.",
                       "Die Karte ist gewonnen, das nimmt dir niemand mehr.") +
        (open.empty()
             ? std::string{}
             : " " + campaign_words(session, "This can still be reached:", "Das lässt sich noch erreichen:") + open) +
        (again ? std::string{} : play_on_key_note(session));
    const auto stay = [&session, map, before = game.state.play_on] {
        change_campaign(session, [&session](CampaignGame& now) {
            const std::int64_t turn = std::int64_t{save::full_stardate(*session.save)} - kStartStardate;
            if (sim::play_on(now.state, turn)) {
                note_campaign(session, "campaign_play_on");
            }
        });
        if (session.campaign->state.play_on != before) {  // he stays, also when the program ends before the next turn
            if (save_ended_map(session)) {                // without a save the victory in the run is worth more
                note_played_turn(session);
            }
        }
        if (map != nullptr) {
            arm_research_prompt(session, *map);  // the windows of the turn that brought the victory
        }
        return ui::Transition::pop();
    };
    const auto choose = [&session, stay, end_on = map != nullptr ? map : under](std::size_t option) {
        if (option != 0) {
            return stay();
        }
        change_campaign(session, [&session](CampaignGame& now) {
            if (sim::go_on(now.state)) {
                note_campaign(session, "campaign_go_on");
            } else if (now.state.play_on == sim::PlayOn::offered) {
                now.state.play_on = sim::PlayOn::none;  // answered: a decision, also right after a load
            }
        });
        ask_again(session);  // a question that was put off comes before the map is left
        if (end_on == nullptr || (!scene_waits(session) && session.pending_reports.empty())) {
            return map_result(session);
        }
        arm_campaign_end(session, *end_on);  // the talks and reports that wait, then the result
        return ui::Transition::pop();
    };
    return ui::Transition::push(std::make_unique<ui::ChoiceBoxScreen>(
        *art, *fonts,
        ui::ChoiceBoxScreen::Words{.title = words("Victory", "Sieg"),
                                   .text = render::utf8_to_font_text(text),
                                   .back = words("Back", "Zurück"),
                                   .next = words("Next", "Weiter")},
        std::vector<ui::ChoiceOption>{
            {.text = words("Go on with the story", "Mit der Geschichte weitermachen")},
            {.text = words("Stay on this map and play on", "Auf dieser Karte weiterspielen")}},
        ui::ChoiceBoxScreen::Hooks{.choose = choose, .leave = stay}));
}

// The boxes of the last turn first, then the result.
ui::Transition end_prompt(Session& session, ui::GalaxyMapScreen& map) {
    keep_end_of_map(session);     // first of all: from here on no end of the program takes the victory (#2017)
    session.open_window.reset();  // the one before is closed: read
    map.set_turn_picture(false);
    if (session.assets && (!session.pending_news.empty() || !session.pending_reports.empty())) {
        // As every window after a turn that only tells: a save made while it is open lets it come again.
        OpenWindow before = before_window(session);
        ui::Transition report = next_turn_report(session);
        window_opened(session, std::move(before));
        arm_campaign_end(session, map);
        return report;
    }
    return show_waiting_scenes(session, [&session, &map] {
        if (!session.pending_reports.empty()) {  // of an answer
            arm_campaign_end(session, map);
            return ui::Transition::stay();
        }
        return offers_to_play_on(*session.campaign) ? ask_to_play_on(session, &map) : map_result(session);
    });
}

// For the author: what the player will not see as it was meant. The game can play the campaign all the same.
void log_warnings(const Session& session, const campaign::Package& package) {
    log_wide_speakers(session, package);
    for (const campaign::Problem& warning : package.warnings) {
        OPENMOO2_LOG_WARN("app", "campaign {}: {}", package.campaign.id, log::untrusted(warning.sentence(), 400));
    }
}

// Something that looks like a campaign in a folder without one: it lies a folder deeper, as after unpacking, or its
// file has another name.
struct Misplaced {
    bool deeper = false;
    std::string name{};
};
std::optional<Misplaced> misplaced_in(const std::filesystem::path& folder) {
    std::error_code ec;
    constexpr std::size_t kMostLooked = 100;  // a stranger's folder may be large
    std::size_t looked = 0;
    for (auto it = std::filesystem::directory_iterator(folder, ec);
         !ec && it != std::filesystem::directory_iterator() && looked < kMostLooked; it.increment(ec), ++looked) {
        std::error_code one;
        const std::string name = listed_name(it->path()).value_or("");
        if (it->is_directory(one) && std::filesystem::exists(it->path() / "campaign.json", one)) {
            return Misplaced{.deeper = true, .name = name};
        }
        if (name.starts_with("campaign.json.") || name == "campaign.txt") {
            return Misplaced{.name = name};
        }
    }
    return std::nullopt;
}
std::string misplaced_text(const Session& session, const Misplaced& found) {
    return std::format(
        "{} {}",
        found.deeper
            ? campaign_words(session,
                             "The campaign lies one folder deeper. This is its folder, and it belongs right into the "
                             "folder campaigns:",
                             "Die Kampagne liegt einen Ordner tiefer. Das ist ihr Ordner, und er gehört direkt in den "
                             "Ordner campaigns:")
            : campaign_words(session,
                             "There is no file campaign.json here. Windows may hide the end of a name: this file must "
                             "be called campaign.json and nothing more:",
                             "Hier gibt es keine Datei campaign.json. Windows versteckt vielleicht das Ende des "
                             "Namens: Diese Datei muss campaign.json heißen und nicht mehr:"),
        found.name);
}

// What the list shows of a folder, and its campaign when it can be played; `own` = the player has made it here.
struct Listed {
    ui::CampaignRow row{};
    std::shared_ptr<const campaign::Package> package{};
};
Listed look_at(const Session& session, const std::filesystem::path& folder, bool own) {
    const bool packed = campaign::is_packed(folder);  // one file, not a folder (#465)
    Listed out;
    out.row.title = content::to_utf8(folder.filename());
    out.row.playable = false;
    if (packed && campaign_ending(folder) == ".zip") {
        out.row.summary = campaign_zip_hint(session);
        return out;
    }
    out.row.own = own;
    out.row.about = own ? campaign_words(session, "made by you", "von dir gemacht") : std::string{};
    // Never half of what the editor was stopped at while saving.
    auto files = editor::read_work(folder);
    std::error_code ec;
    if (!files && !packed && !std::filesystem::exists(folder / "campaign.json", ec)) {
        if (const auto wrong = misplaced_in(folder)) {
            out.row.summary = misplaced_text(session, *wrong);
            OPENMOO2_LOG_WARN("app", "campaign in {}: {}", log::path_str(folder), out.row.summary);
            return out;
        }
    }
    if (!files) {
        OPENMOO2_LOG_WARN("app", "campaign in {} cannot be played: {}", log::path_str(folder), files.error().en);
        out.row.summary = campaign_words(session, files.error().en, files.error().de);
        if (own) {
            out.row.summary += campaign_words(session, " CHANGE opens it.", " ÄNDERN öffnet sie.");
        }
        return out;
    }
    const std::string language = session.language == Language::german ? "de" : "en";
    // The list names it as its author did, as long as the files tell it (#2035).
    if (std::string title = campaign::title_of(*files, language); title.find_first_not_of(" \n") != std::string::npos) {
        out.row.title = std::move(title);
    }
    auto package = campaign::open_package(std::move(*files));
    if (!package) {
        // A plain sentence for who wants to play; what exactly is wrong stands behind DETAILS (#2035).
        out.row.summary = own ? campaign_words(session, "Not finished yet. CHANGE leads to what is still missing.",
                                               "Noch nicht fertig. ÄNDERN führt zu dem, was noch fehlt.")
                              : campaign_words(session, "Not finished yet, it cannot be played.",
                                               "Noch nicht fertig, man kann sie nicht spielen.");
        // One made for a newer OpenMOO2 is finished: it says that instead.
        const auto newer = std::ranges::find_if(package.error(), [](const campaign::Problem& p) {
            return p.fault == campaign::Fault::other_format || p.fault == campaign::Fault::not_playable_yet;
        });
        if (newer != package.error().end()) {
            out.row.summary = session.language == Language::german ? newer->text_de : newer->text;
        }
        out.row.details = campaign::sentences_of(package.error(), session.language == Language::german);
        OPENMOO2_LOG_WARN("app", "campaign in {} cannot be played: {}", log::path_str(folder),
                          log::untrusted(campaign::sentences_of(package.error()), 4000));
        return out;
    }
    // The number of one file is that of the file itself, so any program can compute it; a folder has only that of its
    // texts.
    const std::string check = packed ? (*package)->files.file_sha256 : (*package)->sha256;
    out.row.check = check;
    if (const std::string wide = without_room(session, **package); !wide.empty()) {
        out.row.summary = wide;
        OPENMOO2_LOG_WARN("app", "campaign in {} cannot be played: {}", log::path_str(folder),
                          log::untrusted(wide, 4000));
        return out;
    }
    log_warnings(session, **package);
    const campaign::Campaign& c = (*package)->campaign;
    std::string title = (*package)->texts.find(c.title, language);
    if (title.find_first_not_of(" \n") == std::string::npos) {
        title = out.row.title;  // the name of the folder: a row is never without one (#2001)
    }
    out.row = {.title = std::move(title),
               .about = own ? out.row.about
                            : std::format("{}, {} {}", c.authors.front().name,
                                          campaign_words(session, "version", "Version"), c.version),
               .summary = c.summary.empty() ? std::string{} : (*package)->texts.find(c.summary, language),
               .playable = true,
               .levels = c.open.levels,
               .level_later = c.open.at(campaign::StartOption::game_level).asked(),
               .own = own,
               .check = check};
    out.package = std::move(*package);
    return out;
}

// The folder with the program's own campaigns, beside its rule tables; with --campaign-dir only that one counts.
std::filesystem::path shipped_campaigns(const Options& options) {
    if (!options.campaign_dir.empty()) {
        return {};
    }
    const auto rules = rules_folder(options);
    return rules ? rules->parent_path() / "campaigns" : std::filesystem::path{};
}

// Opens the player's data for a start without the main menu.
std::string open_data(const Options& options, Session& session) {
    if (session.files && session.assets) {
        return {};
    }
    auto menu = open_main_menu(options, session);  // opens the data, the texts and the pictures
    return menu ? std::string{} : menu.error();
}

// What the windows end with: the first station.
BeginCampaign beginning(const Options& options, Session& session) {
    return [&options, &session](const std::shared_ptr<const campaign::Package>& package, const campaign::Run& begun,
                                const CampaignSeat& seat) {
        forget_way(session);
        campaign::Run run = begun;
        run.again = free_number(session, run);  // with a seed of the command line the same run may be there already
        const auto then = [&options, &session, package, run, seat](const std::string& error) {
            if (!error.empty()) {
                return stop_campaign_with(session, error);
            }
            auto entered = enter_station(options, session, package, run, seat);
            if (!entered) {
                return stop_campaign_with(session, entered.error());
            }
            if (entered->kind != ui::Transition::Kind::push) {
                return std::move(*entered);
            }
            // A story before the first map is told over the main menu, whatever window the start came from.
            auto menu = open_main_menu(options, session);
            return menu ? ui::Transition::restart(std::move(*menu), std::move(entered->next))
                        : stop_campaign_with(session, menu.error());
        };
        const std::vector<std::string> maps = later_maps(*package, run);
        const auto look = [&options, &session, package, run, seat, maps](std::size_t map) {
            return look_at_later_map(options, session, *package, run, seat, maps[map]);
        };
        // The largest maps take 0.03 seconds each: nobody feels a few of them.
        constexpr std::size_t kAtOnce = 5;
        if (maps.size() > kAtOnce && session.assets) {
            auto art = ui::load_notice_box_art(*session.assets);
            auto fonts = session.assets->fonts();
            auto menu = open_main_menu(options, session);
            if (art && fonts && menu) {
                return ui::Transition::restart(
                    std::move(*menu),
                    std::make_unique<LaterMapsScreen>(session, std::move(*art), *fonts, maps.size(), look, then));
            }
        }
        std::string error;
        for (std::size_t map = 0; map < maps.size() && error.empty(); ++map) {
            error = look(map);
        }
        return then(error);
    };
}

constexpr std::string_view kRemakeOnly = "campaigns are a part of the Remake; Classic is the original game";

}  // namespace

// ---- for the windows before the first map ----

void save_start_of_map(const Session& session) {
    // Before the first map slot 10 stays the game of before, as with every new game.
    if (!session.campaign || (session.campaign->run.results.empty() && session.campaign->run.attempts <= 1) ||
        campaign_forbids_saving(session) || auto_save_folder(session).empty()) {
        return;
    }
    if (const std::string err = write_auto_save(session); !err.empty()) {
        OPENMOO2_LOG_WARN("app", "campaign: the start of the map is not saved: {}", err);
    }
    session.own_files->second_place = false;  // the save of the first turn tells of the second place
}

bool save_ended_map(const Session& session) {
    const bool folder = !session.save_dir.empty() || !session.auto_save_dir.empty();
    if (!session.campaign || !session.in_game || !folder || campaign_forbids_saving(session) ||
        nothing_played(session)) {
        return false;
    }
    if (const std::string err = write_closing_save(session); !err.empty()) {
        OPENMOO2_LOG_WARN("app", "campaign: the map is not saved: {}", err);  // asked when he leaves
        return false;
    }
    return true;
}

void keep_end_of_map(Session& session) {
    if (!campaign_map_ended(session) || nothing_played(session)) {
        return;  // whoever only looks at an old save has not come here now
    }
    // A question, a reply he has not read, or the offer to stay hang on the whole game: only a save can bring them
    // back.
    const CampaignGame& game = *session.campaign;
    const bool asks = question_waits(session) || offers_to_play_on(game) ||
                      std::ranges::any_of(game.state.scenes, [](const sim::WaitingScene& s) { return s.reply >= 0; });
    if (asks && session.end_kept == session.campaign) {
        return;
    }
    if (asks) {
        note_played_turn(session);  // the run stands at this map until everything is answered
        if (save_ended_map(session)) {
            session.end_kept = session.campaign;
            return;
        }
        // Without a save the victory is worth more than the question.
    }
    note_ended_map(session);
}

namespace {
static_assert(PlayTime::kUnknown == campaign::kNotKnown);
// What the card tells of this attempt beside its result (#2929). Battles and ships come from the record that the game
// keeps of the empire in any case; one with a gap, or that began later, says nothing.
campaign::MapNumbers numbers_of_map(const Session& session, const sim::TurnState& state, std::int64_t turns) {
    using campaign::Figure;
    const CampaignGame& game = *session.campaign;
    const int human = game.mission.human;
    campaign::MapNumbers out;
    campaign::note_goals(out, game.state);
    const auto seat = static_cast<std::size_t>(human);
    const sim::EmpireRecord* const record =
        session.records && seat < session.records->size() ? &session.records->at(seat) : nullptr;
    const std::int64_t noted = record != nullptr ? static_cast<std::int64_t>(record->turns.size()) : 0;
    // A whole one has the start and every turn since; of a very long game the oldest are gone.
    if (record != nullptr && record->since == 0 &&
        noted > std::min(turns, static_cast<std::int64_t>(sim::kMostRecordTurns) - 1)) {
        for (const auto& [figure, part] :
             {std::pair{Figure::battles_won, &sim::WarRow::won}, std::pair{Figure::battles_lost, &sim::WarRow::lost},
              std::pair{Figure::battles_drawn, &sim::WarRow::drawn},
              std::pair{Figure::ships_destroyed, &sim::WarRow::destroyed},
              std::pair{Figure::ships_lost, &sim::WarRow::ships_lost}}) {
            std::int64_t sum = 0;  // a save of somebody's may have the largest number in every row
            for (const sim::WarRow& w : record->wars) {
                sum += w.*part;
            }
            out.set(figure, sum);
        }
        out.set(Figure::ships_built, record->ships_built);
    } else if (turns == 0) {  // it ended before its first turn: nothing can have happened
        for (const Figure f : {Figure::battles_won, Figure::battles_lost, Figure::battles_drawn,
                               Figure::ships_destroyed, Figure::ships_lost, Figure::ships_built}) {
            out.set(f, 0);
        }
    }
    const auto now = [&](sim::ConditionKind kind) {
        return sim::condition_value(state, game.mission, game.state, {.kind = kind, .who = human});
    };
    out.set(Figure::colonies, now(sim::ConditionKind::colonies));
    out.set(Figure::people, now(sim::ConditionKind::population));
    out.set(Figure::technologies, now(sim::ConditionKind::technologies));
    out.set(Figure::seconds, session.play_time.seconds());
    out.leaders = campaign::serving_leaders(state, human);
    return out;
}
}  // namespace

MapEnd after_running_map(const Session& session) {
    const CampaignGame& game = *session.campaign;
    const std::int64_t turns = session.save ? std::int64_t{save::full_stardate(*session.save)} - kStartStardate : 0;
    MapEnd out{.result = campaign::judge_map(game.run, game.station(), game.mission, game.state, turns)};
    campaign::Bag bag;
    const bool fills = campaign::fills_bag(game.package->campaign);
    const bool card = campaign::tells_card(game.package->campaign);
    campaign::MapNumbers numbers;
    if (session.save && (fills || card)) {
        const auto state = save::to_turn_state(*session.save, "end of the map");
        if (state && card) {
            numbers = numbers_of_map(session, *state, turns);
        }
        if (!fills) {
            // Nothing comes along in this campaign.
        } else if (state) {
            const auto& story = game.package->campaign;
            const bool ships = campaign::fleet_ahead(story, game.run.station, game.run.level);
            const bool designs = campaign::fleet_ahead(story, game.run.station, game.run.level, true);
            const auto rules = new_game_rules(session);
            bag = campaign::bag_after(game.run.bag, game.along, *state, game.mission.human, ships, designs,
                                      rules ? &rules->design : nullptr);
        } else {  // he keeps what he had: better than nothing
            OPENMOO2_LOG_ERROR("app", "campaign: the map fills no bag: {}", state.error().message);
            bag = game.run.bag;
        }
    }
    out.next = campaign::after_map(game.package->campaign, game.run, game.station(), game.state, out.result,
                                   std::move(bag), numbers);
    return out;
}

ui::Transition enter_campaign_station(const Options& options, Session& session,
                                      const std::shared_ptr<const campaign::Package>& package, const campaign::Run& run,
                                      const CampaignSeat& seat) {
    auto entered = enter_station(options, session, package, run, seat);
    return entered ? std::move(*entered) : stop_after_map(options, session, entered.error());
}

ui::Transition leave_campaign(Session& session) {
    // Without a map it is a test, too, when one was begun: start_campaign() forgets an older one.
    const auto test = editor_test_runs(session) || !session.campaign ? session.editor_test : nullptr;
    session.campaign.reset();
    session.campaign_start.reset();
    session.story_names.reset();
    if (test) {
        return test->back();
    }
    return session.main_menu ? session.main_menu() : ui::Transition::pop();
}

ui::Transition stop_campaign_with(Session& session, const std::string& text) {
    OPENMOO2_LOG_WARN("app", "campaign: {}", text);
    return show_campaign_boxes(session, {{campaign_words(session, "Campaign", "Kampagne"), text}},
                               [&session] { return leave_campaign(session); });
}

std::string campaign_field_text(const Session& session, const campaign::Package& package, const std::string& key,
                                std::size_t longest) {
    if (key.empty()) {
        return {};
    }
    return render::utf8_to_font_text(package.texts.find(key, session.language == Language::german ? "de" : "en"))
        .substr(0, longest);
}

sim::NewGameSettings campaign_map_settings(const Session& session, const campaign::Package& package,
                                           const campaign::Map& map, campaign::Level level, int banner) {
    const campaign::Campaign& c = package.campaign;
    sim::NewGameSettings out;
    out.difficulty = static_cast<std::uint8_t>(c.game_levels[static_cast<std::size_t>(level)]);
    out.galaxy_size = static_cast<std::uint8_t>(map.size);
    out.galaxy_age = static_cast<std::uint8_t>(map.age);
    out.players = static_cast<std::uint8_t>(map.empires.size());
    out.secret_players = c.secret_players;
    out.tech_level = static_cast<std::uint8_t>(map.tech_level);
    out.tactical_combat = map.tactical_combat;
    out.random_events = map.random_events;
    out.antarans = map.invaders;
    if (map.seed) {  // the author's own map: the levels 3 and 4 of the game would draw another one
        out.drawn_for = static_cast<std::uint8_t>(c.game_levels[static_cast<std::size_t>(campaign::Level::normal)]);
    }
    // A colour that only a game of more than eight empires has becomes one of the eight on a smaller map.
    const int own = banner < 0 ? banner : banner % sim::banner_count(out.players);
    for (const campaign::Empire& e : map.empires) {
        if (!e.human) {
            out.given.push_back({.race = e.race,
                                 .banner = e.banner == own ? -1 : e.banner,  // the player took it
                                 .personality = e.personality,
                                 .ruler = campaign_field_text(session, package, e.ruler, campaign::kRulerLetters)});
        }
    }
    return out;
}

ui::Transition leave_running_campaign(Session& session) {
    return leave_campaign(session);
}

std::string look_at_campaign_map(const Options& options, Session& session, const campaign::Package& package,
                                 const std::function<std::string(const save::SaveFile&, const sim::TurnState&)>& look) {
    const std::vector<std::string> rules = session.new_game_rule_options;  // of the last new game
    campaign::Run run = campaign::start_run(package, campaign::Level::normal, 0);
    const std::vector<const campaign::Station*> maps = campaign::first_maps(package.campaign, run.station);
    if (maps.empty()) {
        return {};  // a story without a map
    }
    run.station = maps.front()->id;
    bool looked = false;
    std::string error;
    const auto map = generate_map(options, session, package, run, {.banner = package.campaign.banner},
                                  [&](save::SaveFile& game) -> PrepareCampaign::result_type {
                                      const auto state = save::to_turn_state(game, "new game");
                                      looked = true;
                                      error = state ? look(game, *state) : state.error().message;
                                      return Unexpected<std::string>{std::string{"it was only looked at"}};
                                  });
    session.new_game_rule_options = rules;
    return !looked && !map ? map.error() : error;
}

// ---- starting ----

std::filesystem::path campaign_folder(const Options& options) {
    if (!options.campaign_dir.empty()) {
        return content::from_utf8(options.campaign_dir);
    }
    const std::filesystem::path saves = run_by_machine(options) ? std::filesystem::path{} : default_saves_dir();
    return saves.empty() ? saves : saves.parent_path() / "campaigns";
}

// A name with small letters, for its ending: Windows does not tell them apart.
std::string campaign_ending(const std::filesystem::path& file) {
    std::string name = content::to_utf8(file.extension());
    std::ranges::transform(name, name.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return name;
}

std::vector<std::filesystem::path> campaigns_in(const std::filesystem::path& folder, bool* unread, bool* more) {
    std::vector<std::filesystem::path> found, zips;
    bool full = false;  // there is one more than the list has places for
    const auto take = [&](const std::filesystem::path& path) {
        if (found.size() < kMostListed) {
            found.push_back(path);
        } else {
            full = true;
        }
    };
    std::error_code ec;
    if (!folder.empty()) {
        for (auto it = std::filesystem::directory_iterator(folder, ec);
             !ec && it != std::filesystem::directory_iterator() && !full; it.increment(ec)) {
            std::error_code one;
            const auto name = listed_name(it->path());
            if (name && it->is_regular_file(one) && !campaign::is_link(it->path())) {
                const std::string ending = campaign_ending(it->path());
                if (ending == campaign::campaign_format().ending) {
                    take(it->path());
                } else if (ending == ".zip" && zips.size() < kMostListed) {
                    zips.push_back(it->path());
                }
                continue;
            }
            if (!it->is_directory(one) || !name) {
                continue;
            }
            // A folder that does not say what is in it stands in the list, too: there the player reads why.
            const auto may_be_there = [&one](const std::filesystem::path& file) {
                return std::filesystem::status(file, one).type() != std::filesystem::file_type::not_found;
            };
            // One that only seems to be there gets a row that says why, so nobody looks for it in vain.
            // The folders of the editor lie here, too, and hold campaigns of their own.
            const bool of_editor = it->path().filename() == editor::work_folder(folder).filename() ||
                                   it->path().filename() == editor::copies_folder(folder).filename();
            if (may_be_there(it->path() / "campaign.json") || (!of_editor && misplaced_in(it->path()))) {
                take(it->path());
            } else {
                OPENMOO2_LOG_DEBUG("app", "campaigns: {} has no campaign.json", log::path_str(it->path()));
            }
        }
    }
    const bool fault = ec && ec != std::errc::no_such_file_or_directory;
    if (fault) {
        OPENMOO2_LOG_WARN("app", "the folder of the campaigns cannot be read: {}: {}", log::path_str(folder),
                          ec.message());
    }
    if (unread != nullptr) {
        *unread = fault;
    }
    if (more != nullptr) {
        *more = full;
    }
    zips.resize(std::min(zips.size(), kMostListed - found.size()));
    found.insert(found.end(), zips.begin(), zips.end());
    std::ranges::sort(found);
    return found;
}

namespace {

// Why the file of a run cannot be read, for its line in the list.
std::string unread_run_text(const Session& session, UnreadRun::Why why) {
    switch (why) {
        case UnreadRun::Why::held:
            return campaign_words(session,
                                  "This file says how far you are in a campaign. It cannot be read now, perhaps "
                                  "another program has it open. Try again in a moment.",
                                  "In dieser Datei steht, wie weit du in einer Kampagne bist. Sie lässt sich gerade "
                                  "nicht lesen, vielleicht hat ein anderes Programm sie geöffnet. Versuch es gleich "
                                  "noch einmal.");
        case UnreadRun::Why::newer:
            return campaign_words(session,
                                  "This file says how far you are in a campaign. A newer OpenMOO2 wrote it, so this "
                                  "one cannot read it. It stays as it is.",
                                  "In dieser Datei steht, wie weit du in einer Kampagne bist. Ein neueres OpenMOO2 "
                                  "hat sie geschrieben, dieses kann sie nicht lesen. Sie bleibt, wie sie ist.");
        case UnreadRun::Why::damaged:
            break;
    }
    return campaign_words(session,
                          "This file says how far you are in a campaign, and it is damaged. It stays as it is. Your "
                          "saves of the campaign are not touched: load the last one.",
                          "In dieser Datei steht, wie weit du in einer Kampagne bist, und sie ist beschädigt. Sie "
                          "bleibt, wie sie ist. Deine Spielstände der Kampagne sind nicht betroffen: Lade den "
                          "letzten.");
}

// The title and the description of a campaign that is not in the list, from the runs through it: what the player can
// still do with them (#2429).
void tell_of_runs(const Session& session, ui::CampaignRow& row, const std::vector<StoredRun>& runs) {
    bool opens = false, goes_on = false;
    bool refused = false;  // one that is not at its end does not open: "Go on" is offered for it and says why (#2476)
    row.title = runs.front().file.last().campaign;
    for (const StoredRun& run : runs) {
        const auto package = campaign_of_run(run.file);
        if (!package) {
            refused = refused || can_go_on(run);
            continue;
        }
        if (!std::exchange(opens, true)) {
            row.title = campaign_title(session, **package);
        }
        goes_on = goes_on || can_go_on(run);
    }
    row.summary =
        goes_on ? campaign_words(session,
                                 "This campaign cannot be started anew, but what you have begun can be played to its "
                                 "end.",
                                 "Diese Kampagne lässt sich nicht neu starten. Was du begonnen hast, kannst du aber zu "
                                 "Ende spielen.")
        : opens
            ? campaign_words(session,
                             "This campaign cannot be started anew. You have played it to its end and can begin "
                             "again at one of its stations.",
                             "Diese Kampagne lässt sich nicht neu starten. Du hast sie zu Ende gespielt und kannst "
                             "bei einer ihrer Stationen neu beginnen.")
            : campaign_words(session,
                             "This version of the game cannot play the campaign of this run any more. The file "
                             "stays as it is.",
                             "Diese Version des Spiels kann die Kampagne dieses Laufs nicht mehr spielen. Die Datei "
                             "bleibt, wie sie ist.");
    if (opens && !goes_on && refused) {
        row.summary += campaign_words(session,
                                      " What else you have begun cannot be played any more by this version of the "
                                      "game.",
                                      " Was du sonst noch begonnen hast, kann diese Version des Spiels nicht mehr "
                                      "spielen.");
    }
}

// What the player has begun, for each row of the list (#2103). A campaign whose folder is gone gets a row, for it can
// be played to its end, and so does a file that cannot be read.
std::shared_ptr<std::vector<std::vector<StoredRun>>> add_runs(
    const Session& session, std::vector<ui::CampaignRow>& rows,
    std::vector<std::shared_ptr<const campaign::Package>>& packages) {
    auto runs = std::make_shared<std::vector<std::vector<StoredRun>>>(rows.size());
    std::vector<UnreadRun> unread;
    for (StoredRun& run : stored_runs(session, &unread)) {
        const std::string& id = run.file.last().campaign;
        bool placed = false;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            std::vector<StoredRun>& there = (*runs)[i];
            if (packages[i] ? packages[i]->campaign.id == id
                            : !there.empty() && there.front().file.last().campaign == id) {
                there.push_back(run);
                placed = true;
            }
        }
        if (placed) {
            continue;
        }
        rows.push_back(
            {.about = campaign_words(session, "cannot be started now", "lässt sich gerade nicht starten"),
             .playable = false,
             .check = run.file.last().file_sha256.empty() ? run.file.last().sha256 : run.file.last().file_sha256});
        packages.emplace_back();
        runs->emplace_back().push_back(std::move(run));
    }
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const std::vector<StoredRun>& begun = (*runs)[i];
        rows[i].stations = !begun.empty();
        if (!packages[i] && !begun.empty()) {
            tell_of_runs(session, rows[i], begun);
        }
        if (const StoredRun* const open = run_to_go_on(begun); open != nullptr) {
            const auto package = campaign_of_run(open->file);
            rows[i].stands = ruler_before(session, begun, open->file) +
                             (package ? station_words(session, **package, open->file, open->file.current)
                                      : open->file.last().station);
        }
    }
    for (const UnreadRun& one : unread) {
        rows.push_back({.title = content::to_utf8(one.path.filename()),
                        .summary = unread_run_text(session, one.why),
                        .playable = false});
        packages.emplace_back();
        runs->emplace_back();
    }
    return runs;
}

}  // namespace

Expected<std::unique_ptr<ui::Screen>, std::string> open_campaign_list(const Options& options, Session& session) {
    if (is_classic(session)) {
        return Unexpected<std::string>{std::string{kRemakeOnly}};
    }
    if (const std::string error = open_data(options, session); !error.empty()) {
        return Unexpected<std::string>{error};
    }
    // Of a new game before: a campaign, its list and its editor go by none of the player's mods (S57, #2157).
    session.new_game_mods = {};
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    const std::filesystem::path folder = campaign_folder(options);
    // Those that come with the program first, then the player's, each by name.
    std::vector<std::filesystem::path> found = campaigns_in(shipped_campaigns(options));
    bool unread = false;
    const std::vector<std::filesystem::path> theirs = campaigns_in(folder, &unread);
    found.insert(found.end(), theirs.begin(), theirs.end());
    // Those the player has made with the editor stand last.
    const std::size_t first_own = found.size();
    const std::filesystem::path work = folder.empty() ? folder : editor::work_folder(folder);
    bool unread_work = false;
    std::vector<std::filesystem::path> own = campaigns_in(work, &unread_work);
    for (const std::filesystem::path& cut_off : folder.empty() ? own : editor::cut_off_campaigns(folder)) {
        if (std::ranges::find(own, cut_off) == own.end()) {
            own.push_back(cut_off);  // its files are missing in the folder, but it lies whole beside it
        }
    }
    std::ranges::sort(own);
    found.insert(found.end(), own.begin(), own.end());
    std::vector<ui::CampaignRow> rows;
    auto packages = std::make_shared<std::vector<std::shared_ptr<const campaign::Package>>>();
    for (std::size_t i = 0; i < found.size(); ++i) {
        Listed one = look_at(session, found[i], i >= first_own);
        rows.push_back(std::move(one.row));
        packages->push_back(std::move(one.package));
    }
    const std::shared_ptr<std::vector<std::vector<StoredRun>>> runs = add_runs(session, rows, *packages);
    if (unread || unread_work) {  // the player's own are there and not in the list: a line of it says so
        const std::filesystem::path& held = unread ? folder : work;
        rows.push_back({.title = content::to_utf8(held.filename()),
                        .summary = campaign_words(session, "The folder of your campaigns cannot be read now: ",
                                                  "Der Ordner deiner Kampagnen lässt sich gerade nicht lesen: ") +
                                   content::to_utf8(held),
                        .playable = false});
        packages->emplace_back();
        runs->emplace_back();
    }
    OPENMOO2_LOG_INFO("app", "{} campaigns in {}", rows.size(), log::path_str(folder));
    std::vector<std::string> titles, wrong, checks;  // for the boxes of the check number and of DETAILS
    for (const ui::CampaignRow& row : rows) {
        titles.push_back(row.title);
        wrong.push_back(row.details);
        checks.push_back(row.check);
    }
    std::string nothing =
        campaign_words(session,
                       "There is no campaign yet. Make your own, or put a campaign (a file .omcampaign or a folder) "
                       "into: ",
                       "Es gibt noch keine Kampagne. Mach eine eigene, oder lege eine Kampagne (eine Datei .omcampaign "
                       "oder einen Ordner) hierhin: ") +
        content::to_utf8(folder);
    auto list = std::make_unique<ui::CampaignListScreen>(
        std::move(*art), std::move(rows), std::move(nothing), session.language,
        [&options, &session, packages](std::size_t index, std::size_t level) -> ui::Transition {
            auto started = start_campaign(options, session, (*packages)[index], static_cast<campaign::Level>(level));
            return started ? std::move(*started) : stop_campaign_with(session, started.error());
        });
    session.campaign_files_changed = false;
    list->on_return([&options, &session] {
        if (!std::exchange(session.campaign_files_changed, false)) {
            return ui::Transition::stay();
        }
        auto fresh = open_campaign_list(options, session);
        return fresh ? ui::Transition::replace(std::move(*fresh)) : stop_campaign_with(session, fresh.error());
    });
    list->offer_runs({.go_on =
                          [&options, &session, runs](std::size_t index) {
                              const std::vector<StoredRun>& begun = (*runs)[index];
                              const StoredRun* const open = run_to_go_on(begun);
                              return open == nullptr ? ui::Transition::stay() : go_on_with(options, session, *open);
                          },
                      .stations = [&options, &session, runs](
                                      std::size_t index) { return open_stations(options, session, (*runs)[index]); }});
    list->offer_check([&session, titles, wrong, checks](std::size_t index) {
        // One that was read and lacks room in the game has a check number and no package.
        if (!wrong[index].empty()) {
            return show_campaign_boxes(
                session, {{campaign_words(session, "Details", "Details"), titles[index] + "\n\n" + wrong[index]}}, {});
        }
        const std::string number = ui::grouped_check_number(checks[index]);
        return show_campaign_boxes(session,
                                   {{campaign_words(session, "Check number", "Prüfzahl"),
                                     titles[index] + "\n\n" + number + "\n\n" +
                                         campaign_words(session, "Who sees the same number has the same campaign.",
                                                        "Wer dieselbe Zahl sieht, hat dieselbe Kampagne.")}},
                                   {});
    });
    list->offer_read([&session](const std::string& title, const std::string& text) {
        return show_campaign_boxes(
            session, {{title.empty() ? campaign_words(session, "Campaigns", "Kampagnen") : title, text}}, {});
    });
    if (!folder.empty()) {
        // The editor takes the place of the list; the list comes back anew when it is left.
        const auto edit = [&options, &session](const std::optional<std::filesystem::path>& path) {
            auto editor = open_campaign_editor(options, session, path);
            return editor ? ui::Transition::replace(std::move(*editor))
                          : show_campaign_boxes(
                                session, {{campaign_words(session, "Campaign", "Kampagne"), editor.error()}}, {});
        };
        list->offer_editor({.make = [edit] { return edit(std::nullopt); },
                            .change = [edit, found](std::size_t index) { return edit(found[index]); }});
    }
    return std::unique_ptr<ui::Screen>{std::move(list)};
}

Expected<ui::Transition, std::string> start_campaign(const Options& options, Session& session,
                                                     std::shared_ptr<const campaign::Package> package,
                                                     campaign::Level level, std::string_view answers) {
    session.editor_test.reset();  // the editor names its test after this
    if (is_classic(session)) {
        return Unexpected<std::string>{std::string{kRemakeOnly}};
    }
    if (const std::string error = open_data(options, session); !error.empty()) {
        return Unexpected<std::string>{error};
    }
    if (!script_allowed(session, *package)) {
        // Nothing of a stranger's program runs before the player has said yes to it (#159); whoever comes here from a
        // list, a window or a tool is asked here.
        return ask_for_script(session, *package,
                              [&options, &session, package, level, answers = std::string{answers}](bool yes) {
                                  if (!yes) {
                                      return ui::Transition::stay();
                                  }
                                  auto started = start_campaign(options, session, package, level, answers);
                                  return started ? std::move(*started) : stop_campaign_with(session, started.error());
                              });
    }
    if (std::string wide = without_room(session, *package); !wide.empty()) {
        return Unexpected<std::string>{std::format(
            "{}\n{}", campaign_words(session, "The campaign cannot be played:", "Die Kampagne ist nicht spielbar:"),
            wide)};
    }
    if (const std::string fault = script_that_cannot_start(session, *package, level); !fault.empty()) {
        return Unexpected<std::string>{std::format(
            "{} {}",
            campaign_words(session, "The script of this campaign cannot be used, so it does not begin.",
                           "Das Skript dieser Kampagne lässt sich nicht benutzen, darum beginnt sie nicht."),
            fault)};
    }
    session.campaign_start.reset();
    session.new_game_mods = {};  // of a new game that was not begun: the author sets the rules (S57)
    const std::uint32_t seed = options.seed.value_or(clock_seed());
    const campaign::Campaign& c = package->campaign;
    if (!c.open.levels[static_cast<std::size_t>(level)] && !c.open.at(campaign::StartOption::game_level).asked()) {
        return Unexpected<std::string>{campaign_words(session, "This campaign does not have this difficulty.",
                                                      "Diese Kampagne hat diesen Schwierigkeitsgrad nicht.")};
    }
    if (!answers.empty()) {
        auto choices = campaign::parse_choices(c, answers, level);
        return choices ? begin_campaign_with(options, session, std::move(package), level, seed, std::move(*choices),
                                             beginning(options, session))
                       : Expected<ui::Transition, std::string>{
                             Unexpected<std::string>{std::format("--campaign-choices: {}", choices.error())}};
    }
    return open_campaign_windows(options, session, std::move(package), level, seed, beginning(options, session));
}

// Reads the folder, or the one file, and starts what is in it; `name` is what an error calls it, `answers` those of
// --campaign-choices, `named` = the player gave it on the command line.
Expected<ui::Transition, std::string> start_folder(const Options& options, Session& session,
                                                   const std::filesystem::path& folder, const std::string& name,
                                                   std::string_view answers, bool named) {
    session.editor_test.reset();
    const bool german = session.language == Language::german;
    const bool packed = campaign::is_packed(folder);
    auto files = editor::read_work(folder);
    if (!files) {
        std::error_code ec;
        const auto wrong =
            packed || std::filesystem::exists(folder / "campaign.json", ec) ? std::nullopt : misplaced_in(folder);
        return Unexpected<std::string>{std::format("{}: {}", name,
                                                   wrong    ? misplaced_text(session, *wrong)
                                                   : german ? files.error().de
                                                            : files.error().en)};
    }
    auto package = campaign::open_package(std::move(*files));
    if (!package) {
        std::vector<campaign::Problem> mistakes = package.error();
        std::erase_if(mistakes, [](const campaign::Problem& p) { return p.warning; });  // no reason for a refusal
        return Unexpected<std::string>{
            std::format("{}: {}\n{}", name, campaign_words(session, "it cannot be played:", "sie ist nicht spielbar:"),
                        campaign::sentences_of(mistakes, german))};
    }
    log_warnings(session, **package);
    if (named && !packed) {
        // Who types the name of the folder has decided: mostly its author. One file comes from somebody else, so the
        // player is asked.
        allow_script(session, **package, false);
    }
    return start_campaign(options, session, std::move(*package),
                          campaign::parse_level(options.campaign_level).value_or(campaign::Level::normal), answers);
}

Expected<ui::Transition, std::string> start_campaign_folder(const Options& options, Session& session) {
    // The answers belong to this one start: the list and the tutorial ask again.
    auto started = start_folder(options, session, content::from_utf8(options.campaign),
                                "--campaign " + options.campaign, options.campaign_choices, true);
    if (!started || started->kind != ui::Transition::Kind::push) {
        return started;
    }
    // At startup the script question needs a menu for its colours and for a No.
    auto menu = open_main_menu(options, session);
    if (!menu) {
        return Unexpected<std::string>{menu.error()};
    }
    return ui::Transition::restart(std::move(*menu), std::move(started->next));
}

std::filesystem::path tutorial_folder(const Options& options) {
    for (const std::filesystem::path& all : {shipped_campaigns(options), campaign_folder(options)}) {
        std::error_code ec;
        if (!all.empty() && std::filesystem::exists(all / "tutorial" / "campaign.json", ec)) {
            return all / "tutorial";
        }
    }
    if (options.campaign_dir.empty()) {  // a folder that somebody named needs none
        OPENMOO2_LOG_WARN(
            "app",
            "no tutorial: campaigns/tutorial/campaign.json is neither beside the rule tables nor beside the saves");
    }
    return {};
}

ui::Transition open_tutorial(const Options& options, Session& session) {
    auto started = start_folder(options, session, tutorial_folder(options), "tutorial", {}, false);
    return started ? std::move(*started) : stop_campaign_with(session, started.error());
}

void install_campaigns(const Options& options, Session& session) {
    // Later stations keep the ruler, the banner and the name of the race of the map before.
    session.enter_station = [&options, &session](const std::shared_ptr<const campaign::Package>& package,
                                                 const campaign::Run& run) {
        CampaignSeat seat{.banner = package->campaign.banner};
        if (session.save && !session.save->players.empty()) {
            constexpr std::size_t kBanner = 0x26;
            const save::Player& player = session.save->players.front();
            seat = {.ruler = player.leader,
                    .banner = static_cast<int>(player.raw[kBanner]),
                    .race_name = player.race,
                    .names_unknown = session.names_unknown};
        }
        return enter_campaign_station(options, session, package, run, seat);
    };
}

Expected<std::shared_ptr<const CampaignGame>, std::string> prepare_campaign_map(
    const Session& session, std::shared_ptr<const campaign::Package> package, campaign::Run run, save::SaveFile& game,
    sim::MissionStep& first, const std::vector<int>* marked) {
    auto state = save::to_turn_state(game, "new game");
    if (!state) {
        return Unexpected<std::string>{state.error().message};
    }
    const campaign::Station& station = *package->campaign.station(run.station);
    if (std::string error = wrong_galaxy(session, station, *state); !error.empty()) {
        return Unexpected<std::string>{std::move(error)};
    }
    auto out = std::make_shared<CampaignGame>();
    out->mission = rules_of_map(session, *package, station.map, run.level);
    const bool named = name_places(session, *package, station.map, *state);
    out->state = campaign::start_map(run, out->mission);
    out->package = std::move(package);
    out->run = std::move(run);
    // Names of ships and designs come from the player's data, as in a turn.
    for (auto* fill : {&fill_ship_texts, &fill_ship_names}) {
        if (const std::string error = fill(session, *state); !error.empty()) {
            return Unexpected<std::string>{error};
        }
    }
    // The new game is not the session's yet, so its own nebulae and rules are named.
    if (std::string error = fill_nebulae_of(session, game, new_game_rules(session)->movement.fix_nebula_mark, *state);
        !error.empty()) {
        return Unexpected<std::string>{std::move(error)};
    }
    // Before anything the author has the map do: his events and his script find it there.
    sim::MissionStep brought;
    const campaign::Map& map = out->station().map;
    sim::reserve_map_leaders(*state, map.reserved_leaders);
    campaign::limit_research(*state, *new_game_rules(session), out->mission, out->state,
                             campaign::research_on(out->package->campaign, map), out->run.level, brought);
    if (const campaign::Bring& bring = map.bring; !bring.nothing() || !out->run.bag.ships.empty()) {
        out->along = campaign::bring_along(*state, *new_game_rules(session), out->mission, out->state, out->run.bag,
                                           bring, out->run.level, brought, marked);
        out->chose_leaders = marked != nullptr;
    }
    if (campaign::fleet_ahead(out->package->campaign, out->run.station, out->run.level)) {
        state->players.set_mark(sim::kWatchRefits, static_cast<std::uint32_t>(out->mission.human + 1));
    }
    campaign::watch_leaders(*state, out->mission.human, out->run.bag, out->along);
    campaign::set_knowledge(*state, *new_game_rules(session), out->mission, out->state, map, brought);
    campaign::bring_plans(out->along, out->run.bag, map.bring, *state, *new_game_rules(session), out->mission.human,
                          brought);
    campaign::drop_lost(*state, out->mission.human, out->along);  // the page and the save name what he has now
    if (campaign::script_of(*out->package) == nullptr) {
        first = sim::begin_mission(*state, out->mission, out->state, new_game_rules(session).get());
    } else {
        if (!script_allowed(session, *out->package)) {
            return Unexpected<std::string>{campaign_words(session, "The script of this campaign is not allowed yet.",
                                                          "Das Skript dieser Kampagne ist noch nicht erlaubt.")};
        }
        out->script.mark = campaign::script_mark(*out->package);
        // A campaign does not begin with a script that does not run. One that has begun is played to its end.
        const bool begun = !out->run.results.empty() || out->run.attempts > 1;
        const sim::TurnState new_game = *state;
        const sim::MissionState new_map = out->state;
        campaign::MapScript script({.package = *out->package,
                                    .station = out->station(),
                                    .mission = out->mission,
                                    .level = out->run.level,
                                    .mode = is_classic(session) ? GameMode::classic : GameMode::remake},
                                   out->state, out->script);
        if (!script.start_fault().empty() && !begun) {
            return Unexpected<std::string>{std::format(
                "{} {}",
                campaign_words(session, "The script of this campaign cannot be used, so the map does not begin.",
                               "Das Skript dieser Kampagne lässt sich nicht benutzen, darum beginnt die Karte nicht."),
                script.start_fault())};
        }
        first = script.begin(*state, new_game_rules(session).get());
        if (!script.machine_fault().empty() && begun) {
            OPENMOO2_LOG_ERROR("app", "campaign: map {} begins without its script: {}", out->run.station,
                               script.machine_fault());
            *state = new_game;
            out->state = new_map;
            out->script = {.mark = out->script.mark, .end = campaign::ScriptEnd::fault};
            out->script.state.stop = scripting::ScriptStop{
                .fault = scripting::Fault::machine, .event = scripting::Event::turn_start, .turn = 1};
            first = sim::begin_mission(*state, out->mission, out->state, new_game_rules(session).get());
            first.news.insert(first.news.begin(), {.kind = sim::MissionNews::Kind::script_stopped});
        } else if (!script.machine_fault().empty()) {
            return Unexpected<std::string>{
                std::format("{} {}",
                            campaign_words(session, "This PC cannot run the script of the campaign just now.",
                                           "Dieser PC kann das Skript der Kampagne gerade nicht ausführen."),
                            script.machine_fault())};
        }
    }
    for (const auto& news : first.news) {
        if (news.kind == sim::MissionNews::Kind::message || news.kind == sim::MissionNews::Kind::script_stopped) {
            out->opening.push_back(news);
        }
    }
    first.journal.insert(first.journal.begin(), brought.journal.begin(), brought.journal.end());
    first.game_changed = first.game_changed || brought.game_changed;
    // An order of the start may have taken some of them away again: the page must not say that they are here.
    for (std::size_t i = 0; i < out->state.arrivals.size() && i < out->along.ships.size(); ++i) {
        if (out->state.arrivals[i] < 0) {
            out->along.gone.push_back(static_cast<int>(i) + 1);
        }
    }
    out->state.arrivals.clear();  // the start is over: from now on they are ships as all others
    if (!out->along.ships.empty()) {
        // Starting orders can change the fleet and its command allowance.
        out->along.command_cost = state->players.u16(out->mission.human, 0xBC);
    }
    if (first.game_changed || named || state->players.marks() != game.campaign_marks.players) {
        if (auto error = save::apply_turn_state(game, *state, "new game")) {
            return Unexpected<std::string>{error->message};
        }
    }
    return std::shared_ptr<const CampaignGame>{std::move(out)};
}

// ---- playing ----

std::optional<CampaignTurn> campaign_turn(const Session& session, sim::TurnState& state, GameEnd& end,
                                          const sim::TurnRules& rules, ScriptedTurn* script) {
    if (!session.campaign) {
        return std::nullopt;
    }
    const GameEnd found = std::exchange(end, GameEnd{});
    sim::UsualEnd usual = sim::UsualEnd::none;
    if (found.over) {
        // The council's choice stays noted for ever: without this every later turn would end the game again.
        // And nobody talks to anybody after a ruling: it goes on as after a meeting that elected no one.
        if (state.council.winner != -1) {
            state.council.winner = -1;
            state.council.session = state.diplomacy.mode = sim::council_in_session;
        }
        constexpr int kBeatInvaders = 0x1F0;
        const bool lost = !found.ending || *found.ending == ui::EndingCase::no_human_left ||
                          *found.ending == ui::EndingCase::council_won_by_other ||
                          (*found.ending == ui::EndingCase::antaran_homeworld &&
                           state.players.u8(session.campaign->mission.human, kBeatInvaders) == 0);
        usual = lost ? sim::UsualEnd::human_lost : sim::UsualEnd::human_won;
        OPENMOO2_LOG_INFO("app", "campaign: the game's own end ({}) is left to the campaign", found.reason);
    }
    CampaignTurn out;
    auto after = script != nullptr ? script->after() : std::make_shared<CampaignGame>(*session.campaign);
    // Its goals may hang on what only the script did: without it the map must still come to an end.
    after->mission.usual_victory_too = after->script.gone();
    out.step = script != nullptr ? script->end(state, usual, rules)
                                 : sim::evaluate_mission(state, after->mission, after->state, usual, &rules);
    // A script that has stopped at the end of this very turn: the victory of the turn counts already, or the council
    // would have to elect the player once more.
    if (after->script.gone() && usual == sim::UsualEnd::human_won && after->state.result.empty()) {
        after->state.result = sim::kMissionWon;
        OPENMOO2_LOG_INFO("app", "campaign: the script has ended in this turn, so the game's own victory wins the map");
    }
    out.step.game_changed = out.step.game_changed || found.over;
    after->answer_later = false;
    out.after = std::move(after);
    return out;
}

void store_campaign_turn(Session& session, CampaignTurn turn) {
    session.campaign = std::move(turn.after);
    note_orders(session, session.save ? std::int64_t{save::full_stardate(*session.save)} : kStartStardate, turn.step);
    for (std::string& report : news_reports(session, *session.campaign, turn.step.news)) {
        session.pending_reports.push_back(std::move(report));
    }
    note_played_turn(session);
}

bool campaign_map_ended(const Session& session) noexcept {
    return session.campaign && session.campaign->map_ended();
}

bool arm_loaded_briefing(Session& session, ui::Screen& map) {
    if (!session.campaign || campaign_map_ended(session) || !session.save) {
        return false;
    }
    OPENMOO2_LOG_DEBUG("app", "campaign: loaded at the start of a map, the briefing comes again");
    arm_briefing(session, map);
    return true;
}

void arm_campaign_end(Session& session, ui::Screen& map) {
    if (auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(&map); galaxy != nullptr && campaign_map_ended(session)) {
        galaxy->set_start_prompt([&session](ui::GalaxyMapScreen& self) { return end_prompt(session, self); });
    }
}

ui::Transition open_campaign_goals(Session& session, ui::Screen* map) {
    if (!session.campaign) {
        return ui::Transition::stay();
    }
    // Who has won and plays on can go on with the story from here; not in the middle of a turn that waits.
    const bool asks = session.campaign->state.play_on == sim::PlayOn::chosen && !session.turn &&
                      static_cast<int>(session.viewer) == session.campaign->mission.human;
    std::function<ui::Transition()> then;
    if (asks) {
        auto* const under = dynamic_cast<ui::GalaxyMapScreen*>(map);
        then = [&session, under] { return ask_to_play_on(session, nullptr, under); };
    }
    auto art = session.assets ? ui::load_metal_art(*session.assets)
                              : Unexpected<std::string>{std::string{"no data folder is open"}};
    if (!art) {
        OPENMOO2_LOG_WARN("app", "campaign: the goals come as plain boxes: {}", art.error());
        return show_campaign_boxes(session, goal_boxes(session, *session.campaign), std::move(then));
    }
    auto window = std::make_unique<ui::ModPageScreen>(std::move(*art), goals_page(session, *session.campaign),
                                                      session.language, ui::GoalsWindow{std::move(then)});
    window->set_page_source(
        [&session] { return session.campaign ? goals_page(session, *session.campaign) : ui::ModPage{}; });
    return ui::Transition::push(std::move(window));
}

void arm_recap(Session& session, ui::Screen& map) {
    auto* const galaxy = dynamic_cast<ui::GalaxyMapScreen*>(&map);
    // At the start of a map the briefing comes again, and a guide says itself what is to be done.
    if (galaxy == nullptr || !session.campaign || !session.comforts.campaign_goals || campaign_map_ended(session) ||
        guide_speaks(*session.campaign) || !session.save || save::full_stardate(*session.save) <= kStartStardate) {
        return;
    }
    galaxy->set_start_prompt([&session, next = galaxy->start_prompt()](ui::GalaxyMapScreen& self) {
        self.set_start_prompt(next);  // what else waits comes behind it
        return show_campaign_boxes(session, {recap_box(session, *session.campaign)}, {});
    });
}

// ---- saving ----

bool campaign_forbids_saving(const Session& session) noexcept {
    return session.campaign && session.campaign->package->campaign.saving == campaign::Saving::never;
}

std::string campaign_saving_text(const Session& session) {
    if (editor_test_runs(session)) {
        return campaign_words(session, "This is a test of your campaign, nothing of it is saved.",
                              "Das ist ein Test deiner Kampagne, davon wird nichts gespeichert.");
    }
    return campaign_words(session, "This campaign is played in one go, it cannot be saved.",
                          "Diese Kampagne spielst du ohne Unterbrechung, sie lässt sich nicht speichern.");
}

std::string campaign_leave_text(const Session& session, bool to_menu) {
    if (!to_menu) {
        return render::utf8_to_font_text(campaign_words(session, "Do you want to end this for good? Nothing is saved.",
                                                        "Willst du das hier endgültig beenden? Es wird nichts "
                                                        "gespeichert."));
    }
    if (editor_test_runs(session)) {
        return render::utf8_to_font_text(campaign_words(session,
                                                        "Do you want to end the test and go back to the editor?",
                                                        "Willst du den Test beenden und zum Editor zurück?"));
    }
    return render::utf8_to_font_text(
        campaign_words(session, "Do you want to end this and go back to the main menu? Nothing is saved.",
                       "Willst du aufhören und zum Hauptmenü zurück? Es wird nichts gespeichert."));
}

void write_campaign(const Session& session, const save::SaveFile* game, save::Sidecar& sidecar) {
    if (!session.campaign) {
        return;
    }
    sidecar.campaign_run = campaign::run_lines(session.campaign->run);
    sidecar.campaign_map = campaign::mission_lines(session.campaign->state);
    if (game != nullptr) {
        const auto marks =
            campaign::mark_lines({.ships = game->campaign_marks.ships, .players = game->campaign_marks.players});
        sidecar.campaign_map.insert(sidecar.campaign_map.end(), marks.begin(), marks.end());
    }
    for (std::string& line : campaign::script_lines(session.campaign->script)) {
        sidecar.campaign_map.push_back(std::move(line));
    }
    if (session.campaign->guide_step > 0) {
        sidecar.campaign_map.push_back(campaign::guide_line(session.campaign->guide_step));
    }
    if (const int shift = date_shift(session); shift != 0) {
        sidecar.campaign_map.push_back(campaign::date_line(campaign::kUsualDate + shift));
    }
    for (std::string& line : campaign::bag_lines(campaign::kAlongWord, session.campaign->along)) {
        sidecar.campaign_map.push_back(std::move(line));
    }
    const bool start = game && save::full_stardate(*game) == kStartStardate;
    sidecar.campaign_briefing = campaign::briefing_lines(session.campaign->run, session.campaign->state);
    sidecar.campaign_pick.clear();
    if (start && session.campaign->chose_leaders) {
        sidecar.campaign_pick = campaign::pick_lines(session.campaign->run, session.campaign->along);
    }
    sidecar.campaign_more = campaign::more_lines(
        session.campaign->run, game != nullptr ? game->campaign_marks.players : std::vector<std::uint32_t>{},
        start ? &session.campaign->opening : nullptr);
    sidecar.campaign_came = campaign::came_lines(
        session.campaign->run, game != nullptr ? game->campaign_marks.ships : std::vector<std::uint32_t>{});
    sidecar.campaign_card = campaign::card_lines(session.campaign->run);
    if (const std::int64_t seconds = session.play_time.seconds(); game != nullptr && seconds > 0) {
        sidecar.campaign_card = campaign::card_lines(
            session.campaign->run,
            campaign::Playing{.turn = std::int64_t{save::full_stardate(*game)} - kStartStardate, .seconds = seconds});
    }
    sidecar.campaign_files = campaign::pack_files(session.campaign->package->files);
}

void restore_play_time(Session& session) {
    if (!session.campaign || !session.sidecar || !session.save) {
        return;
    }
    const std::int64_t turn = std::int64_t{save::full_stardate(*session.save)} - kStartStardate;
    const std::int64_t seconds = campaign::seconds_played(session.sidecar->campaign_card, session.campaign->run, turn);
    // A save of the first turn that says nothing is no older one: nothing was played yet.
    session.play_time.begin(seconds < 0 && turn == 0 ? 0 : seconds);
}

namespace {

// Older saves have the events that fired, but no list of messages. Never run the orders again.
void old_opening(CampaignGame& game) {
    std::size_t done = 0;
    std::vector<bool> seen(game.state.goals.size());
    const auto messages = [&](const auto& self, const std::vector<sim::CampaignOrder>& orders) -> void {
        for (const auto& order : orders) {
            if (done == sim::kMissionOrdersPerTurn) {
                break;
            }
            ++done;
            if (order.kind == sim::CampaignOrderKind::message) {
                game.opening.push_back({.kind = sim::MissionNews::Kind::message, .who = order.who, .text = order.text});
            } else if (order.kind == sim::CampaignOrderKind::end_goal && order.state == sim::GoalState::reached) {
                const auto goal = static_cast<std::size_t>(order.index);
                if (goal < seen.size() && !seen[goal] && game.state.goals[goal].state == sim::GoalState::reached) {
                    seen[goal] = true;
                    self(self, game.mission.goals[goal].then);
                }
            }
        }
    };
    messages(messages, game.mission.at_start);
    for (std::size_t i = 0; i < game.state.triggers.size(); ++i) {
        if (game.state.triggers[i].times > 0) {
            messages(messages, game.mission.triggers[i].then);
        }
    }
    for (const auto& text : game.script.first_texts) {
        game.opening.push_back({.kind = sim::MissionNews::Kind::message, .text = text, .script = true});
    }
    if (game.script.end == campaign::ScriptEnd::fault) {
        game.opening.push_back({.kind = sim::MissionNews::Kind::script_stopped});
    }
}

// Older saves can lack the watch on waiting leaders or offer several random projects in one field.
void tidy_campaign_save(save::SaveFile& game, const CampaignGame& map, const PlayRules* rules) {
    auto state = save::to_turn_state(game);
    if (!state) {
        return;  // the load refuses such a file anyway
    }
    if (campaign::fleet_ahead(map.package->campaign, map.run.station, map.run.level)) {
        state->players.set_mark(sim::kWatchRefits, static_cast<std::uint32_t>(map.mission.human + 1));
    }
    campaign::watch_leaders(*state, map.mission.human, map.run.bag, map.along);
    bool changed = state->players.marks() != game.campaign_marks.players;
    if (rules) {
        for (int player = 0; player < state->num_players; ++player) {
            if (sim::tidy_campaign_offers(state->players, player, rules->research)) {
                changed = true;
            }
        }
    }
    const int dropped = sim::tidy_ship_orders(*state);
    if (!changed && dropped == 0) {
        return;
    }
    if (const auto error = save::apply_turn_state(game, *state)) {
        OPENMOO2_LOG_WARN("app", "campaign of the save: could not apply repairs: {}", error->message);
        return;
    }
    if (dropped != 0) {
        OPENMOO2_LOG_INFO("app", "campaign of the save: {} orders without a ship are gone", dropped);
    }
}

}  // namespace

Expected<std::shared_ptr<const CampaignGame>, std::string> read_campaign_game(const Session& session,
                                                                              const save::Sidecar& sidecar,
                                                                              save::SaveFile& game) {
    const bool run_there = !sidecar.campaign_run.empty(), map_there = !sidecar.campaign_map.empty(),
               files_there = !sidecar.campaign_files.empty();
    if (!run_there && !map_there && !files_there) {
        return std::shared_ptr<const CampaignGame>{};
    }
    const auto damaged = [](std::string_view what) {
        return Unexpected<std::string>{std::format("the campaign of this save is damaged: {}", what)};
    };
    if (!run_there || !map_there || !files_there) {
        return damaged("a part of it is missing");
    }
    auto files = campaign::unpack_files(sidecar.campaign_files);
    if (!files) {
        return damaged(files.error());
    }
    auto package = campaign::open_package(std::move(*files), campaign::FilesFrom::save);
    if (!package) {
        const auto mistake =
            std::ranges::find_if(package.error(), [](const campaign::Problem& p) { return !p.warning; });
        return damaged(mistake == package.error().end() ? std::string{}
                                                        : mistake->sentence(session.language == Language::german));
    }
    for (const campaign::Problem& warning : (*package)->warnings) {
        OPENMOO2_LOG_INFO("app", "campaign of the save: {}", log::untrusted(warning.sentence(), 400));
    }
    auto run = campaign::parse_run(sidecar.campaign_run);
    auto state = campaign::parse_mission(sidecar.campaign_map);
    if (!run || !state) {
        return damaged(!run ? run.error() : state.error());
    }
    campaign::Run* const with_card = &*run;
    campaign::read_card(sidecar.campaign_card, std::span{&with_card, 1});
    // The answers of the start make the campaign that is played (campaign/start.hpp).
    if (const std::string error = campaign::check_run(**package, *run); !error.empty()) {
        return damaged(error);
    }
    *package = campaign::settled(*package, *run);
    const campaign::Campaign& c = (*package)->campaign;
    const campaign::Station* station = c.station(run->station);
    if (station == nullptr || station->kind != campaign::StationKind::map) {
        return damaged("the run does not belong to the files");
    }
    auto out = std::make_shared<CampaignGame>();
    out->mission = rules_of_map(session, **package, station->map, run->level);
    if (!sim::fits_mission(out->mission, *state)) {
        return damaged("the goals do not belong to the map");
    }
    for (const sim::MapCount& row : state->counts.rows()) {
        // The star behind the last one is the home of the invaders.
        const bool battle = row.kind == sim::MapCountKind::battle_won || row.kind == sim::MapCountKind::battle_drawn;
        if (battle && row.detail > static_cast<int>(game.stars.size())) {
            return damaged(std::format("a battle at star {}, there are {}", row.detail, game.stars.size()));
        }
    }
    auto marks = campaign::parse_marks(sidecar.campaign_map, out->mission.groups);
    if (!marks) {
        return damaged(marks.error());
    }
    campaign::MapMore more = campaign::parse_more(sidecar.campaign_more, *run);
    for (std::size_t word = 0; word < more.hired.size(); ++word) {
        const std::size_t at = static_cast<std::size_t>(sim::kHiredMarks) + word;
        if (more.hired[word] != 0) {
            marks->players.resize(std::max(marks->players.size(), at + 1));
            marks->players[at] = more.hired[word];
        }
    }
    if (marks->ships.size() > game.ships.size()) {
        return damaged(std::format("a mark at ship {}, there are {}", marks->ships.size() - 1, game.ships.size()));
    }
    std::vector<int> came = campaign::parse_came(sidecar.campaign_came, *run);
    if (!came.empty() && static_cast<std::size_t>(came.back()) >= game.ships.size()) {
        OPENMOO2_LOG_WARN("app",
                          "campaign: the ships that came along do not fit the game ({} of {}), they are left out",
                          came.back(), game.ships.size());
        came.clear();  // a part that may be missing costs no save
    }
    for (const int slot : came) {  // they keep a better drive (#2885); a save from before does not tell them
        const auto at = static_cast<std::size_t>(slot);
        marks->ships.resize(std::max(marks->ships.size(), at + 1));
        marks->ships[at] |= sim::kShipBroughtBit;
    }
    game.campaign_marks = {.ships = std::move(marks->ships), .players = std::move(marks->players)};
    out->state = std::move(*state);
    // Without them, or when they do not fit, the pages of the briefing hang on the variables as they are now.
    out->state.briefed = campaign::parse_briefing(sidecar.campaign_briefing, *run);
    if (!sim::fits_mission(out->mission, out->state)) {
        OPENMOO2_LOG_WARN("app", "campaign: what the briefing was told with does not fit the map, it is left out");
        out->state.briefed.clear();
    }
    sim::note_briefed(out->mission, out->state);
    const auto step = campaign::parse_guide_step(sidecar.campaign_map, station->map.guide.steps.size());
    if (!step) {
        return damaged(step.error());
    }
    out->guide_step = *step;
    auto along = campaign::parse_along(sidecar.campaign_map, &run->bag);
    if (!along) {
        return damaged(along.error());
    }
    out->along = std::move(*along);
    out->script = campaign::parse_script(sidecar.campaign_map, **package);
    out->package = std::move(*package);
    out->run = std::move(*run);
    if (save::full_stardate(game) == kStartStardate) {
        // The arrivals in MISN remain authoritative, including in an older save.
        out->chose_leaders = sidecar.campaign_pick == campaign::pick_lines(out->run, out->along);
        // A word that is no text of the campaign would be shown as it stands there, in the campaign's own box.
        const auto known = [&](const sim::MissionNews& news) {
            return news.kind != sim::MissionNews::Kind::message ||
                   out->package->texts.has(news.text, out->package->campaign.default_language);
        };
        if (more.opening && std::ranges::all_of(*more.opening, known)) {
            out->opening = std::move(*more.opening);
        } else {
            old_opening(*out);
        }
    }
    tidy_campaign_save(game, *out, rules_of_file(session, sidecar.options, sidecar.rule_changes, true).get());
    return std::shared_ptr<const CampaignGame>{std::move(out)};
}

}  // namespace openmoo2::app
