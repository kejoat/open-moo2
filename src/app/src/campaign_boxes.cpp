// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "campaign_boxes.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <utility>

#include "campaign_runs.hpp"
#include "campaign_script.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/campaign/card.hpp"
#include "openmoo2/campaign/start.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/galaxy_inputs.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/core/german_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/map_values.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/titled_box.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace {

// Places in the player's own name lists.
constexpr std::size_t kRaceNameString = 645, kFirstApplicationName = 83, kFirstBuildingName = 295, kFirstHullName = 542;

std::string_view language_of(const Session& session) {
    return session.language == Language::german ? "de" : "en";
}

// Whether a text is shown now, or may wait in a save first: that one keeps the names of the data (#2503).
enum class NamesFor : std::uint8_t { screen, waiting };

// The names of the game's data and of the map of `saved`, null = there is none. Only read while the texts are made.
campaign::NameSource names_of(const Session& session, const save::SaveFile* saved, NamesFor use) {
    campaign::NameSource names;
    const bool waits = use == NamesFor::waiting;
    const auto from_list = [&session, waits](std::size_t first) {
        return [&session, waits, first](int n) -> std::string {
            const auto list = !session.assets ? Unexpected<std::string>{std::string{"no data"}}
                              : waits         ? session.assets->tech_names()
                                              : session.assets->shown_tech_names();
            const std::size_t at = first + static_cast<std::size_t>(std::max(n, 0));
            return list && at < (*list)->size() ? data_name(session, (**list)[at]) : std::string{};
        };
    };
    names.technology = from_list(kFirstApplicationName);
    names.building = from_list(kFirstBuildingName);
    names.hull = from_list(kFirstHullName);
    names.race = [&session, waits](int n) -> std::string {
        if (!session.assets) {
            return {};
        }
        const auto strings = waits ? session.assets->data_e_strings() : session.assets->e_strings();
        if (!strings) {
            return {};
        }
        const auto name = (*strings)->at(kRaceNameString + static_cast<std::size_t>(std::max(n, 0)));
        if (!name) {
            return {};
        }
        return data_name(session, waits && natural_names(session) ? natural_name(*name, n) : std::string{*name});
    };
    // Only a name the option changed has a dative of its own; every other people is written as it always was.
    names.race_dative = [&session, waits, plain = names.race](int n) -> std::string {
        const std::string name = plain(n);
        if (!waits && session.assets && session.assets->own_names().races.contains(static_cast<std::size_t>(n))) {
            return name;
        }
        return natural_names(session) ? dative_name(name) : name;
    };
    names.leader = [&session](int n) -> std::string {
        if (!session.files || !session.assets) {
            return {};
        }
        // The name stands at the start of a leader's record, closed by a zero.
        constexpr std::size_t kNameBytes = 15;
        const auto pool = content::load_leader_pool(*session.files, session.assets->language());
        const auto at = static_cast<std::size_t>(std::max(n, 0));
        std::string name;
        for (std::size_t i = 0; pool && at < pool->size() && i < kNameBytes && (*pool)[at][i] != 0; ++i) {
            name += static_cast<char>((*pool)[at][i]);
        }
        return data_name(session, name);
    };
    // The list is read for the first star that is named, then kept as long as these names.
    names.star = [&session, kept = std::make_shared<std::vector<std::string>>()](int n) -> std::string {
        if (kept->empty() && session.files) {
            if (auto list = content::load_star_names(*session.files)) {
                *kept = std::move(*list);
            }
        }
        const auto at = static_cast<std::size_t>(std::max(n, 0));
        return at < kept->size() ? data_name(session, (*kept)[at]) : std::string{};
    };
    if (saved != nullptr) {
        const save::SaveFile& game = *saved;
        const auto race_of = [&session, waits](const save::Player& player) {
            return data_name(session, waits ? waiting_race(session, player) : shown_race(session, player));
        };
        names.empire = [&game, race_of](int n) {
            const auto at = static_cast<std::size_t>(std::max(n, 0));
            return at < game.players.size() ? race_of(game.players[at]) : std::string{};
        };
        names.place_star = [&session, &game](int n) {
            const auto at = static_cast<std::size_t>(std::max(n, 0));
            return at < game.stars.size() ? data_name(session, game.stars[at].name) : std::string{};
        };
        if (!game.players.empty()) {
            names.ruler = data_name(session, game.players.front().leader);
            names.player_race = race_of(game.players.front());
        }
    }
    return names;
}

// Everything the sentences of a map need; keeps the names alive.
struct Words {
    Words(const Session& session, const campaign::Package& package, const campaign::Run& run,
          const std::vector<std::int64_t>& variables, NamesFor use = NamesFor::screen)
        : Words(session, package, run, variables, session.save.get(), use) {}
    // The game with the names of the map before: the open one, or what the file of the run remembers of it.
    static const save::SaveFile* behind(const Session& session) {
        return session.story_names ? session.story_names.get() : session.save.get();
    }
    // Between two maps: the map before is still open and has the names. Before the first one nobody has a game.
    Words(const Session& session, const campaign::Package& package, const campaign::Run& run, const CampaignSeat& seat)
        : Words(session, package, run, run.variables, run.results.empty() ? nullptr : behind(session)) {
        if (run.results.empty()) {
            names.ruler = data_name(session, seat.ruler);
            // An own race has the picture of `race`: the data's name of that people is shown as in a game (#2466).
            const std::string& own = seat.race_name;
            names.player_race =
                own.empty()
                    ? names.race(package.campaign.race)
                    : data_name(session, shown_race(session, own, static_cast<std::uint8_t>(package.campaign.race)));
        }
    }
    Words(const Session& session, const campaign::Package& package, const campaign::Run& run,
          const std::vector<std::int64_t>& variables, const save::SaveFile* saved, NamesFor use = NamesFor::screen)
        : texts(package.texts), names(names_of(session, saved, use)) {
        const campaign::Station* station = package.campaign.station(run.station);
        // Everything between two maps, and an ending, speaks of the map before it.
        if (station != nullptr && station->kind != campaign::StationKind::map && !run.results.empty()) {
            station = package.campaign.station(run.results.back().station);
        }
        context = {.campaign = &package.campaign,
                   .map = station != nullptr && station->kind == campaign::StationKind::map ? &station->map : nullptr,
                   .variables = &variables,
                   .names = &names,
                   .language = std::string{language_of(session)},
                   .level = run.level,
                   .date_separator = ui::stardate_separator(unit_language(session)),
                   .money_unit = std::string{ui::money_unit(unit_language(session))}};
        if (saved != nullptr && names.player_race.empty() && package.campaign.race >= 0) {
            names.player_race = names.race(package.campaign.race);  // the file of a run only has the name of an own one
        }
        if (saved != nullptr && context.map != nullptr) {
            context.now = std::int64_t{save::full_stardate(*saved)} + context.map->date - campaign::kUsualDate;
        }
    }
    Words(const Words&) = delete;
    Words& operator=(const Words&) = delete;
    [[nodiscard]] std::string say(std::string_view key) const { return campaign::say(texts, key, context); }

    const campaign::Texts& texts;
    campaign::NameSource names;
    campaign::TextContext context{};
};

// Whether a condition looks only at the player's own empire, or at nobody (a counter of the story).
bool about_player(const campaign::Map& map, const campaign::Condition& when, int human) {
    if (!std::ranges::all_of(when.parts, [&](const campaign::Condition& p) { return about_player(map, p, human); })) {
        return false;
    }
    const bool group = when.kind == sim::ConditionKind::group_alive || when.kind == sim::ConditionKind::group_lost ||
                       when.kind == sim::ConditionKind::group_at;
    const campaign::Effect* made = group ? campaign::group_maker(map, when.ref) : nullptr;
    const std::string& who = made != nullptr ? made->who : when.who;
    return who.empty() || campaign::empire_number(map, who) == human;
}

// What has been counted towards a condition: "now 1 of 3". Of "fewer than 3" only the number: "now 1". Empty when there
// is nothing to count, or when it is about another empire: what a stranger has is not the player's to know.
std::string count_of(const Session& session, const CampaignGame& game, const sim::TurnState* now,
                     const sim::MissionCondition& when) {
    const auto words = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    const bool limit = when.kind == sim::ConditionKind::negation && when.parts.size() == 1 &&
                       sim::counts_from_start(when.parts.front().kind);
    const sim::MissionCondition& counted = limit ? when.parts.front() : when;
    const std::int64_t amount = sim::condition_amount(game.state, counted);
    if (now == nullptr || !sim::counts_up(counted.kind) || counted.kind == sim::ConditionKind::turn_reached ||
        amount <= 1) {
        return {};
    }
    const std::int64_t value = std::max<std::int64_t>(sim::condition_value(*now, game.mission, game.state, counted), 0);
    return limit ? std::format("{} {}", words("now", "jetzt"), value)
                 : std::format("{} {} {} {}", words("now", "jetzt"), value, words("of", "von"), amount);
}

// How far a goal is: "now 1 of 2", "2 of 5 turns in a row", "reached". `possible`: false when it cannot be reached any
// more.
std::string progress_of(const Session& session, const CampaignGame& game, const sim::TurnState* now, std::size_t index,
                        bool* possible) {
    const sim::MissionGoal& goal = game.mission.goals[index];
    const sim::GoalProgress& progress = game.state.goals[index];
    const auto words = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    if (progress.state == sim::GoalState::reached) {
        return words("reached", "erreicht");
    }
    if (progress.state == sim::GoalState::failed) {
        return words("missed", "verfehlt");
    }
    std::string out;
    // What another empire has is not the player's to know: of its goals only the sentence is shown.
    const bool own = about_player(game.station().map, game.station().map.goals[index].when, game.mission.human);
    if (own && now != nullptr && campaign::only_from_start(game.station().map.goals[index].when) &&
        !sim::holds(*now, game.mission, game.state, goal.when)) {
        *possible = false;
        return words("no longer possible", "nicht mehr möglich");  // a count never goes back
    }
    if (own) {
        out = count_of(session, game, now, goal.when);
    }
    if (own && goal.hold_turns > 1 && progress.held > 0) {
        out += std::format("{}{} {} {} {}", out.empty() ? "" : ", ", progress.held, words("of", "von"), goal.hold_turns,
                           words("turns", "Spielzügen"));
    }
    return out;
}

// The game as the goals count it; null = none is open.
std::unique_ptr<sim::TurnState> counted_game(const Session& session) {
    if (session.save) {
        if (auto state = save::to_turn_state(*session.save, session.save_name)) {
            return std::make_unique<sim::TurnState>(std::move(*state));
        }
    }
    return nullptr;
}

// The goals under their headings, and what ends in a defeat.
struct GoalSection {
    struct Line {
        std::string text{};
        std::string state{};  // "now 1 of 3", "reached"; empty = there is nothing to say
        bool lost = false;    // that is nothing good: missed, no longer possible
        bool open = true;     // the player can still do something for it
    };
    std::string head{};
    std::vector<Line> lines{};
    bool goals = false;  // what there is to do; else what the game has beside it, and the defeats
    bool any = false;    // one of the lines is enough: the game's own victories, where the author asks for nothing
};
// A text of the author in one line: a page breaks its lines itself (#2927).
std::string one_line(std::string text) {
    std::ranges::replace(text, '\n', ' ');
    return text;
}
std::vector<GoalSection> goal_sections(const Session& session, const CampaignGame& game, const Words& words) {
    const campaign::Map& map = game.station().map;
    const std::unique_ptr<sim::TurnState> now = counted_game(session);
    std::vector<GoalSection> out;
    const auto head = [&](std::string_view en, std::string_view de, bool goals = false) {
        out.push_back({.head = campaign_words(session, en, de), .goals = goals});
    };
    const auto line = [&](std::string text, std::string state = {}) {
        out.back().lines.push_back({.text = std::move(text), .state = std::move(state)});
    };
    const bool usual = game.mission.usual_victory_wins;
    const bool won = game.state.play_on == sim::PlayOn::chosen;
    if (won) {
        head("The map is won, nothing takes that away. You play on.",
             "Die Karte ist gewonnen, das nimmt dir niemand mehr. Du spielst weiter.");
    }
    for (const bool required : {true, false}) {
        bool first = true;
        for (std::size_t i = 0; i < map.goals.size() && i < game.state.goals.size(); ++i) {
            if (map.goals[i].required != required || !game.state.goals[i].shown) {
                continue;
            }
            if (std::exchange(first, false)) {
                required ? head("To win:", "Für den Sieg:", true) : head("If you can:", "Wenn es geht:", true);
            }
            bool possible = true;
            line(campaign::goal_sentence(words.texts, map.goals[i], words.context),
                 progress_of(session, game, now.get(), i, &possible));
            const sim::GoalState state = game.state.goals[i].state;
            out.back().lines.back().open = state == sim::GoalState::open && possible;
            out.back().lines.back().lost = state == sim::GoalState::failed || !possible;
        }
    }
    if (usual || game.script.gone()) {  // the game's own victories, beside the goals of the author
        const bool alone = std::ranges::none_of(map.goals, &campaign::Goal::required);
        alone ? head("The map is won when:", "Die Karte ist gewonnen, wenn:", !won)
              : head("The map is also won when:", "Die Karte ist auch gewonnen, wenn:");
        out.back().any = alone && !won;
        line(campaign_words(session, "All other empires are destroyed", "Alle anderen Reiche sind vernichtet"));
        line(campaign_words(session, "The galactic council elects you", "Der galaktische Rat wählt dich"));
        if (map.invaders) {
            line(campaign_words(session, "You take the home of the invaders", "Du eroberst die Heimat der Invasoren"));
        }
    }
    if (won) {
        return out;
    }
    head("The map is lost when:", "Die Karte ist verloren, wenn:");
    for (std::size_t i = 0; i < map.failures.size(); ++i) {
        const campaign::Failure& failure = map.failures[i];
        // How near it is, of what the map counts: "You have lost at least 3 ships (now 1 of 3)".
        const sim::MissionCondition& when = game.mission.failures.at(i).when;
        line(campaign::failure_sentence(words.texts, failure, words.context),
             sim::counts_from_start(when.kind) && about_player(map, failure.when, game.mission.human)
                 ? count_of(session, game, now.get(), when)
                 : std::string{});
    }
    if (std::ranges::any_of(
            map.goals, [&](const campaign::Goal& g) { return g.required && g.until_turn.at(game.run.level) > 0; })) {
        line(campaign_words(session, "A goal for the victory is not reached in time",
                            "Ein Ziel für den Sieg ist nicht rechtzeitig erreicht"));
    }
    if (usual) {
        line(campaign_words(session, "The galactic council elects another empire",
                            "Der galaktische Rat wählt ein anderes Reich"));
    }
    line(campaign_words(session, "Your empire is destroyed", "Dein Reich ist vernichtet"));
    return out;
}

// The same as the text of a box: behind the briefing.
std::string goals_text(const Session& session, const CampaignGame& game, const Words& words) {
    std::string out;
    for (const GoalSection& section : goal_sections(session, game, words)) {
        out += (out.empty() ? "" : "\n\n") + section.head;
        for (const GoalSection::Line& line : section.lines) {
            out += "\n- " + line.text + (line.state.empty() ? "" : std::format(" ({})", line.state));
        }
    }
    return out;
}

// Behind the briefing when the goals stand beside the map: what they do not say there, and where all of it is.
std::string beside_text(const Session& session, const CampaignGame& game, const Words& words) {
    std::string out;
    for (const GoalSection& section : goal_sections(session, game, words)) {
        if (section.goals) {
            continue;  // these stand beside the map
        }
        out += "\n\n" + section.head;  // what wins the map besides, and what loses it
        for (const GoalSection::Line& line : section.lines) {
            out += "\n- " + line.text;
        }
    }
    out += "\n\n" +
           std::string{
               campaign_words(session, "Your goals stand beside the map.", "Deine Ziele stehen neben der Karte.")} +
           " ";
    return out +
           (goals_key_free(session.keys)
                ? campaign_words(session, "GOALS or the key O shows you all of it again.",
                                 "ZIELE oder die Taste O zeigt dir alles noch einmal.")
                : campaign_words(session, "GOALS shows you all of it again.", "ZIELE zeigt dir alles noch einmal."));
}

// The counters the author lets the player see (#2927), each with its name and number, some with a bar.
std::vector<ui::ModPagePart> counter_parts(const CampaignGame& game, const Words& words) {
    std::vector<ui::ModPagePart> out;
    const std::vector<campaign::Variable>& all = game.package->campaign.variables;
    for (std::size_t i = 0; i < all.size() && i < game.state.variables.size(); ++i) {
        if (!all[i].show.empty()) {
            out.push_back({.kind = ui::ModPagePart::Kind::bar,
                           .text = one_line(words.say(all[i].show)),
                           .value = game.state.variables[i],
                           .most = all[i].max,
                           .plain = !all[i].bar,
                           .named = true});
        }
    }
    return out;
}

// A text with breaks as parts of a page: an empty line stays one.
void add_lines(std::vector<ui::ModPagePart>& out, std::string_view text) {
    bool follows = false;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        if (const std::string_view line = text.substr(0, end); !line.empty()) {
            out.push_back({.kind = ui::ModPagePart::Kind::text, .text = std::string{line}, .follows = follows});
            follows = true;
        } else {
            follows = false;
        }
        text.remove_prefix(std::min(end + 1, text.size()));
    }
}

// "Turn 12", as the player counts them.
std::int64_t turn_now(const Session& session) {
    constexpr std::int64_t kStart = 35000;
    return session.save ? std::max<std::int64_t>(std::int64_t{save::full_stardate(*session.save)} - kStart, 0) + 1 : 1;
}

// Why the map is lost when no rule of the author says it; empty = one of his does, or an event ended the map.
std::string usual_defeat(const Session& session, const CampaignGame& game) {
    const auto say = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    constexpr std::size_t kEliminated = 0x24, kBeatInvaders = 0x1F0, kWonCouncil = 0x1F1;
    if (!session.save || session.save->players.empty()) {
        return {};
    }
    const auto& players = session.save->players;
    const auto human = static_cast<std::size_t>(game.mission.human);
    if (human < players.size() && players[human].raw[kEliminated] != 0) {
        return say("Your empire is destroyed", "Dein Reich ist vernichtet");
    }
    const campaign::Map& map = game.station().map;
    for (std::size_t i = 0; i < map.goals.size() && i < game.state.goals.size(); ++i) {
        // One that was shown stands in the list as missed.
        if (map.goals[i].required && game.state.goals[i].state == sim::GoalState::failed &&
            !game.state.goals[i].shown) {
            return say("A goal for the victory was missed", "Ein Ziel für den Sieg wurde verfehlt");
        }
    }
    for (std::size_t p = 0; game.mission.usual_victory_wins && p < players.size(); ++p) {
        if (p == human) {
            continue;
        }
        if (players[p].raw[kWonCouncil] != 0) {
            return say("The galactic council has elected another empire",
                       "Der galaktische Rat hat ein anderes Reich gewählt");
        }
        if (players[p].raw[kBeatInvaders] != 0) {
            return say("Another empire has taken the home of the invaders",
                       "Ein anderes Reich hat die Heimat der Invasoren erobert");
        }
    }
    return {};
}

// Who speaks in a message of the map. For one of a script, and one in which nobody speaks (#2534), it is the campaign
// with its title, so that nobody takes it for a message of the program.
std::string message_head(const Session& session, const Words& words, const sim::MissionNews& news) {
    constexpr std::size_t kLongestTitle = 80;
    const std::string who =
        !news.script && news.who >= 0 && words.names.empire ? words.names.empire(news.who) : std::string{};
    return who.empty() ? std::format("{} {}", campaign_words(session, "Campaign", "Kampagne"),
                                     quoted_title(words.say(words.context.campaign->title), kLongestTitle))
                       : who;
}

std::vector<CampaignBox> briefing_pages(const CampaignGame& game, const Words& words) {
    std::vector<CampaignBox> out;
    const campaign::Map& map = game.station().map;
    // Behind a talk the pages may hang on what was answered there; else on the story as the map was entered with it.
    // What the map has changed since then makes no other pages of them (#2365).
    const std::vector<std::int64_t>& known = map.first_scene.empty()      ? game.run.variables
                                             : game.state.briefed.empty() ? game.state.variables
                                                                          : game.state.briefed;
    for (const campaign::Page& page :
         campaign::shown_now(game.package->campaign, map.briefing, known, game.run.level)) {
        out.push_back({words.say(game.station().title), words.say(page.text)});
    }
    return out;
}

// The title of a map whose game is not open: a place in it is called by the author's name, an empire by its race, else
// by the id. `saved` has the ruler's name.
std::string title_without_game(const Session& session, const campaign::Package& package, campaign::Run run,
                               const campaign::Station& map, const save::SaveFile* saved) {
    run.station = map.id;
    Words earlier{session, package, run, run.variables, saved};
    earlier.names.place_star = [&](int star) -> std::string {
        const auto place = std::ranges::find(map.map.places, star, &campaign::Place::star);
        return place == map.map.places.end() ? std::string{}
               : place->name.empty()         ? place->id
                                             : package.texts.find(place->name, language_of(session));
    };
    earlier.names.empire = [&](int number) -> std::string {
        for (const campaign::Empire& e : map.map.empires) {
            if (campaign::empire_number(map.map, e.id) == number) {
                const int race = e.human ? package.campaign.race : e.race;
                const std::string name = race >= 0 ? earlier.names.race(race) : std::string{};
                return name.empty() ? e.id : name;
            }
        }
        return {};
    };
    return earlier.say(map.title);
}

// "Victory", "Defeat" or the end the author has given.
std::string result_title(const Session& session, const campaign::MapResult& result) {
    return result.result == sim::kMissionWon    ? campaign_words(session, "Victory", "Sieg")
           : result.result == sim::kMissionLost ? campaign_words(session, "Defeat", "Niederlage")
                                                : campaign_words(session, "The map ends", "Die Karte endet");
}

// "3 h 12 min"; a dash when nobody has measured it.
std::string time_words(std::int64_t seconds) {
    constexpr std::int64_t kMinute = 60;
    if (seconds < 0) {
        return "-";
    }
    const std::int64_t minutes = std::max<std::int64_t>((seconds + kMinute / 2) / kMinute, 1);
    return minutes < kMinute ? std::format("{} min", minutes)
                             : std::format("{} h {:02} min", minutes / kMinute, minutes % kMinute);
}
std::string figure_words(std::int64_t n) {
    return n < 0 ? std::string{"-"} : std::to_string(n);
}
// Two or three numbers behind each other, "3, 1"; one that nobody knows makes them all a dash.
std::string figures_words(std::initializer_list<std::int64_t> numbers) {
    std::string out;
    for (const std::int64_t n : numbers) {
        if (n < 0) {
            return "-";
        }
        out += (out.empty() ? "" : ", ") + std::to_string(n);
    }
    return out;
}

ui::MedalSign medal_sign(campaign::Medal medal) {
    switch (medal) {
        case campaign::Medal::gold:
            return ui::MedalSign::gold;
        case campaign::Medal::silver:
            return ui::MedalSign::silver;
        case campaign::Medal::bronze:
            return ui::MedalSign::bronze;
        case campaign::Medal::none:
            break;
    }
    return ui::MedalSign::none;
}
std::string medal_words(const Session& session, campaign::Medal medal) {
    return medal == campaign::Medal::gold     ? campaign_words(session, "gold", "Gold")
           : medal == campaign::Medal::silver ? campaign_words(session, "silver", "Silber")
           : medal == campaign::Medal::bronze ? campaign_words(session, "bronze", "Bronze")
                                              : std::string{};
}

// Battles and ships of a map or of the whole way; nothing of what never happened. `some_known`: a sum that is not known
// has a dash, for some map has noted its part; else the line would say nothing at all.
void add_war_facts(const Session& session, std::vector<ui::PageFact>& to,
                   const std::function<std::int64_t(campaign::Figure)>& of, bool some_known) {
    using enum campaign::Figure;
    const auto say = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    const auto any = [&](std::initializer_list<campaign::Figure> all) {
        return std::ranges::any_of(all, [&](campaign::Figure f) { return of(f) > 0 || (some_known && of(f) < 0); });
    };
    if (of(battles_drawn) > 0) {
        to.push_back({.label = say("Battles won, lost, open", "Siege, Niederlagen, offen"),
                      .value = figures_words({of(battles_won), of(battles_lost), of(battles_drawn)})});
    } else if (any({battles_won, battles_lost})) {
        to.push_back({.label = say("Battles won, lost", "Kämpfe gewonnen, verloren"),
                      .value = figures_words({of(battles_won), of(battles_lost)})});
    }
    if (any({ships_lost, ships_destroyed})) {
        to.push_back({.label = say("Ships lost, destroyed", "Schiffe verloren, zerstört"),
                      .value = figures_words({of(ships_lost), of(ships_destroyed)})});
    }
}

// What the page tells of a map in numbers. `counts`: the story goes on with this result, so its points are in the sum,
// also those of a defeat; else the map is tried again.
std::vector<ui::PageFact> result_facts(const Session& session, const campaign::Package& package,
                                       const campaign::MapResult& result, const campaign::MapNumbers& numbers,
                                       bool goals_named, bool counts) {
    using enum campaign::Figure;
    const auto say = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    const campaign::Awards awards = campaign::awards_of(package.campaign);
    std::vector<ui::PageFact> out{{.label = say("Turns", "Spielzüge"), .value = std::to_string(result.turns)}};
    if (result.attempts > 1) {
        out.push_back({.label = say("Attempt", "Versuch"), .value = std::to_string(result.attempts)});
    }
    if (awards.medals && result.medal != campaign::Medal::none) {
        out.push_back({.label = say("Medal", "Medaille"),
                       .value = medal_words(session, result.medal),
                       .medal = medal_sign(result.medal)});
    }
    if (awards.points && counts) {
        out.push_back({.label = say("Points", "Punkte"), .value = std::to_string(result.points)});
    }
    if (!goals_named && numbers.at(goals_of) > 0) {
        out.push_back({.label = say("Goals reached", "Ziele erreicht"),
                       .value = std::format("{} / {}", numbers.at(goals), numbers.at(goals_of))});
    }
    if (!numbers.known()) {
        return out;
    }
    add_war_facts(session, out, [&numbers](campaign::Figure f) { return numbers.at(f); }, false);
    out.push_back({.label = say("Colonies", "Kolonien"), .value = figure_words(numbers.at(colonies))});
    out.push_back({.label = say("Population", "Bevölkerung"), .value = figure_words(numbers.at(people))});
    out.push_back({.label = say("Technologies", "Technologien"), .value = figure_words(numbers.at(technologies))});
    if (numbers.at(seconds) > 0) {
        out.push_back({.label = say("Playing time", "Spielzeit"), .value = time_words(numbers.at(seconds))});
    }
    return out;
}

// What of the bag a later map can take, in one sentence. What really arrives says the page before that map.
std::string can_come_along(const Session& session, const campaign::Package& package, std::string_view ended,
                           const campaign::Run& next, const std::string& money_unit) {
    const auto say = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    const campaign::TakenBehind takes =
        campaign::taken_behind(package.campaign, ended, next.level, new_game_rules(session));
    std::string out;
    const auto add = [&](std::size_t n, std::string_view one, std::string_view many) {
        if (n > 0) {
            out += std::format("{}{} {}", out.empty() ? "" : ", ", n, n == 1 ? one : many);
        }
    };
    if (takes.money && next.bag.money > 0) {
        add(static_cast<std::size_t>(next.bag.money), money_unit, money_unit);
    }
    if (takes.technologies && !next.bag.technologies.empty()) {  // no number: a new game gives most of them anyway
        out += (out.empty() ? "" : ", ") + say("your technologies", "deine Technologien");
    }
    const auto leaders = static_cast<std::size_t>(std::ranges::count_if(
        next.bag.leaders, [&takes](const campaign::BagLeader& l) { return takes.takes_leader(l.number); }));
    add(leaders, say("leader", "Anführer"), say("leaders", "Anführer"));
    const auto ships = static_cast<std::size_t>(
        std::ranges::count_if(next.bag.ships, [&takes](const sim::FleetShip& s) { return takes.takes(s); }));
    add(ships, say("ship", "Schiff"), say("ships", "Schiffe"));
    return out.empty() ? out : say("Can come along: ", "Kann mitkommen: ") + out + ".";
}

// The boxes behind `index`, each opening the next one.
std::unique_ptr<ui::Screen> box_at(const std::shared_ptr<const ui::NoticeBoxArt>& art,
                                   const std::shared_ptr<const render::FontSet>& fonts,
                                   const std::shared_ptr<const std::vector<CampaignBox>>& pages, std::size_t index,
                                   const std::function<ui::Transition()>& then, ui::BoxPlace place) {
    const CampaignBox& page = (*pages)[index];
    auto box = std::make_unique<ui::TitledBoxScreen>(art, fonts, ui::fitting_box_title(*fonts, page.title), page.text,
                                                     ui::kNoticeTextBaseMap, place);
    box->set_own_title();
    box->rest_clicks();
    if (page.skip) {
        auto resume = [art, fonts, pages, skip = page.skip, then, place] {
            if (skip < pages->size()) {
                return ui::Transition::push(box_at(art, fonts, pages, skip, then, place));
            }
            return then ? then() : ui::Transition::stay();
        };
        box->set_leave(resume);
        if (!page.details.empty()) {
            box->set_details([art, fonts, pages, index, resume, place] {
                const auto& summary = (*pages)[index];
                auto list = std::make_shared<std::vector<CampaignBox>>();
                for (auto& text : ui::titled_box_pages(*fonts, render::utf8_to_font_text(summary.details))) {
                    list->push_back({summary.title, std::move(text)});
                }
                for (auto& part : *list) {
                    part.skip = list->size();
                }
                return ui::Transition::push(box_at(art, fonts, list, 0, resume, place));
            });
        }
    }
    box->set_follow_up([art, fonts, pages, index, then, place]() -> ui::Transition {
        if (index + 1 < pages->size()) {
            return ui::Transition::push(box_at(art, fonts, pages, index + 1, then, place));
        }
        return then ? then() : ui::Transition::stay();
    });
    return box;
}

}  // namespace

campaign::NameSource data_names_of(const Session& session) {
    return names_of(session, nullptr, NamesFor::screen);
}

std::string campaign_words(const Session& session, std::string_view english, std::string_view german) {
    return std::string{session.language == Language::german ? german : english};
}

std::string campaign_say(const Session& session, const campaign::Package& package, const campaign::Run& run,
                         const std::vector<std::int64_t>& variables, std::string_view key) {
    return Words{session, package, run, variables}.say(key);
}

ui::Transition show_campaign_boxes(Session& session, const std::vector<CampaignBox>& boxes,
                                   std::function<ui::Transition()> then, ui::BoxPlace place) {
    auto art = session.assets ? ui::load_notice_box_art(*session.assets)
                              : Unexpected<std::string>{std::string{"no data folder is open"}};
    auto fonts = session.assets ? session.assets->fonts() : Unexpected<std::string>{std::string{"no fonts"}};
    if (!art || !fonts || boxes.empty()) {
        if (!boxes.empty()) {
            OPENMOO2_LOG_WARN("app", "campaign: {} boxes not shown: {}", boxes.size(),
                              !art ? art.error() : fonts.error());
        }
        return then ? then() : ui::Transition::stay();
    }
    // In the codes of the fonts, cut to what a box can hold.
    auto pages = std::make_shared<std::vector<CampaignBox>>();
    for (const CampaignBox& box : boxes) {
        const auto first = pages->size();
        for (std::string& text :
             ui::spoken_box_pages(**fonts, render::utf8_to_font_text(box.text), render::utf8_to_font_text(box.head))) {
            pages->push_back({render::utf8_to_font_text(box.title), std::move(text)});
        }
        if (!box.details.empty()) {
            for (auto i = first; i < pages->size(); ++i) {  // each page of it opens the list
                (*pages)[i].details = box.details;
                (*pages)[i].skip = pages->size();
            }
        }
    }
    OPENMOO2_LOG_DEBUG("app", "campaign: {} boxes open", pages->size());
    return ui::Transition::push(box_at(*art, *fonts, pages, 0, then, place));
}

ui::BoxPlace story_place(const Session& session, const campaign::Run& run) noexcept {
    return run.results.empty() || session.story_names ? ui::BoxPlace::screen : ui::BoxPlace::map;
}

std::string saved_map_words(const Session& session, const save::LoadedSave& save, std::string* campaign_title) {
    if (!save.sidecar || save.sidecar->campaign_run.empty()) {
        return {};
    }
    const auto run = campaign::parse_run(save.sidecar->campaign_run);
    if (!run) {
        return {};
    }
    std::string out = std::format("{} {}", campaign_words(session, "map", "Karte"), run->results.size() + 1);
    auto files = campaign::unpack_files(save.sidecar->campaign_files);
    if (!files) {
        return out;
    }
    const auto package = campaign::open_package(std::move(*files), campaign::FilesFrom::save);
    if (!package || !campaign::check_run(**package, *run).empty()) {
        return out;
    }
    const auto played = campaign::settled(*package, *run);
    const Words words{session, *played, *run, run->variables, &save.save};
    if (campaign_title != nullptr) {
        *campaign_title = words.say(played->campaign.title);
    }
    if (const campaign::Station* station = played->campaign.station(run->station); station != nullptr) {
        if (const std::string title = words.say(station->title); !title.empty()) {
            out += ", " + title;
        }
    }
    return out;
}

// Here, with the other words that name the key of the goals: it is named only while it is free.
std::string play_on_key_note(const Session& session) {
    if (!goals_key_free(session.keys)) {
        return {};
    }
    return "\n\n" + std::string{campaign_words(session, "While you play on, the key O on the map asks again.",
                                               "Während du weiterspielst, fragt die Taste O auf der Karte wieder.")};
}

// Whether O on the map still shows the goals: the player may have given it to another action (#892).
bool goals_key_free(const KeyBindings& keys) {
    ui::InputEvent press;
    press.key = ui::Key::character;
    press.character = 'o';
    const auto meant = ui::apply_key_bindings("galaxy-map", press, keys);
    return meant && meant->key == press.key && meant->character == press.character;
}

bool guide_speaks(const CampaignGame& game) {
    const campaign::Guide& guide = game.station().map.guide;
    return !guide.empty() && (game.guide_to_end || static_cast<std::size_t>(game.guide_step) < guide.steps.size());
}

namespace {
// Why a ship or a design waits, as the end of a line; `ready` and what does not fit gives nothing.
std::string why_it_waits(const Session& session, sim::ShipPass pass, bool design) {
    const auto say = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    using enum sim::ShipPass;
    switch (pass) {
        case ready:
            break;
        case unsupported:
            // Of a ship nothing but the name is there. Plans wait for a map with tactical battles.
            return design ? say("not usable on this map", "auf dieser Karte nicht brauchbar")
                          : say("its design was not kept", "sein Entwurf ist nicht erhalten");
        case locked:
            return say("a part is locked on this map", "ein Bauteil ist auf dieser Karte gesperrt");
        case size:
            return say("too large for this map", "zu groß für diese Karte");
        case officer:
            return say("the officer cannot come", "der Offizier kann nicht mitkommen");
        case space:
            return design ? say("another one has its place", "ein anderer hat den Platz")
                          : say("no room in the fleet", "kein Platz in der Flotte");
        case left:
            return say("not chosen", "nicht ausgewählt");
        case unknown:
            return say("cannot be built here yet", "hier noch nicht baubar");
        case absent:
            return say("this map takes no ships", "diese Karte nimmt keine Schiffe");
    }
    return {};
}

// Every ship and every plan by its name, for the player who wants to know: a page of its own behind the summary.
std::string fleet_details(const Session& session, const campaign::Bag& along, const campaign::Bag& bag,
                          const campaign::NameSource& names, const campaign::TakenBehind& behind) {
    const auto say = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    const std::string here = say("is here", "ist hier");
    // Those the story took away again at once.
    std::vector<bool> gone(bag.ships.size()), reserve_gone(along.ships.size());
    for (const int place : along.gone) {
        const auto at = static_cast<std::size_t>(place) - 1;
        if (at < along.ships.size()) {
            reserve_gone[at] = true;
            if (const int source = along.ships[at].source; source >= 0) {
                gone.at(static_cast<std::size_t>(source)) = true;
            }
        }
    }
    const std::string taken =
        say("came and was taken away by the story", "kam und wurde von der Geschichte weggenommen");
    std::string out;
    // `later`: a map behind this one can take it.
    const auto state = [&](sim::ShipPass pass, bool design, bool later) {
        const bool lost = !design && pass == sim::ShipPass::unsupported;
        return pass == sim::ShipPass::ready ? here
                                            : (lost    ? say("is lost: ", "ist verloren: ")
                                               : later ? say("waits: ", "wartet: ")
                                                       : say("stays behind: ", "bleibt zurück: ")) +
                                                  why_it_waits(session, pass, design);
    };
    for (std::size_t i = 0; i < along.ship_results.size() && i < bag.ships.size(); ++i) {
        const auto& ship = bag.ships[i];
        out += std::format("\n{}. {}", i + 1, data_name(session, ship.design.name));  // as on the page of the choice
        if (ship.officer >= 0) {
            out += std::format(", {}", names.leader(ship.officer));
        }
        out += std::format(" ({} XP) {}", ship.experience,
                           gone[i] ? taken : state(along.ship_results[i], false, behind.takes(ship)));
        if (ship.refitting) {
            out += say(", as before the refit", ", wie vor dem Umbau");
        }
    }
    for (std::size_t i = 0; i < along.ships.size(); ++i) {
        if (along.ships[i].source < 0) {
            out += std::format("\n- {} ({}) {}", data_name(session, along.ships[i].design.name),
                               say("reserve", "Reserve"), reserve_gone[i] ? taken : here);
        }
    }
    for (std::size_t i = 0; i < along.design_results.size() && i < bag.designs.size(); ++i) {
        out += std::format("\n- {} {}: {} {}", say("Design", "Entwurf"), bag.designs[i].source + 1,
                           data_name(session, bag.designs[i].design.name),
                           state(along.design_results[i], true, behind.takes_design(bag.designs[i])));
    }
    return out;
}

// What came along into the map (#2488, #2525), one line for each kind, and below it what waits for a later map with
// the reason. Only a few technologies and ships are named, else it would be a book; `details` has every ship.
std::string along_text(const Session& session, const campaign::Bag& along, const campaign::Bag& bag, const Words& words,
                       const campaign::TakenBehind& behind, std::string& details) {
    constexpr std::size_t kMostNamed = 12;
    const campaign::NameSource& names = words.names;
    const auto say = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    std::string got, waits, stays;  // what waits has a later map that can take it, what stays has none
    const auto count = [](std::string& out, std::size_t n, const std::string& one, const std::string& many) {
        out += std::format("\n- {} {}", n, n == 1 ? one : many);
    };
    // The names behind a number; what is there several times stands once with how many there are.
    const auto list = [](std::string& out, const auto& items, const auto& name_of) {
        std::vector<std::pair<std::string, int>> found;
        for (const auto& item : items) {
            const std::string name = name_of(item);
            const auto same = std::ranges::find(found, name, &std::pair<std::string, int>::first);
            if (same != found.end()) {
                ++same->second;
            } else if (!name.empty()) {
                found.emplace_back(name, 1);
            }
        }
        std::string_view between = ": ";
        for (const auto& [name, times] : found) {
            out += std::format("{}{}", between, name) + (times > 1 ? std::format(" ({})", times) : "");
            between = ", ";
        }
    };
    const auto leader_name = [&names](const campaign::BagLeader& l) { return names.leader(l.number); };
    if (along.money > 0) {
        got += std::format("\n- {} {}", along.money, words.context.money_unit);
    }
    if (!along.leaders.empty()) {
        count(got, along.leaders.size(), say("leader", "Anführer"), say("leaders", "Anführer"));
        list(got, along.leaders, leader_name);
    }
    if (!along.technologies.empty()) {
        count(got, along.technologies.size(), say("technology", "Technologie"), say("technologies", "Technologien"));
        if (along.technologies.size() <= kMostNamed) {
            list(got, along.technologies, names.technology);
        }
    }
    if (!along.fields.empty() || !along.levels.empty()) {
        got += std::format("\n- {}", say("Research goes on where it stood", "Die Forschung geht weiter, wo sie stand"));
    }
    const std::string ship = say("ship", "Schiff"), ships = say("ships", "Schiffe"), design = say("design", "Entwurf"),
                      designs = say("designs", "Entwürfe");
    const auto name_of = [&](const sim::FleetShip& s) { return data_name(session, s.design.name); };
    std::vector<sim::FleetShip> came, reserve;
    for (std::size_t i = 0; i < along.ships.size(); ++i) {
        if (!std::ranges::binary_search(along.gone, static_cast<int>(i) + 1)) {
            const auto& s = along.ships[i];
            (s.source < 0 ? reserve : came).push_back(s);
        }
    }
    if (!came.empty()) {
        count(got, came.size(), ship, ships);
        if (came.size() <= kMostNamed) {
            list(got, came, name_of);
        }
        if (const auto n = std::ranges::count(came, true, &sim::FleetShip::refitting)) {
            got += std::format("\n  {}", say(std::format("({} as before the unfinished refit)", n),
                                             std::format("({} wie vor dem Umbau, der nicht fertig wurde)", n)));
        }
    }
    if (!reserve.empty()) {
        count(got, reserve.size(), say("ship of the reserve", "Schiff der Reserve"),
              say("ships of the reserve", "Schiffe der Reserve"));
    }
    if (!along.designs.empty()) {
        count(got, along.designs.size(), design, designs);
        list(got, along.designs, name_of);
    }
    // What waits: the leaders, then ships and designs by the reason.
    std::vector<campaign::BagLeader> left;
    std::ranges::copy_if(bag.leaders, std::back_inserter(left), [&along](const campaign::BagLeader& l) {
        return std::ranges::find(along.leaders, l.number, &campaign::BagLeader::number) == along.leaders.end();
    });
    // An officer waits with his ship: when no later map can take it, he has none either, unless he can go alone.
    const auto stay_from = std::ranges::stable_partition(left, [&](const campaign::BagLeader& l) {
        const auto aboard = std::ranges::find(bag.ships, l.number, &sim::FleetShip::officer);
        return aboard == bag.ships.end() ? behind.takes_leader(l.number) : behind.takes_officer(*aboard);
    });
    const auto leaders_left = [&](std::string& out, const std::vector<campaign::BagLeader>& some) {
        if (some.empty()) {
            return;
        }
        count(out, some.size(), say("leader", "Anführer"), say("leaders", "Anführer"));
        if (some.size() <= kMostNamed) {
            list(out, some, leader_name);
        }
    };
    leaders_left(waits, {left.begin(), stay_from.begin()});
    leaders_left(stays, {stay_from.begin(), left.end()});
    const auto waiting = [&](const std::vector<sim::ShipPass>& results, bool plans) {
        for (int i = 1; i <= static_cast<int>(sim::ShipPass::absent); ++i) {
            const auto pass = static_cast<sim::ShipPass>(i);
            const bool lost = !plans && pass == sim::ShipPass::unsupported;  // has words of its own below
            // Of one reason some can wait and some cannot: a later map may take only the smaller ones (#2886).
            std::size_t later = 0, never = 0;
            for (std::size_t k = 0; k < results.size() && !lost; ++k) {
                if (results[k] == pass) {
                    const bool can = plans ? k < bag.designs.size() && behind.takes_design(bag.designs[k])
                                           : k < bag.ships.size() && behind.takes(bag.ships[k]);
                    ++(can ? later : never);
                }
            }
            for (const auto& [n, out] : {std::pair{later, &waits}, std::pair{never, &stays}}) {
                if (n > 0) {
                    count(*out, n, plans ? design : ship, plans ? designs : ships);
                    *out += ": " + why_it_waits(session, pass, plans);
                }
            }
        }
    };
    waiting(along.ship_results, false);
    waiting(along.design_results, true);

    std::vector<std::string> parts;
    if (!got.empty()) {
        parts.push_back(
            say("At the start of this map you also receive:", "Zu Beginn dieser Karte erhältst du zusätzlich:") + "\n" +
            got);
    }
    if (!waits.empty()) {
        parts.push_back(say("Waiting for a later map:", "Auf eine spätere Karte warten:") + "\n" + waits);
    }
    if (!stays.empty()) {
        parts.push_back(
            say("Staying behind, as no later map takes them:", "Zurück bleibt, was keine spätere Karte mitnimmt:") +
            "\n" + stays);
    }
    // Of these a run of 0.167.0 has only the name (#2860): no later map can bring them back.
    if (const auto n = std::ranges::count(along.ship_results, sim::ShipPass::unsupported); n > 0) {
        parts.push_back(say(std::format("{} lost: only the name was kept.",
                                        n == 1 ? std::string{"1 ship is"} : std::format("{} ships are", n)),
                            std::format("{} verloren: Nur der Name ist erhalten.",
                                        n == 1 ? std::string{"1 Schiff ist"} : std::format("{} Schiffe sind", n))));
    }
    if (bag.given_up > 0) {
        const bool one = bag.given_up == 1;
        parts.push_back(say(
            std::format("{} of your ships had to be given up: at most {} can wait for a later map.",
                        one ? "One" : std::to_string(bag.given_up), campaign::kMostWaiting),
            std::format("{} aufgegeben werden: Höchstens {} können auf eine spätere Karte warten.",
                        one ? "Eines deiner Schiffe musste" : std::format("{} deiner Schiffe mussten", bag.given_up),
                        campaign::kMostWaiting)));
    }
    if (const auto n = along.gone.size(); n > 0) {
        parts.push_back(say(
            std::format("{} came along and {} taken away by the story at once.",
                        n == 1 ? "1 ship" : std::format("{} ships", n), n == 1 ? "was" : "were"),
            std::format("{} mit, {} aber von der Geschichte gleich wieder weggenommen.",
                        n == 1 ? "1 Schiff kam" : std::format("{} Schiffe kamen", n), n == 1 ? "wurde" : "wurden")));
    }
    if (along.missing > 0) {
        parts.push_back(
            say(std::format("{} of the reserve could not come: no room, or the design is locked here.", along.missing),
                std::format("{} aus der Reserve konnten nicht kommen: kein Platz, oder der Entwurf ist hier gesperrt.",
                            along.missing)));
    }
    if (along.command_cost > 0) {
        parts.push_back(say(std::format("Your fleet needs more command points than you have. That costs {} {} each "
                                        "turn. If you cannot pay, you lose ships.",
                                        along.command_cost, words.context.money_unit),
                            std::format("Deine Flotte braucht mehr Kommandopunkte, als du hast. Das kostet {} {} je "
                                        "Spielzug. Kannst du nicht zahlen, verlierst du Schiffe.",
                                        along.command_cost, words.context.money_unit)));
    }
    details = fleet_details(session, along, bag, names, behind);
    if (!details.empty()) {
        parts.push_back(say("D or a right click: each ship by name.", "D oder Rechtsklick: jedes Schiff mit Namen."));
    }
    std::string out;
    for (const std::string& part : parts) {
        out += (out.empty() ? "" : "\n\n") + part;
    }
    return out;
}
}  // namespace

// One sentence where nothing takes the leaders or the ships any more and the report does not list them: on a map that
// takes nothing at all, or whose author has set the limits to 0. Without it they would be gone without a word.
std::string left_for_good(const Session& session, const CampaignGame& game, bool listed) {
    const campaign::Campaign& story = game.package->campaign;
    if (game.run.results.empty()) {
        return {};
    }
    // What a map or one behind it takes.
    const auto from = [&](std::string_view id) {
        auto out = campaign::taken_behind(story, id, game.run.level);
        if (const auto* station = story.station(id)) {
            const auto& own = station->map.bring;
            out.leaders =
                out.leaders || (own.leaders && (!own.leaders->choose || own.leaders->choose->at(game.run.level) > 0));
            out.ships = out.ships || (own.ships && own.ships->choose.at(game.run.level) > 0);
        }
        return out;
    };
    const auto before = from(game.run.results.back().station), now = from(game.run.station);
    const auto& here = game.station().map.bring;
    const bool leaders = (before.leaders || here.leaders) && !now.leaders && !listed && !game.run.bag.leaders.empty();
    // Ships that could come from the map before stand in the bag, and the report lists them.
    const bool ships = here.ships && !before.ships && !now.ships;
    if (!leaders && !ships) {
        return {};
    }
    return leaders && ships
               ? campaign_words(session, "Your leaders and ships stay behind: no map takes them any more.",
                                "Deine Anführer und Schiffe bleiben zurück: Keine Karte nimmt sie mehr mit.")
           : ships ? campaign_words(session, "Your ships stay behind: no map takes them any more.",
                                    "Deine Schiffe bleiben zurück: Keine Karte nimmt sie mehr mit.")
                   : campaign_words(session, "Your leaders stay behind: no map takes them any more.",
                                    "Deine Anführer bleiben zurück: Keine Karte nimmt sie mehr mit.");
}

std::vector<CampaignBox> briefing_boxes(const Session& session, const CampaignGame& game) {
    const Words words{session, *game.package, game.run, game.state.variables};
    std::vector<CampaignBox> out;
    const bool report = !game.along.empty();
    const std::string left = left_for_good(session, game, report);
    if (report || !left.empty()) {
        CampaignBox box{campaign_words(session, "What comes along", "Was mitkommt")};
        if (report) {
            box.text = along_text(session, game.along, game.run.bag, words,
                                  campaign::taken_behind(game.package->campaign, game.run.station, game.run.level,
                                                         new_game_rules(session)),
                                  box.details);
        }
        box.text += (box.text.empty() || left.empty() ? "" : "\n\n") + left;
        out.push_back(std::move(box));
    }
    std::vector<CampaignBox> pages = briefing_pages(game, words);
    const bool beside = !pages.empty() && session.goals_in_view && session.goals_in_view();
    std::ranges::move(pages, std::back_inserter(out));
    if (beside) {  // the goals are in sight: the last page says the rest, and there is one box less
        out.back().text += beside_text(session, game, words);
    } else if (!guide_speaks(game)) {  // a guide says itself what is to be done
        std::string goals = goals_text(session, game, words);
        if (goals_key_free(session.keys)) {
            goals += "\n\n" + std::string{campaign_words(session, "The key O on the map shows this again.",
                                                         "Die Taste O auf der Karte zeigt das wieder.")};
        }
        out.push_back({campaign_words(session, "Goals", "Ziele"), std::move(goals)});
    }
    for (const sim::MissionNews& n : game.opening) {
        if (n.kind == sim::MissionNews::Kind::message) {
            const std::string head = message_head(session, words, n);
            out.push_back({.title = words.say(game.station().title),
                           .text = std::format("{}: {}", head, words.say(n.text)),
                           .head = head});
        } else if (n.kind == sim::MissionNews::Kind::script_stopped) {
            out.push_back({campaign_words(session, "Campaign", "Kampagne"), script_stopped_text(session, game.script)});
        }
    }
    return out;
}

std::vector<CampaignBox> goal_boxes(const Session& session, const CampaignGame& game) {
    const Words words{session, *game.package, game.run, game.state.variables};
    std::vector<CampaignBox> out{{campaign_words(session, "Goals", "Ziele"), goals_text(session, game, words)}};
    for (CampaignBox& page : briefing_pages(game, words)) {
        out.push_back(std::move(page));
    }
    return out;
}

ui::ModPage goals_page(const Session& session, const CampaignGame& game) {
    using Kind = ui::ModPagePart::Kind;
    const Words words{session, *game.package, game.run, game.state.variables};
    ui::ModPage out{.whose = words.say(game.station().title),
                    .when = std::format("{} {}", campaign_words(session, "Turn", "Spielzug"), turn_now(session)),
                    .large = ui::access_look().large_boxes};
    out.parts = counter_parts(game, words);
    for (const GoalSection& section : goal_sections(session, game, words)) {
        out.parts.push_back({.kind = Kind::heading, .text = section.head});
        for (const GoalSection::Line& line : section.lines) {
            out.parts.push_back({.kind = Kind::text,
                                 .text = "- " + one_line(line.text),
                                 .state = line.state,
                                 .pale = line.lost,
                                 .follows = &line != &section.lines.front()});
        }
    }
    const std::vector<CampaignBox> briefing = briefing_pages(game, words);
    if (!briefing.empty()) {
        out.parts.push_back({.kind = Kind::heading, .text = campaign_words(session, "How it began", "Wie es begann")});
    }
    for (const CampaignBox& page : briefing) {
        add_lines(out.parts, page.text);
    }
    return out;
}

ui::ModPage goals_beside(const Session& session, const CampaignGame& game) {
    using Kind = ui::ModPagePart::Kind;
    const Words words{session, *game.package, game.run, game.state.variables};
    ui::ModPage out{.whose = words.say(game.station().title), .large = ui::access_look().large_boxes};
    out.parts = counter_parts(game, words);
    std::vector<GoalSection> sections = goal_sections(session, game, words);
    // What wins the map comes first, also when it is the game's own victories.
    std::ranges::stable_partition(sections, &GoalSection::any);
    bool any = false;
    for (const GoalSection& section : sections) {
        if (!section.goals) {
            continue;
        }
        bool first = true;
        for (const GoalSection::Line& line : section.lines) {
            if (line.open) {
                if (std::exchange(first, false)) {
                    out.parts.push_back({.kind = Kind::heading, .text = section.head});
                }
                out.parts.push_back({.kind = Kind::text, .text = one_line(line.text), .state = line.state});
                any = true;
            }
        }
    }
    if (!any) {
        out.parts.push_back(
            {.kind = Kind::text, .text = campaign_words(session, "No goal is open.", "Kein Ziel ist offen.")});
    }
    return out;
}

CampaignBox recap_box(const Session& session, const CampaignGame& game) {
    constexpr std::size_t kLongestTitle = 80;
    const Words words{session, *game.package, game.run, game.state.variables};
    const auto say = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    std::size_t open = 0;
    std::string next, usual;
    for (const GoalSection& section : goal_sections(session, game, words)) {
        if (section.any) {  // ways to win, no goals to count: all of them in one sentence
            for (const GoalSection::Line& line : section.lines) {
                usual += (usual.empty() ? section.head + " " : "; ") + line.text;
            }
            continue;
        }
        for (const GoalSection::Line& line : section.lines) {
            if (section.goals && line.open) {
                ++open;
                if (next.empty()) {
                    next =
                        section.head + " " + line.text + (line.state.empty() ? "" : std::format(" ({})", line.state));
                }
            }
        }
    }
    const std::string count = open == 0 && !usual.empty() ? std::string{}
                              : open == 0                 ? " " + say("No goal is open.", "Kein Ziel ist offen.")
                              : open == 1                 ? " " + say("One goal is open.", "Ein Ziel ist offen.")
                                          : std::format(" {} {}", open, say("goals are open.", "Ziele sind offen."));
    next = usual.empty() ? next : usual;
    std::string text = std::format("{} {}, {} {}: {}\n\n{} {}.{}", say("Campaign", "Kampagne"),
                                   quoted_title(words.say(game.package->campaign.title), kLongestTitle),
                                   say("map", "Karte"), game.run.results.size() + 1, words.say(game.station().title),
                                   say("Turn", "Spielzug"), turn_now(session), count);
    text += next.empty() ? "" : "\n\n" + next;
    return {.title = say("Where you are", "Wo du stehst"), .text = std::move(text)};
}

ui::CampaignResultPage result_page(const Session& session, const CampaignGame& game, const campaign::MapResult& result,
                                   const campaign::Run& next) {
    const Words words{session, *game.package, game.run, game.state.variables};
    const campaign::Map& map = game.station().map;
    const auto say = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    const bool again = next.station == game.run.station;
    ui::CampaignResultPage out{.title = result_title(session, result), .map = words.say(game.station().title)};
    for (std::size_t i = 0; i < map.goals.size() && i < game.state.goals.size(); ++i) {
        const sim::GoalProgress& goal = game.state.goals[i];
        if (goal.shown) {
            using State = ui::CampaignResultPage::Goal::State;
            const bool reached = goal.state == sim::GoalState::reached, missed = goal.state == sim::GoalState::failed;
            out.goals.push_back({.state = reached  ? State::reached
                                          : missed ? State::missed
                                                   : State::open,
                                 .text = campaign::goal_sentence(words.texts, map.goals[i], words.context),
                                 .word = reached  ? say("reached", "erreicht")
                                         : missed ? say("missed", "verfehlt")
                                                  : say("not reached", "nicht erreicht")});
        }
    }
    // A failure that has come true holds as long as its rule asks.
    for (std::size_t i = 0; i < map.failures.size() && i < game.state.failures_held.size(); ++i) {
        if (result.result == sim::kMissionLost &&
            game.state.failures_held[i] >= std::max<std::int64_t>(game.mission.failures[i].hold_turns, 1)) {
            out.why.push_back(campaign::failure_sentence(words.texts, map.failures[i], words.context));
        }
    }
    if (result.result == sim::kMissionLost && out.why.empty()) {
        if (std::string why = usual_defeat(session, game); !why.empty()) {
            out.why.push_back(std::move(why));
        }
    }
    const campaign::MapNumbers numbers = again || next.numbers.empty() ? campaign::MapNumbers{} : next.numbers.back();
    out.facts = result_facts(session, *game.package, result, numbers, true, !again);
    if (!again) {
        out.along = can_come_along(session, *game.package, game.run.station, next, words.context.money_unit);
    }
    for (const std::string& key : campaign::lines_now(game.package->campaign, map.result_lines, game.state.variables,
                                                      game.run.level, result.result)) {
        out.lines.push_back(words.say(key));
    }
    // An order of the story has ended the map: neither a missed goal nor a line of the author tells it (#3048).
    const auto missed = [&](std::size_t i) {
        return map.goals[i].required && game.state.goals[i].state == sim::GoalState::failed;
    };
    bool told = !out.why.empty() || !out.lines.empty();
    for (std::size_t i = 0; i < map.goals.size() && i < game.state.goals.size(); ++i) {
        told = told || missed(i);
    }
    if (result.result == sim::kMissionLost && !told) {
        out.why.push_back(
            say("An event of the story has ended the map", "Ein Ereignis der Geschichte hat die Karte beendet"));
    }
    out.go = again ? say("Try again", "Noch einmal") : say("Continue", "Weiter");
    out.leave = again ? say("Leave", "Aufhören") : std::string{};
    return out;
}

ui::CampaignResultPage last_result_page(const Session& session, const campaign::Package& package,
                                        const campaign::Run& run) {
    const campaign::MapResult& result = run.results.back();
    const campaign::Station* const map = package.campaign.station(result.station);
    ui::CampaignResultPage out{
        .title = result_title(session, result),
        .map = result.station,
        .facts = result_facts(session, package, result, campaign::numbers_of(run, run.results.size() - 1), false, true),
        .go = campaign_words(session, "Continue", "Weiter")};
    if (map == nullptr) {
        return out;
    }
    const save::SaveFile* const names = session.story_names.get();
    out.map = title_without_game(session, package, run, *map, names);
    campaign::Run there = run;
    there.station = map->id;
    const Words words{session, package, there, run.variables, names};
    out.along = can_come_along(session, package, map->id, run, words.context.money_unit);
    for (const std::string& key :
         campaign::lines_now(package.campaign, map->map.result_lines, run.variables, run.level, result.result)) {
        out.lines.push_back(words.say(key));
    }
    return out;
}

ui::Transition show_result_page(Session& session, ui::CampaignResultPage page, ui::CampaignPage::Hooks hooks) {
    auto art = session.assets ? ui::load_metal_art(*session.assets)
                              : Expected<std::shared_ptr<const ui::MetalArt>, std::string>{
                                    Unexpected<std::string>{std::string{"no data folder is open"}}};
    if (!art) {
        OPENMOO2_LOG_WARN("app", "campaign: the page after the map is not shown: {}", art.error());
        return hooks.go();
    }
    // What comes behind it takes its place, as with the boxes of the story: this page is wider than most of them.
    for (std::function<ui::Transition()>* const hook : {&hooks.go, &hooks.other}) {
        if (*hook) {
            *hook = [then = std::move(*hook)] { return ui::in_my_place(then()); };
        }
    }
    return ui::Transition::push(
        std::make_unique<ui::CampaignResultScreen>(std::move(*art), std::move(page), std::move(hooks)));
}

std::string campaign_title(const Session& session, const campaign::Package& package) {
    return package.texts.find(package.campaign.title, language_of(session));
}

std::string station_words(const Session& session, const campaign::Package& package, const campaign::RunFile& file,
                          std::size_t at) {
    const campaign::Entrance& here = file.entrances.at(at);
    const campaign::Station& station = *package.campaign.station(here.run.station);
    const auto saved = names_as_game(package, file, here.run);
    const auto say = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    const bool map = station.kind == campaign::StationKind::map;
    const std::string title =
        map ? title_without_game(session, package, here.run, station, saved.get())
            : Words{session, package, here.run, here.run.variables, saved.get()}.say(station.title);
    const std::string kind = map ? std::format("{} {}", say("Map", "Karte"), here.run.results.size() + 1)
                             : station.kind == campaign::StationKind::sequence ? say("Story", "Geschichte")
                             : station.kind == campaign::StationKind::fork     ? say("Choice", "Entscheidung")
                                                                               : say("Ending", "Ende");
    return title.empty() ? kind : std::format("{}: {}", kind, title);
}

std::string history_words(const Session& session, const campaign::Package& package, const campaign::RunFile& file,
                          std::size_t at) {
    const campaign::Run& run = file.entrances.at(at).run;
    const auto saved = names_as_game(package, file, run);
    const auto say = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    // The window has room for nine lines and shows the last ones. A file of somebody else's may have hundreds.
    const auto last_of = [](const auto& all) {
        constexpr std::size_t kMostTold = 20;
        return std::span{all}.last(std::min(all.size(), kMostTold));
    };
    const campaign::Awards awards = campaign::awards_of(package.campaign);
    std::string out;
    for (const campaign::MapResult& r : last_of(run.results)) {
        const campaign::Station* const map = package.campaign.station(r.station);
        const std::string end = r.result == sim::kMissionWon    ? say("won", "gewonnen")
                                : r.result == sim::kMissionLost ? say("lost", "verloren")
                                                                : say("ended", "beendet");
        out += std::format("{}{}: {}, {} {}", out.empty() ? "" : "\n",
                           map != nullptr ? title_without_game(session, package, run, *map, saved.get()) : r.station,
                           end, r.turns, r.turns == 1 ? say("turn", "Spielzug") : say("turns", "Spielzüge"));
        if (awards.medals && r.medal != campaign::Medal::none) {
            out += ", " + medal_words(session, r.medal);
        }
        if (awards.points) {
            out += std::format(", {} {}", r.points, r.points == 1 ? say("point", "Punkt") : say("points", "Punkte"));
        }
    }
    for (const campaign::Decision& d : last_of(run.decisions)) {
        const campaign::Station* const fork = package.campaign.station(d.station);
        const auto option = fork == nullptr
                                ? std::vector<campaign::ForkOption>::const_iterator{}
                                : std::ranges::find(fork->fork.options, d.option, &campaign::ForkOption::id);
        if (fork != nullptr && option != fork->fork.options.end()) {
            // As he read it there: with the names of the map before that choice.
            const auto there = std::ranges::find_if(file.entrances, [&](const campaign::Entrance& e) {
                return e.run.station == d.station && campaign::on_the_way(e.run, run);
            });
            campaign::Run then = there == file.entrances.end() ? run : there->run;
            then.station = d.station;
            const auto known = names_as_game(package, file, then);
            out += std::format("{}{}: {}", out.empty() ? "" : "\n", say("Your choice", "Deine Entscheidung"),
                               Words{session, package, then, then.variables, known.get()}.say(option->text));
        }
    }
    return out.empty() ? say("The beginning of the campaign.", "Der Anfang der Kampagne.") : out;
}

std::vector<CampaignBox> ending_boxes(const Session& session, const campaign::Package& package,
                                      const campaign::Run& run, const CampaignSeat& seat) {
    const Words words{session, package, run, seat};
    const campaign::Station& station = *package.campaign.station(run.station);
    std::vector<CampaignBox> out;
    for (const campaign::Page& page : campaign::pages_now(package.campaign, run, station.ending.epilogue)) {
        out.push_back({words.say(station.title), words.say(page.text)});
    }
    return out;
}

ui::CampaignCardPage card_page(const Session& session, const campaign::Package& package, const campaign::Run& run,
                               const CampaignSeat& seat, const std::vector<std::string>& seen, bool again) {
    using enum campaign::Figure;
    const Words words{session, package, run, seat};
    const campaign::Campaign& story = package.campaign;
    const campaign::Ending& ending = story.station(run.station)->ending;
    const auto say = [&](std::string_view en, std::string_view de) { return campaign_words(session, en, de); };
    const campaign::Awards awards = campaign::awards_of(story);
    const campaign::Score score = campaign::score_of(run, ending);
    ui::CampaignCardPage out{
        .title = ending.victory ? say("Campaign won", "Kampagne gewonnen") : say("Campaign over", "Kampagne beendet"),
        .campaign = words.say(story.title),
        .ending = words.say(story.station(run.station)->title),
        .way_title = say("Your way", "Dein Weg"),
        .map_head = say("Map", "Karte"),
        .done = say("Done", "Fertig"),
        .again = again ? say("Another way", "Anderer Weg") : std::string{}};
    if (awards.points) {
        const auto rank = campaign::rank_of(story, run, ending);
        constexpr std::array<std::array<std::string_view, 2>, campaign::kMostRanks> kRanks{{{"Cadet", "Kadett"},
                                                                                            {"Lieutenant", "Leutnant"},
                                                                                            {"Captain", "Kapitän"},
                                                                                            {"Commodore", "Kommodore"},
                                                                                            {"Admiral", "Admiral"}}};
        if (rank) {
            out.rank =
                rank->name.empty() ? say(kRanks.at(rank->place)[0], kRanks.at(rank->place)[1]) : words.say(rank->name);
        }
        const std::string level = score.percent < 100   ? say("easy", "leicht")
                                  : score.percent > 100 ? say("hard", "schwer")
                                                        : say("normal", "normal");
        out.points = std::to_string(score.total);
        out.points_about = score.percent == 100
                               ? std::format("{}, {}", say("points", "Punkte"), level)
                               : std::format("{}, {}: {} %", say("points", "Punkte"), level, score.percent);
    }

    const campaign::StoryWay way = campaign::way_through(story, run, seen);
    for (std::size_t i = 0; i < way.stops.size(); ++i) {
        const bool end = i >= run.results.size();
        out.way.push_back(
            {.sign = end ? say("End", "Ende") : std::to_string(i + 1), .other = way.stops[i].other > 0, .end = end});
    }
    const auto unseen = [&](std::size_t n, std::string_view one, std::string_view many) {
        return n == 0 ? std::string{} : std::format("{} {}", n, n == 1 ? one : many);
    };
    const std::string maps = unseen(way.maps_unseen, say("map", "Karte"), say("maps", "Karten"));
    const std::string ends = unseen(way.endings_unseen, say("ending", "Ende"), say("endings", "Enden"));
    if (again && maps.empty() && ends.empty()) {
        out.again = say("Play again", "Noch einmal");  // there is no other way
    }
    if (!maps.empty() || !ends.empty()) {
        out.unseen = say("Not seen yet: ", "Noch nicht gesehen: ") + maps +
                     (maps.empty() || ends.empty() ? "" : say(" and ", " und ")) + ends;
    }

    // The table. A column nothing fills is not there.
    const auto column = [&](std::string head, int rank, const auto& cell, std::string sum, bool medals = false) {
        out.columns.push_back({.head = std::move(head), .rank = rank, .medals = medals});
        for (std::size_t i = 0; i < out.rows.size(); ++i) {
            out.rows[i].cells.push_back(cell(i));
        }
        out.sums.cells.push_back(std::move(sum));
    };
    const auto numbers = [&run](std::size_t i) { return campaign::numbers_of(run, i); };
    for (std::size_t i = 0; i < run.results.size(); ++i) {
        const campaign::MapResult& r = run.results[i];
        const campaign::Station* const map = story.station(r.station);
        // The title of an earlier map may name its places and empires, whose game is gone.
        const std::string title = map == nullptr ? r.station
                                  : i + 1 == run.results.size()
                                      ? words.say(map->title)
                                      : title_without_game(session, package, run, *map, Words::behind(session));
        out.rows.push_back({.map = std::format("{}  {}", i + 1, title), .medal = medal_sign(r.medal)});
    }
    if (out.rows.empty()) {  // a story without a map: nothing to count
        for (const std::string& key :
             campaign::lines_now(story, ending.card_lines, run.variables, run.level, sim::kMissionWon)) {
            out.lines.push_back(words.say(key));
        }
        return out;
    }
    out.sums.map = say("In all", "Zusammen");
    const auto any = [&](const auto& is) {
        bool found = false;
        for (std::size_t i = 0; i < run.results.size(); ++i) {
            found = found || is(i);
        }
        return found;
    };
    const auto sum = [&run](campaign::Figure f) { return campaign::sum_of(run, f); };
    const auto pair = [](std::int64_t a, std::int64_t b) {
        return a < 0 || b < 0 ? std::string{"-"} : std::format("{} / {}", a, b);
    };
    const auto known = [&](std::initializer_list<campaign::Figure> figures) {
        return any([&](std::size_t i) {
            return std::ranges::any_of(figures, [&](campaign::Figure f) { return numbers(i).at(f) > 0; });
        });
    };
    if (awards.medals && any([&](std::size_t i) { return run.results[i].medal != campaign::Medal::none; })) {
        column(
            say("Medal", "Medaille"), 1, [&](std::size_t i) { return medal_words(session, run.results[i].medal); }, {},
            true);
    }
    std::int64_t tries = 0;
    for (const campaign::MapResult& r : run.results) {
        tries += r.attempts;
    }
    column(
        say("Turns", "Spielzüge"), 0, [&](std::size_t i) { return std::to_string(run.results[i].turns); },
        std::to_string(score.turns));
    if (std::cmp_greater(tries, run.results.size())) {
        column(
            say("Attempts", "Versuche"), 4, [&](std::size_t i) { return std::to_string(run.results[i].attempts); },
            std::to_string(tries));
    }
    if (known({goals_of})) {
        column(
            say("Goals", "Ziele"), 3,
            [&](std::size_t i) { return pair(numbers(i).at(goals), numbers(i).at(goals_of)); },
            pair(sum(goals), sum(goals_of)));
    }
    if (known({battles_won, battles_lost})) {
        column(
            say("Battles won", "Siege"), 7, [&](std::size_t i) { return figure_words(numbers(i).at(battles_won)); },
            figure_words(sum(battles_won)));
    }
    if (known({ships_lost, ships_destroyed})) {
        column(
            say("Ships lost", "Verluste"), 5, [&](std::size_t i) { return figure_words(numbers(i).at(ships_lost)); },
            figure_words(sum(ships_lost)));
        column(
            say("Destroyed", "Zerstört"), 6,
            [&](std::size_t i) { return figure_words(numbers(i).at(ships_destroyed)); },
            figure_words(sum(ships_destroyed)));
    }
    if (awards.points) {
        column(
            say("Points", "Punkte"), 2, [&](std::size_t i) { return std::to_string(run.results[i].points); },
            std::to_string(score.maps + score.ending));
        if (score.ending > 0) {
            ui::CampaignCardPage::Row row{.map = say("Ending", "Ende"),
                                          .cells = std::vector<std::string>(out.columns.size())};
            row.cells.back() = std::to_string(score.ending);
            out.rows.push_back(std::move(row));
        }
    }

    const campaign::MapNumbers last = numbers(run.results.size() - 1);
    if (std::cmp_greater(tries, run.results.size())) {
        out.facts.push_back({.label = say("Turns with failed attempts", "Spielzüge mit Fehlversuchen"),
                             .value = figure_words(campaign::turns_with_failed(run))});
    }
    add_war_facts(session, out.facts, sum, any([&](std::size_t i) { return numbers(i).at(battles_won) >= 0; }));
    if (last.known()) {
        out.facts.push_back(
            {.label = say("Colonies at the end", "Kolonien am Ende"), .value = figure_words(last.at(colonies))});
        out.facts.push_back(
            {.label = say("Population at the end", "Bevölkerung am Ende"), .value = figure_words(last.at(people))});
        out.facts.push_back({.label = say("Technologies at the end", "Technologien am Ende"),
                             .value = figure_words(last.at(technologies))});
    }
    if (known({seconds})) {
        out.facts.push_back({.label = say("Playing time", "Spielzeit"), .value = time_words(sum(seconds))});
    }
    for (const int leader : campaign::leaders_all_the_way(run)) {
        if (std::string name = words.names.leader(leader); !name.empty()) {
            out.with.push_back(std::move(name));
        }
    }
    out.with_title = say("With you on every map", "Auf jeder Karte dabei");
    for (const std::string& key :
         campaign::lines_now(story, ending.card_lines, run.variables, run.level, sim::kMissionWon)) {
        out.lines.push_back(words.say(key));
    }
    return out;
}

ui::Transition show_card_page(Session& session, ui::CampaignCardPage page, ui::CampaignPage::Hooks hooks) {
    auto art = session.assets ? ui::load_campaign_card_art(*session.assets)
                              : Expected<std::shared_ptr<const ui::CampaignCardArt>, std::string>{
                                    Unexpected<std::string>{std::string{"no data folder is open"}}};
    if (!art) {
        OPENMOO2_LOG_WARN("app", "campaign: the card is not shown: {}", art.error());
        return hooks.go();
    }
    return ui::Transition::push(
        std::make_unique<ui::CampaignCardScreen>(std::move(*art), std::move(page), std::move(hooks)));
}

namespace {

// Who speaks: the people of an empire, a leader or a name of the author's; empty = nobody is named.
std::string speaker_of(const Words& words, const campaign::Speaker& by) {
    if (!by.name.empty()) {
        return words.say(by.name);
    }
    if (by.leader >= 0) {
        return words.names.leader(by.leader);
    }
    const int empire =
        by.empire.empty() || words.context.map == nullptr ? -1 : campaign::empire_number(*words.context.map, by.empire);
    return empire >= 0 && words.names.empire ? words.names.empire(empire) : std::string{};
}

// The lines of a talk that are said now.
std::vector<ui::SpokenLine> spoken(const Words& words, const std::vector<campaign::TalkLine>& talk,
                                   const std::vector<std::int64_t>& variables, campaign::Level level) {
    std::vector<ui::SpokenLine> out;
    for (const campaign::TalkLine& line : campaign::shown_now(*words.context.campaign, talk, variables, level)) {
        out.push_back({speaker_of(words, line.by), words.say(line.text)});
    }
    return out;
}

}  // namespace

SequencePart sequence_story(const Session& session, const campaign::Package& package, const campaign::Run& run,
                            const CampaignSeat& seat, std::size_t from) {
    const Words words{session, package, run, seat};
    const campaign::Station& station = *package.campaign.station(run.station);
    const std::string title = words.say(station.title);
    SequencePart part;
    std::vector<StoryItem>& out = part.items;
    const auto say = [&](const campaign::Room& room, std::vector<ui::SpokenLine> lines) {
        const bool same =
            !out.empty() && out.back().clip < 0 && room.kind != campaign::RoomKind::box && out.back().room == room;
        if (!same) {
            out.push_back({.title = title, .room = room});
        }
        std::ranges::move(lines, std::back_inserter(out.back().lines));
    };
    const std::vector<campaign::Step>& steps = station.sequence.steps;
    for (part.next = from; part.next < steps.size() && part.asks == nullptr; ++part.next) {
        const campaign::Step& step = steps[part.next];
        if (!campaign::holds(package.campaign, step.when, run.variables, run.level)) {
            continue;
        }
        switch (step.kind) {
            case campaign::StepKind::text:
                say({}, {{.text = words.say(step.text)}});
                break;
            case campaign::StepKind::room:
                say(step.room, {{speaker_of(words, step.by), words.say(step.text)}});
                break;
            case campaign::StepKind::clip:
                out.push_back({.clip = step.clip});
                if (!step.text.empty()) {
                    say({}, {{.text = words.say(step.text)}});
                }
                break;
            case campaign::StepKind::scene:
                if (const campaign::Scene* const scene = package.campaign.scene(step.scene); scene != nullptr) {
                    say(scene->room, spoken(words, scene->talk, run.variables, run.level));
                    part.asks = scene->answers.empty() ? nullptr : scene;
                }
                break;
        }
    }
    return part;
}

namespace {
std::unique_ptr<Words> words_at(const Session& session, const TalkPlace& at) {
    return at.seat != nullptr ? std::make_unique<Words>(session, at.package, at.run, *at.seat)
                              : std::make_unique<Words>(session, at.package, at.run, at.variables);
}
}  // namespace

std::vector<ui::SpokenLine> talk_lines(const Session& session, const TalkPlace& place,
                                       const std::vector<campaign::TalkLine>& lines) {
    return spoken(*words_at(session, place), lines, place.variables, place.run.level);
}

std::string talk_title(const Session& session, const TalkPlace& place) {
    return words_at(session, place)->say(place.package.campaign.station(place.run.station)->title);
}

std::shared_ptr<StoryQuestion> talk_question(const Session& session, const TalkPlace& place,
                                             const campaign::Scene& scene, std::uint32_t used,
                                             const std::function<bool(std::size_t answer)>& open,
                                             std::function<ui::Transition(std::size_t answer)> choose) {
    const auto words = words_at(session, place);
    auto out = std::make_shared<StoryQuestion>();
    if (const auto said = spoken(*words, scene.talk, place.variables, place.run.level); !said.empty()) {
        out->text = said.back().who.empty() ? said.back().text : said.back().who + ": " + said.back().text;
    }
    std::vector<std::size_t> places;
    std::optional<std::size_t> last;  // the first that is open and ends the talk
    for (std::size_t i = 0; i < scene.answers.size(); ++i) {
        if ((used >> i & 1U) != 0) {
            continue;
        }
        const campaign::SceneAnswer& a = scene.answers[i];
        ui::ChoiceOption option{.text = words->say(a.text), .open = open(i)};
        if (!option.open) {
            option.reason = a.needs_text.empty() ? campaign_words(session, "Not possible now", "Jetzt nicht möglich")
                                                 : words->say(a.needs_text);
        } else if (!a.again && !last) {
            last = places.size();
        }
        out->options.push_back(std::move(option));
        places.push_back(i);
    }
    out->by_itself = last.value_or(0);
    out->choose = [places = std::move(places), choose = std::move(choose)](std::size_t option) {
        return option < places.size() ? choose(places[option]) : ui::Transition::stay();
    };
    return out;
}

std::string open_goals_text(const Session& session, const CampaignGame& game) {
    const Words words{session, *game.package, game.run, game.state.variables};
    const campaign::Map& map = game.station().map;
    std::string out;
    for (std::size_t i = 0; i < map.goals.size() && i < game.state.goals.size(); ++i) {
        const sim::GoalProgress& goal = game.state.goals[i];
        if (!map.goals[i].required && goal.shown && goal.state == sim::GoalState::open) {
            out += "\n- " + campaign::goal_sentence(words.texts, map.goals[i], words.context);
        }
    }
    return out;
}

ui::Transition show_campaign_fork(Session& session, const campaign::Package& package, const campaign::Run& run,
                                  const CampaignSeat& seat, ui::ChoiceBoxScreen::Hooks hooks) {
    const Words words{session, package, run, seat};
    const campaign::Station& station = *package.campaign.station(run.station);
    std::vector<ui::ChoiceOption> options;
    std::size_t first = station.fork.options.size();  // the first that is open
    for (const campaign::ForkOption& o : station.fork.options) {
        ui::ChoiceOption out{.text = render::utf8_to_font_text(words.say(o.text)),
                             .open = campaign::holds(package.campaign, o.needs, run.variables, run.level)};
        if (!out.open) {
            out.reason = render::utf8_to_font_text(
                o.needs_text.empty() ? campaign_words(session, "Not possible now", "Jetzt nicht möglich")
                                     : words.say(o.needs_text));
        } else {
            first = std::min(first, options.size());
        }
        options.push_back(std::move(out));
    }
    auto art = session.assets ? ui::load_notice_box_art(*session.assets)
                              : Unexpected<std::string>{std::string{"no data folder is open"}};
    auto fonts = session.assets ? session.assets->fonts() : Unexpected<std::string>{std::string{"no fonts"}};
    if (!art || !fonts) {
        OPENMOO2_LOG_WARN("app", "campaign: the choice {} is not shown, option {} is taken: {}", station.id, first + 1,
                          !art ? art.error() : fonts.error());
        return hooks.choose(first);
    }
    const auto field = [&](std::string_view en, std::string_view de) {
        return render::utf8_to_font_text(campaign_words(session, en, de));
    };
    return ui::Transition::push(std::make_unique<ui::ChoiceBoxScreen>(
        *art, *fonts,
        ui::ChoiceBoxScreen::Words{
            .title = ui::fitting_box_title(**fonts, render::utf8_to_font_text(words.say(station.title))),
            .text = station.fork.text.empty() ? std::string{} : render::utf8_to_font_text(words.say(station.fork.text)),
            .back = field("Back", "Zurück"),
            .next = field("Next", "Weiter")},
        std::move(options), std::move(hooks), story_place(session, run)));
}

std::vector<std::string> news_reports(const Session& session, const CampaignGame& game,
                                      const std::vector<sim::MissionNews>& news) {
    const Words words{session, *game.package, game.run, game.state.variables, NamesFor::waiting};
    const campaign::Map& map = game.station().map;
    // Who may stay on the map he has won does not read its result, which names the goals (#2364). An answer that closes
    // the last goal takes the question away, too.
    const bool asked = game.map_ended() && !guide_speaks(game) && sim::asks_to_play_on(game.mission, game.state);
    std::vector<std::pair<std::string, std::string>> texts;  // who speaks or what it is, and the text behind it
    for (const sim::MissionNews& n : news) {
        using Kind = sim::MissionNews::Kind;
        if (n.kind == Kind::message) {
            texts.emplace_back(message_head(session, words, n), words.say(n.text));
            continue;
        }
        if (n.kind == Kind::script_stopped) {
            texts.emplace_back(std::string{}, script_stopped_text(session, game.script));
            continue;
        }
        if ((game.map_ended() && !asked) || n.index < 0 || static_cast<std::size_t>(n.index) >= map.goals.size() ||
            n.kind == Kind::failure || n.kind == Kind::eliminated) {
            continue;
        }
        if (asked && n.kind == Kind::goal_reached && map.goals[static_cast<std::size_t>(n.index)].required) {
            continue;  // the question says that the map is won
        }
        const std::string head = n.kind == Kind::goal_reached ? campaign_words(session, "Goal reached", "Ziel erreicht")
                                 : n.kind == Kind::goal_failed ? campaign_words(session, "Goal missed", "Ziel verfehlt")
                                                               : campaign_words(session, "New goal", "Neues Ziel");
        texts.emplace_back(
            head, campaign::goal_sentence(words.texts, map.goals[static_cast<std::size_t>(n.index)], words.context));
    }
    std::vector<std::string> out;
    const auto fonts = session.assets ? session.assets->fonts() : Unexpected<std::string>{std::string{"no fonts"}};
    for (const auto& [head, text] : texts) {
        const std::string codes = render::utf8_to_font_text(head.empty() ? text : std::format("{}: {}", head, text));
        const auto pages = fonts ? ui::spoken_box_pages(**fonts, codes, render::utf8_to_font_text(head))
                                 : std::vector<std::string>{codes};
        out.insert(out.end(), pages.begin(), pages.end());
    }
    return out;
}

}  // namespace openmoo2::app
