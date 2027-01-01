// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/campaign_editor.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <format>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "campaign_boxes.hpp"
#include "campaign_script.hpp"
#include "campaign_start.hpp"
#include "game_inputs.hpp"
#include "job_memory.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/editor/plain_words.hpp"
#include "openmoo2/editor/rule_forms.hpp"
#include "openmoo2/editor/work.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/race_description.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/map_values.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kRaceNameString = 645;  // in the player's own list of names

std::uint32_t clock_seed() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

// What the guide wants to know of a galaxy, out of the finished new game.
editor::GalaxyFacts facts_of(const save::SaveFile& game, const sim::GameState& state, std::string fingerprint) {
    editor::GalaxyFacts out;
    out.width = state.galaxy.width;
    out.height = state.galaxy.height;
    out.fingerprint = std::move(fingerprint);
    for (const sim::Star& s : state.galaxy.stars) {
        out.stars.push_back({.x = s.x, .y = s.y, .spectral = s.spectral, .size = s.size, .name = s.name});
    }
    for (const save::Planet& p : game.planets) {
        if (p.star < out.stars.size() && p.kind != 0) {
            constexpr std::uint8_t kPlanet = 3;  // 1 asteroids, 2 a gas giant
            ++out.stars[p.star].bodies;
            out.stars[p.star].good += p.kind == kPlanet && p.base_food > 0 ? 1 : 0;
        }
    }
    for (const sim::ColonySite& colony : state.colonies) {
        if (colony.star < out.stars.size() && out.stars[colony.star].home < 0) {
            out.stars[colony.star].home = colony.owner;
        }
    }
    for (const sim::Ship& ship : state.ships) {
        if (ship.mode == 0 && ship.star_or_trip < out.stars.size() && state.layout.from_guardian(ship.owner)) {
            out.stars[ship.star_or_trip].guarded = true;
        }
    }
    return out;
}

// Makes the galaxy of a plan the way a campaign starts its map, so the author sees the very one the player will find.
Expected<editor::GalaxyFacts, editor::Words> look_at_galaxy(const Options& options, Session& session, editor::Plan plan,
                                                            const std::string& rules) {
    // Only what decides about the galaxy, with a goal that makes the campaign whole.
    plan.title = plan.begin = plan.end = "-";
    plan.fingerprint.clear();
    plan.tasks = {{.id = "goal", .card = editor::Card::survive, .count = 1}};
    for (editor::Rival& r : plan.rivals) {
        r.strength = editor::Strength::equal;
    }
    auto document = editor::new_document(plan);
    if (!document) {
        return Unexpected<editor::Words>{document.error()};
    }
    if (auto said = parse_json(rules); !rules.empty() && said.value) {  // the campaign's own
        if (const auto done = document->change(
                "rules", {editor::set_value({std::string{"campaign.json"}, std::string{"rules"}}, *said.value)});
            !done) {
            return Unexpected<editor::Words>{done.error()};
        }
    }
    auto package = campaign::open_package(document->files());
    if (!package) {
        return Unexpected<editor::Words>{
            {campaign::sentences_of(package.error()), campaign::sentences_of(package.error(), true)}};
    }
    std::optional<editor::GalaxyFacts> found;
    const std::string fault =
        look_at_campaign_map(options, session, **package, [&](const save::SaveFile& game, const sim::TurnState& state) {
            const auto view = save::to_game_state(game, "new game");
            if (!view) {
                return view.error().message;
            }
            found = facts_of(game, *view, campaign::map_fingerprint(state));
            for (int e = 0; e < state.num_players; ++e) {
                constexpr int kRestrictedMenu = 0x8B2;  // docs/re/diplomacy-audience.md: war, peace and nothing else
                found->no_treaties.push_back(state.players.u8(e, kRestrictedMenu) == 1);
            }
            return std::string{};
        });
    if (!fault.empty() || !found) {  // the cause has one language only, often that of the programmers
        OPENMOO2_LOG_WARN("app", "campaign editor: the galaxy of a map cannot be made: {}", log::untrusted(fault, 200));
        return Unexpected<editor::Words>{
            {"The galaxy of this map cannot be made. The log file of the program says why.",
             "Die Galaxie dieser Karte lässt sich nicht machen. Warum, steht in der Protokolldatei des Programms."}};
    }
    return std::move(*found);
}

// Names and descriptions of the thirteen peoples.
std::shared_ptr<const ui::EditorNames> names_of_races(const Session& session) {
    auto out = std::make_shared<ui::EditorNames>();
    out->money = ui::money_unit(unit_language(session));
    if (const auto strings = session.assets->e_strings()) {
        for (std::size_t r = 0; r < ui::kEditorRaces; ++r) {
            if (const auto name = (*strings)->at(kRaceNameString + r)) {
                out->races[r] = data_name(session, *name);
            }
        }
    }
    // What goals and events speak of, by the numbers of the file.
    const campaign::NameSource names = data_names_of(session);
    const auto list = [](const std::function<std::string(int)>& name, int most) {
        std::vector<std::string> all;
        for (int n = 0; n <= most; ++n) {
            all.push_back(name ? name(n) : std::string{});
        }
        return all;
    };
    constexpr int kHulls = 6;
    out->technologies = list(names.technology, editor::kMostTechnology);
    out->buildings = list(names.building, editor::kMostBuilding);
    out->leaders = list(names.leader, editor::kMostLeader);
    out->hulls = list(names.hull, kHulls - 1);
    const auto data = content::load_new_game_data(*session.files);
    const auto texts = content::load_race_texts(*session.files, session.assets->language());
    if (data && texts && session.rules) {
        for (std::size_t r = 0; r < std::min(data->picks.size(), ui::kEditorRaces); ++r) {
            out->about[r] =
                data_name(session, sim::describe_race(data->picks[r], new_game_race_rules(session), *texts));
        }
    }
    return out;
}

ui::Transition start_test(const Options& options, Session& session, const std::shared_ptr<ui::EditorDesk>& desk);

// The words of the box for two versions, and its two answers: keep, take.
std::pair<std::string, std::vector<ui::ChoiceOption>> version_question(bool german, const editor::Choice& choice) {
    const auto say = [german](std::string_view en, std::string_view de) { return std::string{german ? de : en}; };
    // "3 texts", "1 station"
    const auto count = [&say](std::size_t n, std::string_view one_en, std::string_view more_en, std::string_view one_de,
                              std::string_view more_de) {
        return std::format("{} {}", n, n == 1 ? say(one_en, one_de) : say(more_en, more_de));
    };
    std::vector<std::string> parts;
    if (choice.difference.texts > 0) {
        parts.push_back(count(choice.difference.texts, "text", "texts", "Text", "Texten"));
    }
    if (choice.difference.stations > 0) {
        parts.push_back(count(choice.difference.stations, "station", "stations", "Station", "Stationen"));
    }
    if (choice.difference.other || parts.empty()) {
        parts.push_back(say("other parts", "anderen Teilen"));
    }
    std::string differ = parts.front();
    for (std::size_t i = 1; i < parts.size(); ++i) {
        differ += (i + 1 == parts.size() ? say(" and ", " und ") : std::string{", "}) + parts[i];
    }
    const std::string mine = choice.mine_time.empty() ? say("not saved yet", "noch nicht gespeichert")
                                                      : say("saved ", "gespeichert ") + choice.mine_time;
    const std::string theirs = choice.gone                  ? say("its files are gone", "ihre Dateien sind weg")
                               : choice.theirs_time.empty() ? say("time unknown", "Zeit unbekannt")
                                                            : say("saved ", "gespeichert ") + choice.theirs_time;
    std::string text = std::format("{}\n\n{}: {}\n{}: {}",
                                   say("The folder of this campaign has another version than the editor.",
                                       "Der Ordner dieser Kampagne hat eine andere Fassung als der Editor."),
                                   say("In the editor", "Im Editor"), mine, say("In the folder", "Im Ordner"), theirs);
    if (choice.third_time) {
        text += "\n" + say("A third version, saved ", "Eine dritte Fassung, gespeichert ") + *choice.third_time +
                say(", is kept as well.", ", bleibt auch erhalten.");
    }
    if (!choice.gone) {
        text += std::format(
            "\n{} {}.\n\n{} copies/{}. {}", say("They differ in", "Sie unterscheiden sich in"), differ,
            say("Nothing is lost: the version you do not choose is kept whole, as a file with your campaigns, and its "
                "name is shown to you then. The folder:",
                "Nichts geht verloren: Die Fassung, die du nicht wählst, bleibt ganz erhalten, als Datei bei deinen "
                "Kampagnen, und ihr Name wird dir dann gezeigt. Der Ordner:"),
            path_to_text(choice.copies.filename()), say("Any zip program opens it.", "Jedes Zip-Programm öffnet sie."));
    }
    std::vector<ui::ChoiceOption> options;
    options.push_back({.text = say("Keep the version of the editor", "Die Fassung des Editors behalten")});
    options.push_back({.text = say("Take the version of the folder", "Die Fassung des Ordners nehmen"),
                       .reason = choice.can_take ? std::string{}
                                 : choice.gone   ? say("There is nothing in the folder.", "Im Ordner liegt nichts.")
                                 : choice.half   ? say("Some of its files are new and some are old.",
                                                       "Einige ihrer Dateien sind neu, andere alt.")
                                               : say("The editor cannot open it.", "Der Editor kann sie nicht öffnen."),
                       .open = choice.can_take});
    return {std::move(text), std::move(options)};
}

// Which of two versions of a campaign goes on: when each was saved, how far they differ, and where the other one lies
// afterwards.
ui::Transition version_box(Session& session, const editor::Choice& choice, std::function<void(bool take)> answer) {
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        OPENMOO2_LOG_WARN("app", "campaign editor: no box for two versions: {}", !art ? art.error() : fonts.error());
        return ui::Transition::stay();
    }
    const auto say = [&session](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    const auto [text, options] = version_question(session.language == Language::german, choice);
    std::vector<ui::ChoiceOption> shown;
    for (const ui::ChoiceOption& o : options) {
        shown.push_back(
            {.text = render::utf8_to_font_text(o.text), .reason = render::utf8_to_font_text(o.reason), .open = o.open});
    }
    return ui::Transition::push(std::make_unique<ui::ChoiceBoxScreen>(
        *art, *fonts,
        ui::ChoiceBoxScreen::Words{.title = render::utf8_to_font_text(say("Two versions", "Zwei Fassungen")),
                                   .text = render::utf8_to_font_text(text),
                                   .back = render::utf8_to_font_text(say("Back", "Zurück")),
                                   .next = render::utf8_to_font_text(say("Next", "Weiter"))},
        std::move(shown),
        ui::ChoiceBoxScreen::Hooks{.choose =
                                       [answer = std::move(answer)](std::size_t option) {
                                           answer(option == 1);
                                           return ui::Transition::pop();
                                       },
                                   .leave = [] { return ui::Transition::pop(); }},
        ui::BoxPlace::screen));
}

// The screen of a desk; the desk goes on when the screen comes back after a test.
Expected<std::unique_ptr<ui::Screen>, std::string> screen_of(const Options& options, Session& session,
                                                             std::shared_ptr<ui::EditorDesk> desk) {
    auto art = ui::load_editor_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    ui::EditorHost host;
    host.play = [&options, &session, desk] { return start_test(options, session, desk); };
    host.leave = [&options, &session] {
        auto list = open_campaign_list(options, session);
        return list ? ui::Transition::replace(std::move(*list)) : ui::Transition::pop();
    };
    host.show_box = [&session](const std::string& title, const std::string& text) {
        return show_campaign_boxes(session, {{title, text}}, {});
    };
    host.new_seed = clock_seed;
    host.choose_version = [&session](const editor::Choice& choice, std::function<void(bool)> answer) {
        return version_box(session, choice, std::move(answer));
    };
    return ui::open_editor_page(std::move(*art), names_of_races(session), std::move(desk), session.language,
                                std::move(host));
}

// From the test game to the page it was started from.
ui::Transition back_to_desk(const Options& options, Session& session, const std::shared_ptr<ui::EditorDesk>& desk) {
    const auto test = std::exchange(session.editor_test, nullptr);  // it holds what runs here
    session.campaign.reset();
    session.campaign_start.reset();
    session.run = {};
    auto menu = open_main_menu(options, session);
    if (!menu) {
        return stop_campaign_with(session, menu.error());
    }
    auto screen = screen_of(options, session, desk);
    if (!screen) {
        return stop_campaign_with(session, screen.error());
    }
    OPENMOO2_LOG_INFO("app", "campaign editor: back from the test");
    return ui::Transition::restart(std::move(*menu), std::move(*screen)).fading(true, true);
}

// Plays the campaign as it is now. It leaves no trace, so nothing of it can be taken for a real run.
// A script cannot be written here, so one that is there came with somebody's files: it is asked for once at a desk, and
// whoever then works on it is not asked after every change (#159).
ui::Transition start_test(const Options& options, Session& session, const std::shared_ptr<ui::EditorDesk>& desk) {
    const auto tell = [&](const std::string& text) {
        return show_campaign_boxes(session, {{campaign_words(session, "Campaign", "Kampagne"), text}}, {});
    };
    auto package = campaign::open_package(desk->work->document().files());
    if (!package) {
        const auto mistake = std::ranges::find(package.error(), false, &campaign::Problem::warning);
        return tell(mistake == package.error().end()
                        ? std::string{}
                        : editor::plain_words(*mistake, session.language == Language::german));
    }
    auto test = std::make_shared<campaign::Package>(**package);
    test->campaign.saving = campaign::Saving::never;
    const std::string id = test->campaign.id;
    if (!desk->script_known && !script_allowed(session, *test)) {
        auto question = ask_for_script(session, *test, [&options, &session, desk](bool yes) {
            desk->script_known = yes;
            return yes ? start_test(options, session, desk) : ui::Transition::stay();
        });
        return question ? std::move(*question) : tell(question.error());
    }
    desk->script_known = true;
    allow_script(session, *test, false);
    auto started = start_campaign(options, session, std::move(test), campaign::Level::normal);
    if (!started) {
        return tell(started.error());
    }
    session.editor_test = std::make_shared<const EditorTest>(EditorTest{
        .campaign = id, .back = [&options, &session, desk] { return back_to_desk(options, session, desk); }});
    OPENMOO2_LOG_INFO("app", "campaign editor: a test of {} begins", log::untrusted(id, 80));
    return std::move(*started);
}

}  // namespace

Expected<std::unique_ptr<ui::Screen>, std::string> open_campaign_editor(
    const Options& options, Session& session, const std::optional<std::filesystem::path>& folder) {
    const auto say = [&](std::string_view en, std::string_view de) {
        return Unexpected<std::string>{campaign_words(session, en, de)};
    };
    if (session.program_is_classic()) {
        return say("The campaign editor is a part of the Remake; Classic is the original game.",
                   "Der Kampagnen-Editor gehört zum Remake; Classic ist das Originalspiel.");
    }
    if (!session.files || !session.assets || !session.rules) {
        return say("The campaign editor needs the data of the game.", "Der Kampagnen-Editor braucht die Spieldaten.");
    }
    const std::filesystem::path campaigns = campaign_folder(options);
    if (campaigns.empty()) {
        return say("There is no folder to keep campaigns in. Name one with --campaign-dir.",
                   "Es gibt keinen Ordner für Kampagnen. Nenne einen mit --campaign-dir.");
    }
    const editor::Work::Look look = [&options, &session](const editor::Plan& plan, const std::string& rules) {
        return look_at_galaxy(options, session, plan, rules);
    };
    auto desk = std::make_shared<ui::EditorDesk>();
    if (folder) {
        auto work = editor::Work::open(*folder, campaigns, look);
        if (!work) {
            return say(work.error().en, work.error().de);
        }
        desk->work = std::move(*work);
        // The guide for one map; everything else is a picture of several stations.
        if (!desk->work->guide_shows_all()) {
            desk->place.page = ui::EditorPage::chart;
        }
    } else {
        auto work = editor::Work::begin(session.language == Language::german ? "de" : "en", campaigns,
                                        options.seed.value_or(clock_seed()), look);
        if (!work) {
            return say(work.error().en, work.error().de);
        }
        desk->work = std::move(*work);
    }
    session.editor_desk = desk;
    return screen_of(options, session, std::move(desk));
}

std::string save_open_editor(Session& session) {
    const std::shared_ptr<ui::EditorDesk> desk = session.editor_desk.lock();
    if (!desk || !desk->work) {
        return {};
    }
    desk->work->finish_typing();  // a text that was just emptied is none, or gets its words back
    const bool kept = desk->work->rescue();
    const editor::Words &beside = desk->work->beside(), &why = desk->work->why();
    if (kept && beside.empty()) {
        // What the page would have said a moment later nobody would read any more.
        const editor::Words note = desk->work->take_note();
        return note.empty()
                   ? std::string{}
                   : std::format("{} {}", campaign_words(session, note.en, note.de),
                                 campaign_words(session, "Do you want to leave?", "Willst du das Programm verlassen?"));
    }
    if (kept) {  // it is not lost, but the player must know where it is
        return campaign_words(session,
                              std::format("There are two versions of your campaign, and you have not chosen yet. {} Do "
                                          "you want to leave?",
                                          beside.en),
                              std::format("Von deiner Kampagne gibt es zwei Fassungen, und du hast noch nicht gewählt. "
                                          "{} Willst du das Programm verlassen?",
                                          beside.de));
    }
    return std::format("{} {} {}",
                       campaign_words(session, "Your campaign in the editor is not saved.",
                                      "Deine Kampagne im Editor ist nicht gespeichert."),
                       campaign_words(session, why.en, why.de),
                       campaign_words(session, "Do you want to leave all the same and lose the last changes?",
                                      "Willst du das Programm trotzdem verlassen und die letzten Änderungen "
                                      "verlieren?"));
}

// ---- the test game -------------------------------------------------------------------------------------------------

bool editor_test_runs(const Session& session) {
    return session.editor_test && campaign_forbids_saving(session) &&
           session.campaign->package->campaign.id == session.editor_test->campaign;
}

bool reach_goal_of_test(Session& session) {
    if (!editor_test_runs(session) || !session.save || session.campaign->map_ended()) {
        return false;
    }
    auto after = std::make_shared<CampaignGame>(*session.campaign);
    const campaign::Map& map = after->station().map;
    const auto open_goal = [&](bool required) -> std::optional<std::size_t> {
        for (std::size_t i = 0; i < map.goals.size() && i < after->state.goals.size(); ++i) {
            if (map.goals[i].required == required && after->state.goals[i].state == sim::GoalState::open) {
                return i;
            }
        }
        return std::nullopt;
    };
    const auto goal = open_goal(true) ? open_goal(true) : open_goal(false);
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!goal || !state) {
        return false;
    }
    // A goal written by hand may have orders of its own (#1778): they follow as in a turn, whose names, nebulae and
    // rules they need. A script does not hear of it.
    for (auto* fill : {&fill_nebulae, &fill_ship_texts, &fill_ship_names}) {
        if (const std::string error = fill(session, *state); !error.empty()) {
            OPENMOO2_LOG_WARN("app", "campaign editor: goal {} not reached: {}", *goal, error);
            return false;
        }
    }
    sim::MissionStep step;
    const std::string refused = sim::carry_out_order(
        *state, after->mission, after->state,
        {.kind = sim::CampaignOrderKind::end_goal, .index = static_cast<int>(*goal), .state = sim::GoalState::reached},
        step, play_rules(session).get());
    if (!refused.empty()) {
        OPENMOO2_LOG_WARN("app", "campaign editor: goal {} not reached: {}", *goal, refused);
        return false;
    }
    if (step.game_changed) {
        auto next = std::make_shared<save::SaveFile>(*session.save);
        if (const auto fault = save::apply_turn_state(*next, *state, session.save_name)) {
            OPENMOO2_LOG_WARN("app", "campaign editor: goal {} not reached: {}", *goal, fault->message);
            return false;
        }
        const auto before = session.save;
        session.save = std::move(next);
        keep_jobs(session, before);
        ++session.revision;
    }
    sim::settle_mission(after->mission, after->state);  // as after an order in a turn: a failed goal loses the map
    OPENMOO2_LOG_INFO("app", "campaign editor: goal {} counts as reached, the map {}", *goal,
                      after->map_ended() ? "has ended" : "goes on");
    store_campaign_turn(session, {.after = std::move(after), .step = std::move(step)});  // its messages, as in a turn
    return true;
}

// ---- the bar -------------------------------------------------------------------------------------------------------

namespace {

// Places of the bar, from its left edge.
constexpr std::int32_t kTabWidth = 46, kGap = 6, kBarHeight = 20, kBarTop = 26, kPanelWidth = 133, kMapLeft = 21;
constexpr std::array<std::int32_t, EditorTestBar::kButtons> kWidths{112, 122, 106, 72};
constexpr std::int32_t kBarWidth = kTabWidth + 4 * kGap + 112 + 122 + 106 + 72;
constexpr std::string_view kLetters = "egto";  // with Ctrl, one for each button

// What the bar does, with the key of each button.
std::string help_of_bar(const Session& session) {
    constexpr std::array<ui::Bilingual, EditorTestBar::kButtons> kMeans{
        {{"back to the editor", "zurück zum Editor"},
         {"the next goal counts as reached", "das nächste Ziel gilt als erreicht"},
         {"ten turns pass, until a question comes", "zehn Spielzüge vergehen, bis eine Frage kommt"},
         {"the goals and how far they are", "die Ziele und wie weit sie sind"}}};
    std::string out = campaign_words(session, "Nothing of this game is saved, and it gives no points.",
                                     "Von diesem Spiel wird nichts gespeichert, und es gibt keine Punkte.");
    for (std::size_t i = 0; i < kMeans.size(); ++i) {
        out += std::format(" {} + {}: {}.", campaign_words(session, "Ctrl", "Strg"),
                           static_cast<char>(kLetters[i] - 'a' + 'A'), kMeans[i].in(session.language));
    }
    return out + " " + campaign_words(session, "TEST folds the bar.", "TEST klappt die Leiste ein.");
}

}  // namespace

render::Rect EditorTestBar::tab(render::Size picture) noexcept {
    const std::int32_t room = picture.w - kPanelWidth;  // the map without the panel at its right
    return {kMapLeft + std::max(0, (room - kBarWidth) / 2), kBarTop, kTabWidth, kBarHeight};
}

render::Rect EditorTestBar::button(std::size_t index, render::Size picture) noexcept {
    render::Rect r = tab(picture);
    r.x += r.w + kGap;
    for (std::size_t i = 0; i < std::min(index, kButtons - 1); ++i) {
        r.x += kWidths[i] + kGap;
    }
    r.w = kWidths[std::min(index, kButtons - 1)];
    return r;
}

std::string_view EditorTestBar::label(std::size_t index, Language language) noexcept {
    constexpr std::array<ui::Bilingual, kButtons> kLabels{{{"To the editor", "Zum Editor"},
                                                           {"Goal reached", "Ziel erreicht"},
                                                           {"10 turns", "10 Spielzüge"},
                                                           {"Goals", "Ziele"}}};
    return kLabels[std::min(index, kButtons - 1)].in(language);
}

bool EditorTestBar::visible() const {
    return editor_test_runs(session_) && !stack_.empty() && !stack_.fading() && !session_.run.active &&
           stack_.top()->name() == "galaxy-map";
}

std::optional<std::size_t> EditorTestBar::at(render::Point point) const {
    const render::Size picture = stack_.picture_size();
    if (tab(picture).contains(point)) {
        return kButtons;
    }
    for (std::size_t i = 0; open_ && i < kButtons; ++i) {
        if (button(i, picture).contains(point)) {
            return i;
        }
    }
    return std::nullopt;
}

bool EditorTestBar::covers(render::Point point) const {
    return visible() && at(point).has_value();
}

void EditorTestBar::press(std::size_t button) {
    if (button == kButtons) {
        open_ = !open_;
        return;
    }
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(stack_.top());
    if (map == nullptr || map->has_start_prompt()) {  // a box opens in a moment
        return;
    }
    switch (button) {
        case 0:
            if (const auto test = session_.editor_test) {  // kept until it has led back
                stack_.request(test->back());
            }
            break;
        case 1:
            if (reach_goal_of_test(session_)) {
                if (campaign_map_ended(session_)) {
                    arm_campaign_end(session_, *map);
                } else if (!session_.pending_reports.empty()) {
                    arm_research_prompt(session_, *map);  // the boxes as after a turn
                } else {
                    stack_.request(open_campaign_goals(session_, map));
                }
            }
            break;
        case 2:
            stack_.request(start_test_run(session_, *map, kTurns));
            break;
        default:
            stack_.request(open_campaign_goals(session_, map));
            break;
    }
}

void EditorTestBar::tick() {
    // CANCEL in the windows of a new game leads to the main menu; begun by the editor, it goes on to there.
    if (const auto test = session_.editor_test; test && !session_.campaign && !session_.in_game && !stack_.empty() &&
                                                !stack_.fading() && stack_.top()->name() == "main-menu") {
        stack_.request(test->back());
        return;
    }
    const std::shared_ptr<ui::EditorDesk> desk = session_.editor_test ? session_.editor_desk.lock() : nullptr;
    if (!desk || !desk->work) {
        return;
    }
    desk->work->tick(1000 / ui::ScreenStack::kTicksPerSecond);
    // The player has gone on to another game: the desk is given up once its campaign is safe.
    if (!editor_test_runs(session_) && session_.in_game && desk->work->lamp() == editor::Work::Lamp::saved) {
        session_.editor_test.reset();
    }
}

bool EditorTestBar::key(const ui::InputEvent& e) {
    if (e.type != ui::InputEvent::Type::key_down || e.key != ui::Key::character || !e.ctrl || e.alt || !visible()) {
        return false;
    }
    const std::size_t button = kLetters.find(e.character);
    if (button == std::string_view::npos) {
        return false;
    }
    press(button);
    return true;
}

bool EditorTestBar::mouse(const ui::InputEvent& e) {
    if (std::exchange(moves_, stack_.moves()) != stack_.moves()) {
        press_lost();  // the buttons stand elsewhere now (#1920)
    }
    if (!visible()) {
        held_.reset();
        return false;
    }
    const auto under = at(e.pos);
    if (e.type == ui::InputEvent::Type::mouse_move) {
        inside_ = held_.has_value() && under == held_;
        return held_.has_value();
    }
    if (e.type == ui::InputEvent::Type::mouse_up && held_ && e.button == ui::MouseButton::left) {
        const std::size_t button = *std::exchange(held_, std::nullopt);
        inside_ = false;
        if (under == button) {
            press(button);
        }
        return true;
    }
    if (e.type != ui::InputEvent::Type::mouse_down || !under) {
        return false;
    }
    if (e.button == ui::MouseButton::left) {
        held_ = under;
        inside_ = true;
    } else if (e.button == ui::MouseButton::right && art_ && art_->help) {
        stack_.push(std::make_unique<ui::HelpBoxScreen>(
            art_->help, campaign_words(session_, "A test of your campaign", "Ein Test deiner Kampagne"),
            help_of_bar(session_)));
    }
    return true;
}

void EditorTestBar::draw(ui::Surface& surface) {
    if (!visible() || !session_.assets) {
        return;
    }
    if (art_of_ != session_.assets.get()) {
        art_of_ = session_.assets.get();
        auto art = ui::load_metal_art(*session_.assets);
        art_ = art ? *art : nullptr;
    }
    if (!art_) {
        return;
    }
    surface.clear_clip();
    ui::NativePainter painter(surface, art_->palette, art_->fonts.get());
    const render::Size picture = stack_.picture_size();
    const auto one = [&](std::size_t index, render::Rect r, std::string_view label) {
        ui::draw_socket(painter, *art_, r);
        ui::draw_button(painter, art_->button, r, label, held_ == index && inside_, true);
    };
    one(kButtons, tab(picture), "Test");
    for (std::size_t i = 0; open_ && i < kButtons; ++i) {
        one(i, button(i, picture), label(i, session_.language));
    }
}

}  // namespace openmoo2::app
