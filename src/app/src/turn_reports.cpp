// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The news, warnings and summary of a turn (turn_reports.hpp): collected right after the turn, then shown one box
// after the other; also the texts of event stories.
#include "openmoo2/app/turn_reports.hpp"

#include <algorithm>
#include <array>
#include <ctime>
#include <format>
#include <iterator>
#include <span>
#include <vector>

#include "battle_questions.hpp"
#include "door_seat.hpp"
#include "event_films.hpp"
#include "game_inputs.hpp"
#include "job_memory.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/local_time.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/log_words.hpp"
#include "openmoo2/sim/settlers.hpp"
#include "openmoo2/sim/summary_messages.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/invader_room_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/news_screen.hpp"
#include "openmoo2/ui/planet_words.hpp"
#include "openmoo2/ui/titled_box.hpp"
#include "openmoo2/ui/turn_summary_screen.hpp"
#include "openmoo2/ui/units.hpp"
#include "openmoo2/ui/video.hpp"
#include "shown_names.hpp"
#include "switch_asks.hpp"

namespace openmoo2::app {

bool every_monster_end_told(const Session& session) {
    return rule_option_on(session, "fix.events.monster_end_told");
}

namespace {

// JIMTEXT2 messages " the " and "your" (entry = 6 x number + language).
constexpr std::size_t kTextThe = 0x3D, kTextYour = 0x3E;
constexpr std::size_t kTextNewsTitle = 0x1D;  // JIMTEXT.LBX: the box of a news story without the studio
constexpr int kResearchFieldCount = 83, kApplicationCount = 212;
// The turn into this stardate brings a message of its own when the computer's date is 1 April.
constexpr std::int64_t kJokeStardate = 35024;

// The computer's local date is 1 April.
bool first_of_april() {
    const std::time_t now = std::time(nullptr);
    const std::optional<std::tm> local = local_time(now);
    return local && local->tm_mon == 3 && local->tm_mday == 1;
}

// One story text of an archive; empty with a warning when unreadable.
std::string message_entry(content::DataFiles& files, std::string_view archive, std::size_t entry) {
    auto bytes = files.entry(archive, entry);
    if (!bytes) {
        OPENMOO2_LOG_WARN("app", "report text {} entry {}: {}", archive, entry, bytes.error());
        return {};
    }
    auto text = formats::parse_message(*bytes, std::format("{}:{}", archive, entry));
    if (!text) {
        OPENMOO2_LOG_WARN("app", "report text {} entry {}: {}", archive, entry, text.error().message);
        return {};
    }
    return *text;
}

// The message of an archive in the data's language; empty with a warning when missing.
std::string message_text(Session& s, std::string_view archive, std::size_t number) {
    auto text = s.assets->language_message(archive, number);
    if (!text) {
        OPENMOO2_LOG_WARN("app", "report text {} message {}: {}", archive, number, text.error());
        return {};
    }
    return *text;
}

// The planet's name as printed everywhere in the game (star name and place; the first place is a word).
std::string planet_name(Session& s, const sim::TurnState& st, int planet) {
    if (planet < 0 || planet >= st.planets.count()) {
        return {};
    }
    return printed_planet_name(s, static_cast<std::uint16_t>(st.planets.u8(planet, 2)),
                               static_cast<std::uint16_t>(planet));
}

// Star name from the save; empty when out of range.
std::string star_name(const Session& s, int star) {
    return s.save && star >= 0 && static_cast<std::size_t>(star) < s.save->stars.size()
               ? s.save->stars[static_cast<std::size_t>(star)].name
               : std::string{};
}

std::string capitalised(std::string text) {
    if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') {
        text[0] = static_cast<char>(text[0] - 'a' + 'A');
    }
    return text;
}

}  // namespace

// The event story archive of the data's language.
std::string event_archive(unsigned language) {
    constexpr std::array<char, 6> letters{'E', 'G', 'F', 'S', 'I', 'E'};
    return std::format("EVENTMS{}.LBX", letters[language < letters.size() ? language : 0]);
}

// Fills the codes 0x80..0x92 of a story text with the values; missing_code names the first one without a value.
ExpandedStory expand_story(std::string_view text, const StoryValues& v) {
    ExpandedStory out;
    // The original's plural ending: more than one or none, English only.
    const auto plural = [&v](const std::optional<int>& n) { return v.english && n && (*n > 1 || *n == 0) ? "s" : ""; };
    const auto number = [](const std::optional<int>& n) { return n ? std::to_string(*n) : std::string{}; };
    const auto text_of = [&](unsigned char c, const std::optional<std::string>& value) {
        if (!value) {
            out.missing_code = out.missing_code != 0 ? out.missing_code : c;
            return;
        }
        out.text += *value;
    };
    const auto need_number = [&](unsigned char c, const std::optional<int>& n) {
        if (!n) {
            out.missing_code = out.missing_code != 0 ? out.missing_code : c;
        }
    };
    // "the" / "your" and the race name of an empire. The word " the " is added as it is (with its leading space, so a
    // story's own space before the code gives two spaces, verified 2026-12-18); at the start of the text the first
    // letter of the word gets a capital, which for " the " is its second character.
    const auto the_word = [&](bool is_viewer) {
        if (is_viewer) {
            return;
        }
        std::string word = v.third_word;
        if (out.text.empty()) {
            const std::size_t at = word.size() > 1 ? 1 : 0;
            if (at < word.size() && word[at] >= 'a' && word[at] <= 'z') {
                word[at] = static_cast<char>(word[at] - 'a' + 'A');
            }
        }
        out.text += word;
    };
    const auto race_word = [&](unsigned char c, bool is_viewer, const std::optional<std::string>& race) {
        if (is_viewer) {
            out.text += out.text.empty() ? capitalised(v.viewer_word) : v.viewer_word;
        } else {
            text_of(c, race);
        }
    };
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x80 || c > 0x92) {
            out.text.push_back(ch);
            continue;
        }
        switch (c) {
            case 0x80:
                text_of(c, v.colony);
                break;
            case 0x81:
                need_number(c, v.n1);
                out.text += number(v.n1);
                break;
            case 0x82:
                need_number(c, v.n2);
                out.text += number(v.n2);
                break;
            case 0x83:
                need_number(c, v.n1);
                out.text += plural(v.n1);
                break;
            case 0x84:
                need_number(c, v.n2);
                out.text += plural(v.n2);
                break;
            case 0x85:
                text_of(c, v.subject_race);
                break;
            case 0x86:
                text_of(c, v.field);
                break;
            case 0x87:
                text_of(c, v.field_n1);
                break;
            case 0x88:
                text_of(c, v.leader_of_empire);
                break;
            case 0x89:
                text_of(c, v.leader_record);
                break;
            case 0x8A:
                text_of(c, v.second_race);
                break;
            case 0x8B:
                text_of(c, v.star);
                break;
            case 0x8C:
                text_of(c, v.richness);
                break;
            case 0x8D:
                text_of(c, v.tech1);
                break;
            case 0x8E:
                text_of(c, v.tech2);
                break;
            case 0x8F:
                the_word(v.subject_is_viewer);
                break;
            case 0x90:
                race_word(c, v.subject_is_viewer, v.subject_race);
                break;
            case 0x91:
                the_word(v.second_is_viewer);
                break;
            case 0x92:
                race_word(c, v.second_is_viewer, v.second_race);
                break;
            default:
                break;
        }
    }
    return out;
}

// The values of one news item, looked up through `names`; `base` holds the fixed words.
StoryValues story_values(const sim::StoryArgs& g, int viewer, const StoryNames& names, const StoryValues& base) {
    StoryValues v = base;
    const auto get = [](const auto& fn, const std::optional<int>& n) -> std::optional<std::string> {
        return n && fn ? fn(*n) : std::nullopt;
    };
    v.subject_is_viewer = g.subject == viewer;
    v.second_is_viewer = g.second == viewer;
    v.subject_race = get(names.race, g.subject >= 0 ? std::optional<int>{g.subject} : std::nullopt);
    v.second_race = get(names.race, g.second >= 0 ? std::optional<int>{g.second} : std::nullopt);
    v.n1 = g.n1;
    v.n2 = g.n2;
    v.colony = get(names.colony, g.colony);
    v.star = get(names.star, g.star);
    v.leader_record = get(names.leader_record, g.leader_record);
    v.leader_of_empire = get(names.leader_of_empire, g.leader_empire);
    v.field = get(names.field, g.field);
    v.field_n1 = get(names.field, g.n1);
    v.tech1 = get(names.tech, g.tech1);
    v.tech2 = get(names.tech, g.tech2);
    v.richness = get(names.richness, g.n1);
    return v;
}

namespace {

// The names of the game that one story can need.
NewsNames names_of(const Session& session, const sim::TurnState& state, const sim::StoryArgs& args) {
    NewsNames out;
    const auto& players = session.save->players;
    const auto empire = [&](std::optional<int> e, auto name) -> std::optional<std::string> {
        return e && *e >= 0 && static_cast<std::size_t>(*e) < players.size()
                   ? std::optional<std::string>{name(players[static_cast<std::size_t>(*e)])}
                   : std::nullopt;
    };
    const auto race = [](const save::Player& p) { return p.race; };
    out.subject_race = empire(args.subject, race);
    out.second_race = empire(args.second, race);
    out.leader_of_empire = empire(args.leader_empire, [](const save::Player& p) { return p.leader; });
    if (args.colony && *args.colony >= 0 && *args.colony < state.colonies.count()) {
        const int planet = state.colonies.i16(*args.colony, 2);
        out.colony_star.emplace();
        if (planet >= 0 && planet < state.planets.count()) {
            const auto star = static_cast<std::uint16_t>(state.planets.u8(planet, 2));
            out.colony_star = star_name(session, star);
            out.colony_place = place_of_planet(session, star, static_cast<std::uint16_t>(planet));
        }
    }
    if (args.star && *args.star >= 0 && static_cast<std::size_t>(*args.star) < session.save->stars.size()) {
        out.star = star_name(session, *args.star);
    }
    if (args.leader_record && *args.leader_record >= 0 && *args.leader_record < state.leaders.count()) {
        out.leader_record = leader_name(state.leaders, *args.leader_record);
    }
    return out;
}

}  // namespace

// Right after a turn: invader notice and news stories with their draws from the turn's generator.
void collect_turn_reports(Session& session, sim::TurnState& state, std::span<const sim::EmpireEnd> ended,
                          std::span<const sim::GoneColony> gone) {
    session.pending_reports.clear();
    const TurnNews news = gather_turn_news(session, state, ended, gone);
    tell_turn_news(session, state, news);
}

TurnNews gather_turn_news(Session& session, sim::TurnState& state, std::span<const sim::EmpireEnd> ended,
                          std::span<const sim::GoneColony> gone) {
    TurnNews out;
    out.invaders = sim::invader_notice(sim::layout_of(state.players), state.ships, state.num_ships, state.stars,
                                       state.stardate, state.invaders.last_attack, session.viewer, state.rng);
    OPENMOO2_LOG_DEBUG("app", "gather_turn_news: player {}, invader notice={}", session.viewer,
                       out.invaders.has_value());
    if (!session.files || !session.assets || !session.save) {
        return out;
    }
    // The opening lines are drawn at random. In the original and in Classic only when the news are shown; that switch
    // is the player's own, so in the Remake it only shows or hides them and the game stays the same (#939).
    const bool drawn = session.options.event_news || (session.game_is_remake() && !session.news_drawn_as_shown);
    const bool every_end = every_monster_end_told(session);
    std::vector<sim::NewsItem> items =
        sim::collect_news(state.events, state.planets, state.rng, drawn, every_end, session.game_is_remake());
    if (session.program_is_remake()) {  // tells more, draws nothing
        sim::add_empire_ends(items, ended, drawn);
    }
    const auto rules = play_rules(session);
    for (sim::NewsItem& it : items) {
        // Its colony is gone since the event: the planet still has the name, and the log leads to the star.
        const auto planet =
            session.program_is_remake() ? sim::gone_planet(it, gone, state.planets) : std::optional<int>{};
        if (planet) {
            it.args.colony.reset();
            it.args.star = state.planets.u8(*planet, 2);
        }
        NewsTold told{.names = names_of(session, state, it.args)};
        if (planet) {
            const auto star = static_cast<std::uint16_t>(state.planets.u8(*planet, 2));
            told.names.colony_star = star_name(session, star);
            told.names.colony_place = place_of_planet(session, star, static_cast<std::uint16_t>(*planet));
        }
        if (it.kind == sim::kRankingNews && rules) {
            for (const int empire : sim::news_ranking(state, rules->economy, it.a)) {
                const bool known = empire >= 0 && static_cast<std::size_t>(empire) < session.save->players.size();
                told.ranking.push_back(known ? session.save->players[static_cast<std::size_t>(empire)].race
                                             : std::string{});
            }
        }
        told.item = std::move(it);
        out.items.push_back(std::move(told));
    }
    return out;
}

TurnNews only_what_is_told(Session& session, TurnNews news) {
    if (!session.files || !session.assets) {
        return {.invaders = news.invaders};
    }
    const std::string archive = event_archive(session.assets->language());
    for (NewsTold& told : news.items) {
        const std::string text =
            message_entry(*session.files, archive, static_cast<std::size_t>(told.item.story_entry));
        const auto says = [&text](std::initializer_list<int> codes) {
            return std::ranges::any_of(codes,
                                       [&text](int c) { return text.find(static_cast<char>(c)) != std::string::npos; });
        };
        const auto drop_unless = [](bool is_told, auto& value) {
            if (!is_told) {
                value = {};
            }
        };
        const sim::NewsItem all = std::exchange(told.item, {});
        told.item.kind = told.item.slot = all.kind;
        told.item.intro_entry = all.intro_entry;
        told.item.story_entry = all.story_entry;
        sim::StoryArgs& args = told.item.args;
        args = all.args;
        // 0x8F and 0x91 ("the" or "your") stand before a race.
        args.subject = says({0x85, 0x8F, 0x90}) ? args.subject : -1;
        args.second = says({0x8A, 0x91, 0x92}) ? args.second : -1;
        drop_unless(says({0x80}), args.colony);
        const bool at_star = says({0x80}) && !args.colony;  // of a colony that is gone the star is left
        drop_unless(says({0x81, 0x83, 0x87, 0x8C}), args.n1);
        drop_unless(says({0x82, 0x84}), args.n2);
        drop_unless(says({0x86}), args.field);
        drop_unless(says({0x88}), args.leader_empire);
        drop_unless(says({0x89}), args.leader_record);
        drop_unless(says({0x8B}) || at_star, args.star);
        drop_unless(says({0x8D}), args.tech1);
        drop_unless(says({0x8E}), args.tech2);
        drop_unless(args.subject >= 0, told.names.subject_race);
        drop_unless(args.second >= 0, told.names.second_race);
        drop_unless(args.leader_empire.has_value(), told.names.leader_of_empire);
        drop_unless(args.leader_record.has_value(), told.names.leader_record);
        drop_unless(args.star.has_value(), told.names.star);
        drop_unless(says({0x80}), told.names.colony_star);
        drop_unless(says({0x80}), told.names.colony_place);
    }
    return news;
}

void tell_turn_news(Session& session, const sim::TurnState& state, const TurnNews& news) {
    session.pending_news.clear();
    session.news_events.clear();
    session.pending_invaders = news.invaders;
    if (!session.files || !session.assets || !session.save) {
        return;
    }
    content::DataFiles& files = *session.files;
    const int viewer = session.viewer;
    const std::string archive = event_archive(session.assets->language());
    StoryValues values;
    values.viewer_word = message_text(session, "JIMTEXT2.LBX", kTextYour);
    values.third_word = message_text(session, "JIMTEXT2.LBX", kTextThe);
    values.english = session.assets->language() == 0;
    auto tech_names = session.assets->tech_names();
    auto e_strings = session.assets->e_strings();
    const bool broadcast = session.options.event_news;
    for (const NewsTold& told : news.items) {
        const sim::NewsItem& it = told.item;
        std::string story = message_entry(files, archive, static_cast<std::size_t>(it.story_entry));
        if (story.empty()) {
            continue;
        }
        // Research fields are the first 83 names of the technology list, the applications follow (tech id + 83).
        const auto tech = [&](int n) -> std::optional<std::string> {
            if (tech_names && n >= 0 && static_cast<std::size_t>(n) < (*tech_names)->size()) {
                return (**tech_names)[static_cast<std::size_t>(n)];
            }
            return std::nullopt;
        };
        StoryNames names;
        names.field = [&](int f) { return f >= 0 && f < kResearchFieldCount ? tech(f) : std::nullopt; };
        names.tech = [&](int t) {
            return t >= 0 && t < kApplicationCount ? tech(kResearchFieldCount + t) : std::nullopt;
        };
        names.richness = [&](int r) -> std::optional<std::string> {
            if (r < 0 || r >= 5 || !e_strings) {
                return std::nullopt;
            }
            auto word = (*e_strings)->at(ui::kPlanetMineralWords[static_cast<std::size_t>(r)]);
            return word ? std::optional<std::string>{std::string{*word}} : std::nullopt;
        };
        StoryValues v = story_values(it.args, viewer, names, values);
        v.subject_race = told.names.subject_race;
        v.second_race = told.names.second_race;
        v.leader_of_empire = told.names.leader_of_empire;
        v.leader_record = told.names.leader_record;
        v.star = told.names.star;
        if (told.names.colony_star) {
            v.colony = planet_label(session, *told.names.colony_star, told.names.colony_place);
        }
        const ExpandedStory done = expand_story(story, v);
        if (done.missing_code != 0) {
            OPENMOO2_LOG_WARN("app",
                              "event kind {} (story entry {}): the value of code 0x{:02X} is unknown, story not shown",
                              it.kind, it.story_entry, done.missing_code);
            continue;
        }
        // The ranking behind its headline; the message log has one line, so the names follow each other there.
        std::string shown = done.text;
        std::string logged = done.text;
        if (it.kind == sim::kRankingNews && session.rules) {
            std::size_t place = 0;
            for (const std::string& race : told.ranking) {
                ++place;
                logged += std::format("{}{}. {}", place == 1 ? " " : ", ", place, race);
            }
            shown = ui::with_ranking(done.text, told.ranking);
        }
        session.news_events.push_back(news_event(session, state, it.args, logged));  // the message log (#293)
        OPENMOO2_LOG_INFO("app", "news: event kind {} (empires {} and {}, colony {}, star {}, field {}, technology {})",
                          it.kind, it.args.subject, it.args.second, it.args.colony.value_or(-1),
                          it.args.star.value_or(-1), it.args.field.value_or(-1), it.args.tech1.value_or(-1));
        session.pending_news.push_back(
            {it.kind,
             broadcast ? message_entry(files, archive, static_cast<std::size_t>(it.intro_entry)) : std::string{},
             std::move(shown)});
    }
    OPENMOO2_LOG_DEBUG("app", "tell_turn_news: {} news stories", session.pending_news.size());
}

namespace {

// The block of an empire in the windows that wait for whoever has not sat down; a new one when there is none.
WaitingWindows& waiting_block(Session& session, std::uint16_t empire) {
    const auto own = std::ranges::find(session.loaded_windows, empire, &WaitingWindows::empire);
    return own != session.loaded_windows.end() ? *own : session.loaded_windows.emplace_back(WaitingWindows{empire});
}

// What a box about a lost planet tells; the numbers stand in the line for a person at another computer.
enum class Loss : std::uint8_t { destroyed, taken, leader };

// The words of such a box in one language: between the planet's name and the other empire's race (or the leader's
// name), and behind it.
struct LossWords {
    std::string_view between{};
    std::string_view after{};
};

constexpr LossWords kTakenEnglish{.between = " is lost: the colony was taken over by mind control (", .after = ")."};
constexpr LossWords kTakenGerman{.between = " ist verloren: Die Kolonie wurde durch Gedankenkontrolle übernommen (",
                                 .after = ")."};
constexpr LossWords kDestroyedEnglish{.between = " is destroyed: the weapon of a computer player (",
                                      .after = ") broke up the whole planet. Only an asteroid field is left."};
constexpr LossWords kDestroyedGerman{
    .between = " ist zerstört: Die Waffe eines Computergegners (",
    .after = ") hat den ganzen Planeten zerbrochen. Nur ein Asteroidenfeld ist übrig."};
constexpr LossWords kLeaderEnglish{.between = " is lost. Your leader ", .after = " died there."};
constexpr LossWords kLeaderGerman{.between = " ist verloren. Von deinen Anführern starb dort ", .after = "."};

// The box in the language of the program. The names are in the letters of the game's fonts already.
std::string loss_text(Session& session, Loss loss, const std::string& planet, const std::string& name) {
    static constexpr std::array<std::array<const LossWords*, 2>, 3> kWords{
        {{&kDestroyedEnglish, &kDestroyedGerman}, {&kTakenEnglish, &kTakenGerman}, {&kLeaderEnglish, &kLeaderGerman}}};
    const LossWords& words =
        *kWords.at(static_cast<std::size_t>(loss)).at(session.language == Language::german ? 1 : 0);
    return planet + render::utf8_to_font_text(words.between) +
           (loss == Loss::leader ? name : waiting_text(session, name, false)) + render::utf8_to_font_text(words.after);
}

// The box about spies who had to go, in the language of the program.
std::string left_spies_text(const Session& session, std::string_view number) {
    const bool german = session.language == Language::german;
    if (number == "1") {
        return render::utf8_to_font_text(german ? "Das Geld ist ausgegangen: Ein Spion hat dich verlassen."
                                                : "The money has run out: one of your spies has left you.");
    }
    return render::utf8_to_font_text(
        german ? std::format("Das Geld ist ausgegangen: {} Spione haben dich verlassen.", number)
               : std::format("The money has run out: {} of your spies have left you.", number));
}

// Whether a waiting text is the number of spies who left, for a person at another computer.
bool is_left_spies_box(std::string_view report) noexcept {
    // "<mark>3|<number>"
    constexpr std::size_t kNumber = 3, kMostDigits = 5;
    return report.size() > kNumber && report.size() <= kNumber + kMostDigits && report[0] == kLostPlanetMark &&
           report[1] == kLeftSpies && report[2] == '|' &&
           std::ranges::all_of(report.substr(kNumber), [](char c) { return c >= '0' && c <= '9'; });
}

// Whether an empire is a person who still plays: only such a one gets a box.
bool plays_on(const sim::TurnState& state, int empire) {
    constexpr int kEliminated = 0x24, kControl = 0x28, kHuman = 100;
    return empire >= 0 && empire < state.num_players && state.players.u8(empire, kControl) == kHuman &&
           state.players.u8(empire, kEliminated) == 0;
}

// Whether he may read his box at another computer, in the language there. In a network game that is not known yet:
// whoever is played for here can be back before the next turn. Read here, the box gets its words from
// lost_planet_words().
bool may_read_elsewhere(const Session& session, int empire) {
    return session.guests || session.far_people.contains(static_cast<std::uint16_t>(empire));
}

// Shows a box, or with several people keeps it until the one it is for sits down.
void give_box(Session& session, int empire, const std::string& text) {
    if (!played_by_seats(session)) {
        session.pending_reports.push_back(lost_planet_words(session, text));  // it is shown here
        return;
    }
    waiting_block(session, static_cast<std::uint16_t>(empire)).reports.push_back(text);
}

// A box for every human who lost a planet by an effect of this source (planet, former owner, the other empire or the
// leader who died).
void tell_lost_planets(Session& session, const sim::TurnState& state, std::string_view source, Loss loss) {
    if (session.program_is_classic() || !session.save) {
        return;
    }
    for (const sim::TurnEffect& e : state.effects) {
        if (e.source != source || e.v.size() != 3) {
            continue;
        }
        const int planet = static_cast<int>(e.v[0]), before = static_cast<int>(e.v[1]),
                  other = static_cast<int>(e.v[2]);
        const int others = loss == Loss::leader ? state.leaders.count() : state.num_players;
        if (!plays_on(state, before) || other < 0 || other >= others) {
            continue;
        }
        const std::string name = loss == Loss::leader ? leader_name(state.leaders, other)
                                                      : session.save->players[static_cast<std::size_t>(other)].race;
        std::string text;
        if (may_read_elsewhere(session, before) && planet >= 0 && planet < state.planets.count()) {
            const auto star = static_cast<std::uint16_t>(state.planets.u8(planet, 2));
            // Numbers and names, for a person at another computer: "<mark><Loss>|<place>|<star>_<name>".
            // A bar in a name is a letter of the data's fonts; the underscore no field takes (#2217).
            text = std::format("{}{}|{}|{}_{}", kLostPlanetMark, static_cast<int>(loss),
                               place_of_planet(session, star, static_cast<std::uint16_t>(planet)),
                               star_name(session, star), name);
        } else {
            text = loss_text(session, loss, planet_name(session, state, planet), name);
        }
        OPENMOO2_LOG_DEBUG("app", "empire {} is told of planet {} ({}, number {})", before, planet, source, other);
        give_box(session, before, text);
    }
}

}  // namespace

void keep_for_news(Session& session, const save::SaveFile& next, const sim::TurnState& state) {
    const std::vector<sim::EmpireEnd> ended = sim::empires_ended(state);
    const std::vector<sim::GoneColony> gone = sim::colonies_gone(state);
    if (session.game_is_classic() || (ended.empty() && gone.empty())) {
        return;
    }
    for (const save::Seat& seat : save::living_seats(next)) {
        WaitingWindows& block = waiting_block(session, seat.empire);
        block.ended = ended;
        block.gone = gone;
    }
    OPENMOO2_LOG_DEBUG("app", "{} empires left the game, {} colonies went with their star: kept for whoever sits down",
                       ended.size(), gone.size());
}

void tell_mind_control(Session& session, const sim::TurnState& state) {
    tell_lost_planets(session, state, sim::kMindTaken, Loss::taken);
}

void tell_lost_leaders(Session& session, const sim::TurnState& state) {
    tell_lost_planets(session, state, sim::kLeaderLost, Loss::leader);
}

void tell_left_spies(Session& session, const sim::TurnState& state) {
    if (session.program_is_classic() || !session.save) {
        return;
    }
    for (const sim::TurnEffect& e : state.effects) {
        if (e.source != sim::kSpiesLeft || e.v.size() != 2 || e.v[1] <= 0 ||
            !plays_on(state, static_cast<int>(e.v[0]))) {
            continue;
        }
        const int empire = static_cast<int>(e.v[0]);
        const std::string number = std::to_string(e.v[1]);
        const bool far = may_read_elsewhere(session, empire);
        OPENMOO2_LOG_DEBUG("app", "empire {} is told that {} of its spies left for want of money", empire, number);
        give_box(session, empire,
                 far ? std::format("{}{}|{}", kLostPlanetMark, kLeftSpies, number) : left_spies_text(session, number));
    }
}

bool is_lost_planet_box(std::string_view report) noexcept {
    if (is_left_spies_box(report)) {
        return true;
    }
    // "<mark><0..2>|<digit>|" and two names with a sign between them: `_`, a bar in older saves.
    constexpr std::size_t kNames = kLostPlanetHead;
    return report.size() > kNames && report[0] == kLostPlanetMark && report[1] >= '0' && report[1] <= '2' &&
           report[2] == '|' && report[3] >= '0' && report[3] <= '9' && report[4] == '|' &&
           report.find_first_of("_|", kNames) != std::string_view::npos;
}

std::string lost_planet_words(Session& session, const std::string& report) {
    if (report.empty() || report.front() != kLostPlanetMark) {
        return report;
    }
    if (is_left_spies_box(report)) {
        return left_spies_text(session, std::string_view{report}.substr(3));
    }
    std::array<std::string, 4> part;  // Loss, place, star, race or leader
    std::string_view rest = std::string_view{report}.substr(1);
    for (std::size_t n = 0; n < 2; ++n) {
        const std::size_t bar = rest.find('|');
        part[n] = rest.substr(0, bar);
        rest = bar == std::string_view::npos ? std::string_view{} : rest.substr(bar + 1);
    }
    std::size_t between = rest.rfind('_');
    if (between == std::string_view::npos) {
        between = rest.find('|');  // a save of a program from before
    }
    part[2] = rest.substr(0, between);
    if (between != std::string_view::npos) {
        part[3] = rest.substr(between + 1);
    }
    const int place = part[1].size() == 1 && part[1][0] >= '0' && part[1][0] <= '9' ? part[1][0] - '0' : 0;
    const Loss loss = part[0] == "2" ? Loss::leader : part[0] == "1" ? Loss::taken : Loss::destroyed;
    return loss_text(session, loss, planet_label(session, part[2], place), part[3]);
}

void tell_destroyed_planets(Session& session, const sim::TurnState& state) {
    tell_lost_planets(session, state, sim::kPlanetDestroyed, Loss::destroyed);
}

// Puts the turn's messages into the save's queue and decides whether the summary opens.
bool store_turn_messages(Session& session, save::SaveFile& next, const sim::TurnState& state) {
    std::vector<std::pair<int, sim::Message>> messages;
    for (const sim::TurnEffect& e : state.effects) {
        if (auto message = sim::message_of(e)) {
            messages.push_back(*message);
        }
    }
    const bool joke = state.stardate == kJokeStardate && session.first_of_april.value_or(first_of_april());
    if (joke) {
        for (int empire = state.num_players; empire-- > 0;) {
            messages.emplace_back(empire, sim::make_message(sim::MessageKind::joke));
        }
    }
    save::share_message_queue(next, *session.save);  // the game as the turn began
    save::write_queued_messages(next, messages);
    OPENMOO2_LOG_DEBUG("app", "store_turn_messages: {} messages queued", messages.size());
    session.pending_summary = summary_opens(session, next);
    return joke;
}

// The summary list opens when one of the viewer's messages is worth it under the player's two switches.
bool summary_opens(const Session& session, const save::SaveFile& game) {
    // The player's two switches: the list never opens by itself, or for serious messages only.
    const auto mine = save::queued_messages(game, session.viewer);
    return session.options.turn_summary && std::ranges::any_of(mine, [&](const sim::MessageRecord& record) {
               return sim::message_opens_summary(sim::message_from_bytes(record), session.viewer,
                                                 session.options.serious_reports,
                                                 rule_option_on(session, "fix.ui.serious_reports"));
           });
}

constexpr std::string_view kWaveClip = "ANATKFIN";

// The window or film for a wave of invaders.
ui::Transition next_invader_notice(Session& session) {
    if (!session.pending_invaders || !session.assets || !session.files) {
        return ui::Transition::stay();
    }
    const sim::InvaderNotice notice = *session.pending_invaders;
    session.pending_invaders.reset();
    if (notice.room) {
        OPENMOO2_LOG_DEBUG("app", "invader notice: room={} line={}", notice.room, static_cast<int>(notice.line));
        auto art = ui::load_invader_room_art(*session.assets, notice.line);
        if (!art) {
            tell_lost_window(session, "wave of the invaders", art.error());
            return ui::Transition::stay();
        }
        auto room = std::make_unique<ui::InvaderRoomScreen>(std::move(*art), session.options.animations);
        room->set_own_pictures(own_pictures(session, OwnPicture::invaders_cave),
                               own_pictures(session, OwnPicture::invaders));
        return ui::Transition::push(std::move(room));
    }
    auto film = event_film(session, kWaveClip);
    if (!film) {
        tell_lost_window(session, "film of a wave", film.error());
        return ui::Transition::stay();
    }
    return ui::Transition::push(std::move(*film));
}

// Colonists on their way, one row for every planet and turn of arrival, in the language of the messages above them.
std::vector<ui::SummaryRow> settler_rows(Session& session, const sim::TurnState& state) {
    std::vector<ui::SummaryRow> out;
    if (!session.comforts.settlers || !session.assets) {
        return out;
    }
    const char separator = ui::stardate_separator(session.assets->language());  // as the map writes the date
    for (const sim::SettlerGroup& group : sim::settlers_under_way(state, session.viewer)) {
        out.push_back({.text = ui::settler_row(printed_planet_name(session, group.star, group.planet), group.count,
                                               group.turns, state.stardate + date_shift(session), separator,
                                               group.colony >= 0, list_language(session)),
                       .colony = group.colony});
    }
    OPENMOO2_LOG_DEBUG("app", "settler_rows: {} rows about colonists under way", out.size());
    return out;
}

// Not an order: whoever has read the messages does not get them again.
void note_summary_shown(Session& session) {
    session.undo.observe(session);
    if (session.door) {
        const ScreenMark mark{.kind = ScreenMark::Kind::summary_shown};
        session.door->mark(session, mark);
        session.undo.absorb(session, [mark](Session& s) {
            if (s.door) {
                s.door->mark(s, mark);
            }
        });
        return;
    }
    const bool look = only_looked(session) && save::messages_shown(*session.save, session.viewer);  // once more
    auto shown = std::make_shared<save::SaveFile>(*session.save);
    save::set_messages_shown(*shown, session.viewer);
    const auto before_mark = session.save;
    session.save = std::move(shown);
    keep_jobs(session, before_mark);
    session.undo.absorb(session, [](Session& s) {
        auto again = std::make_shared<save::SaveFile>(*s.save);
        save::set_messages_shown(*again, s.viewer);
        s.save = std::move(again);
    });
    if (look) {
        note_look(session);
    }
}

Expected<std::vector<ui::SummaryRow>, std::string> summary_rows(Session& session, const sim::TurnState& state) {
    // One translation names the spy's side before the ruler.
    const bool spy_word_first = session.assets->language() == 4;
    std::vector<sim::SummaryMessage> messages;
    for (const sim::MessageRecord& record : save::queued_messages(*session.save, session.viewer)) {
        messages.push_back(sim::summary_message(state, session.viewer, record, spy_word_first));
        OPENMOO2_LOG_INFO("app", "turn summary tells empire {}: {}", session.viewer,
                          sim::message_words(sim::message_from_bytes(record)));
    }
    show_own_races(session, messages);
    auto texts = ui::summary_texts(*session.assets, messages);
    if (!texts) {
        return Unexpected{texts.error()};
    }
    std::vector<ui::SummaryRow> rows;
    for (std::size_t i = 0; i < messages.size(); ++i) {
        if (!(*texts)[i].empty()) {
            rows.push_back({.text = std::move((*texts)[i]), .colony = messages[i].colony});
        }
    }
    std::ranges::move(settler_rows(session, state), std::back_inserter(rows));
    return rows;
}

// The turn summary list; a click on a row about a colony opens it. Showing it marks the messages shown.
ui::Transition next_turn_summary(Session& session) {
    if (!session.pending_summary || !session.save || !session.assets) {
        return ui::Transition::stay();
    }
    session.pending_summary = false;
    auto art = ui::load_turn_summary_art(*session.assets);
    auto state = save::to_turn_state(*session.save, session.save_name);
    if (!art || !state) {
        tell_lost_window(session, "turn summary", !art ? art.error() : state.error().message);
        return ui::Transition::stay();
    }
    auto told = summary_rows(session, *state);
    if (!told) {
        tell_lost_window(session, "turn summary", told.error());
        return ui::Transition::stay();
    }
    std::vector<std::string> rows;
    std::vector<int> colonies;  // per row: the viewer's colony it is about, or -1
    for (ui::SummaryRow& row : *told) {
        rows.push_back(std::move(row.text));
        colonies.push_back(row.colony);
    }
    note_summary_shown(session);
    OPENMOO2_LOG_INFO("app", "turn summary: {} records", rows.size());
    return ui::Transition::push(std::make_unique<ui::TurnSummaryScreen>(
        *art, std::move(rows), [&session, colonies = std::move(colonies)](std::size_t row) -> ui::Transition {
            if (row >= colonies.size() || colonies[row] < 0) {
                return ui::Transition::stay();
            }
            OPENMOO2_LOG_DEBUG("app", "turn summary: colony {} opened", colonies[row]);
            auto screen = open_colony_screen(session, static_cast<std::uint16_t>(colonies[row]));
            if (!screen) {
                return cannot_open(session, screen.error());
            }
            return ui::Transition::push(std::move(*screen));
        }));
}

// The next box of the turn: the news studio (or one box per story), then the program's own reports.
ui::Transition next_turn_report(Session& session) {
    if (!session.pending_news.empty() && session.assets) {
        // Stories collected while "events as news" was off have no opening line: they stay boxes, or the studio would
        // begin each with an empty page.
        const bool announced =
            std::ranges::none_of(session.pending_news, [](const ui::NewsStory& s) { return s.intro.empty(); });
        if (session.options.event_news && announced) {
            std::vector<ui::NewsStory> stories = session.pending_news;  // a save keeps them with the names of the data
            for (ui::NewsStory& told : stories) {
                told.text = shown_text(session, told.text, false);
            }
            auto studio = ui::load_news_art(*session.assets, std::move(stories));
            if (studio) {
                OPENMOO2_LOG_DEBUG("app", "news studio with {} stories", session.pending_news.size());
                session.pending_news.clear();
                // The map fades out, the studio shows at once; its end fades out and the map in.
                auto news = std::make_unique<ui::NewsScreen>(std::move(*studio), session.options.animations);
                news->set_own_pictures(own_pictures(session, OwnPicture::news));
                news->set_original_clicks(session.program_is_classic());
                return ui::Transition::push(std::move(news)).fading(true, false);
            }
            OPENMOO2_LOG_WARN("app", "{}", studio.error());  // the stories are still told, in boxes
        }
        std::string story = shown_text(session, session.pending_news.front().text, false);
        session.pending_news.erase(session.pending_news.begin());
        auto box = ui::load_notice_box_art(*session.assets);
        auto fonts = session.assets->fonts();
        if (box && fonts) {
            auto shown = std::make_unique<ui::TitledBoxScreen>(
                *box, *fonts, message_text(session, "JIMTEXT.LBX", kTextNewsTitle), std::move(story),
                ui::kNoticeTextBaseMap, ui::BoxPlace::map);
            shown->set_cut_names(session.program_is_remake());
            return ui::Transition::push(std::move(shown));
        }
        OPENMOO2_LOG_WARN("app", "news: {}", !box ? box.error() : fonts.error());
        session.pending_news.clear();
        return ui::Transition::stay();
    }
    if (session.pending_reports.empty() || !session.assets) {
        return ui::Transition::stay();
    }
    // It may have waited in a save, so it has the names of the data.
    std::string text = with_own_names(session, session.pending_reports.front(), false);
    session.pending_reports.erase(session.pending_reports.begin());
    OPENMOO2_LOG_INFO("app", "report box of the program shown ({} characters)", text.size());
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        OPENMOO2_LOG_WARN("app", "turn report: {}", !art ? art.error() : fonts.error());
        session.pending_reports.clear();
        return ui::Transition::stay();
    }
    return ui::Transition::push(
        std::make_unique<ui::NoticeBoxScreen>(*art, *fonts, std::move(text), ui::kNoticeTextBaseMap));
}

}  // namespace openmoo2::app
