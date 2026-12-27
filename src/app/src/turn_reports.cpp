// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The news, warnings and summary of a turn (turn_reports.hpp): collected right after the turn, then shown one box
// after the other; also the texts of event stories.
#include "openmoo2/app/turn_reports.hpp"

#include <algorithm>
#include <array>
#include <ctime>
#include <format>
#include <span>
#include <vector>

#include "battle_questions.hpp"
#include "event_films.hpp"
#include "game_inputs.hpp"
#include "job_memory.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/data_files.hpp"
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

namespace openmoo2::app {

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
    std::tm local{};
#ifdef _WIN32
    const bool ok = localtime_s(&local, &now) == 0;
#else
    const bool ok = localtime_r(&now, &local) != nullptr;
#endif
    return ok && local.tm_mon == 3 && local.tm_mday == 1;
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

// Right after a turn: invader notice and news stories with their draws from the turn's generator.
void collect_turn_reports(Session& session, sim::TurnState& state, std::span<const sim::EmpireEnd> ended) {
    session.pending_reports.clear();
    session.pending_news.clear();
    session.news_events.clear();
    session.pending_invaders =
        sim::invader_notice(sim::layout_of(state.players), state.ships, state.num_ships, state.stars, state.stardate,
                            state.invaders.last_attack, session.viewer, state.rng);
    OPENMOO2_LOG_DEBUG("app", "collect_turn_reports: player {}, invader notice={}", session.viewer,
                       session.pending_invaders.has_value());
    if (!session.files || !session.assets || !session.save) {
        return;
    }
    content::DataFiles& files = *session.files;
    const int viewer = session.viewer;
    // The news first (the probe's second step), with the draws the original makes when its screens open.
    const std::string archive = event_archive(session.assets->language());
    StoryValues values;
    values.viewer_word = message_text(session, "JIMTEXT2.LBX", kTextYour);
    values.third_word = message_text(session, "JIMTEXT2.LBX", kTextThe);
    values.english = session.assets->language() == 0;
    auto tech_names = session.assets->tech_names();
    auto e_strings = session.assets->e_strings();
    // The opening lines are drawn at random. In the original and in Classic only when the news are shown; that switch
    // is the player's own, so in the Remake it only shows or hides them and the game stays the same (#939).
    const bool broadcast = session.options.event_news;
    const bool drawn = broadcast || (session.game_is_remake() && !session.news_drawn_as_shown);
    const bool every_end = rule_option_on(session, "fix.events.monster_end_told");
    std::vector<sim::NewsItem> items = sim::collect_news(state.events, state.planets, state.rng, drawn, every_end);
    if (session.program_is_remake()) {  // tells more, draws nothing
        sim::add_empire_ends(items, ended, drawn);
    }
    for (const sim::NewsItem& it : items) {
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
        names.race = [&](int e) -> std::optional<std::string> {
            if (!session.save || e < 0 || static_cast<std::size_t>(e) >= session.save->players.size()) {
                return std::nullopt;
            }
            return session.save->players[static_cast<std::size_t>(e)].race;
        };
        names.leader_of_empire = [&](int e) -> std::optional<std::string> {
            if (!session.save || e < 0 || static_cast<std::size_t>(e) >= session.save->players.size()) {
                return std::nullopt;
            }
            return session.save->players[static_cast<std::size_t>(e)].leader;
        };
        names.colony = [&](int c) -> std::optional<std::string> {
            return c >= 0 && c < state.colonies.count()
                       ? std::optional<std::string>{planet_name(session, state, state.colonies.i16(c, 2))}
                       : std::nullopt;
        };
        names.star = [&](int st) -> std::optional<std::string> {
            if (!session.save || st < 0 || static_cast<std::size_t>(st) >= session.save->stars.size()) {
                return std::nullopt;
            }
            return star_name(session, st);
        };
        names.leader_record = [&](int r) -> std::optional<std::string> {
            return r >= 0 && r < state.leaders.count() ? std::optional<std::string>{leader_name(state.leaders, r)}
                                                       : std::nullopt;
        };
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
        const StoryValues v = story_values(it.args, viewer, names, values);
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
        if (const auto rules = play_rules(session); it.kind == sim::kRankingNews && rules) {
            std::vector<std::string> ranked;
            for (const int empire : sim::news_ranking(state, rules->economy, it.a)) {
                ranked.push_back(names.race(empire).value_or(std::string{}));
                logged += std::format("{}{}. {}", ranked.size() == 1 ? " " : ", ", ranked.size(), ranked.back());
            }
            shown = ui::with_ranking(done.text, ranked);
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
    OPENMOO2_LOG_DEBUG("app", "collect_turn_reports: {} news stories", session.pending_news.size());
}

namespace {

// The block of an empire in the windows that wait for whoever has not sat down; a new one when there is none.
WaitingWindows& waiting_block(Session& session, std::uint16_t empire) {
    const auto own = std::ranges::find(session.loaded_windows, empire, &WaitingWindows::empire);
    return own != session.loaded_windows.end() ? *own : session.loaded_windows.emplace_back(WaitingWindows{empire});
}

// The words of such a box in one language: between the planet's name and the other empire's race, and behind it.
struct LossWords {
    std::string_view between{};
    std::string_view after{};
};

// A box for every human who lost a planet by an effect of this source (planet, former owner, the other empire).
void tell_lost_planets(Session& session, const sim::TurnState& state, std::string_view source, const LossWords& english,
                       const LossWords& german) {
    if (session.program_is_classic() || !session.save) {
        return;
    }
    constexpr int kEliminated = 0x24, kControl = 0x28, kHuman = 100;
    for (const sim::TurnEffect& e : state.effects) {
        if (e.source != source || e.v.size() != 3) {
            continue;
        }
        const int planet = static_cast<int>(e.v[0]), before = static_cast<int>(e.v[1]),
                  other = static_cast<int>(e.v[2]);
        if (before < 0 || before >= state.num_players || other < 0 || other >= state.num_players ||
            state.players.u8(before, kControl) != kHuman || state.players.u8(before, kEliminated) != 0) {
            continue;
        }
        const LossWords& words = session.language == Language::german ? german : english;
        // The names are in the letters of the game's fonts already.
        const std::string text =
            planet_name(session, state, planet) + render::utf8_to_font_text(words.between) +
            shown_text(session, session.save->players[static_cast<std::size_t>(other)].race, false) +
            render::utf8_to_font_text(words.after);
        OPENMOO2_LOG_DEBUG("app", "empire {} is told that empire {} took planet {} from it ({})", before, other, planet,
                           source);
        if (!hotseat_game(session)) {
            session.pending_reports.push_back(text);
            continue;
        }
        waiting_block(session, static_cast<std::uint16_t>(before)).reports.push_back(text);
    }
}

}  // namespace

void keep_empire_ends(Session& session, const save::SaveFile& next, const sim::TurnState& state) {
    const std::vector<sim::EmpireEnd> ended = sim::empires_ended(state);
    if (session.game_is_classic() || ended.empty()) {
        return;
    }
    for (const save::Seat& seat : save::living_seats(next)) {
        waiting_block(session, seat.empire).ended = ended;
    }
    OPENMOO2_LOG_DEBUG("app", "{} empires left the game: kept for whoever sits down", ended.size());
}

void tell_mind_control(Session& session, const sim::TurnState& state) {
    tell_lost_planets(
        session, state, sim::kMindTaken,
        {.between = " is lost: the colony was taken over by mind control (", .after = ")."},
        {.between = " ist verloren: Die Kolonie wurde durch Gedankenkontrolle übernommen (", .after = ")."});
}

void tell_destroyed_planets(Session& session, const sim::TurnState& state) {
    tell_lost_planets(session, state, sim::kPlanetDestroyed,
                      {.between = " is destroyed: the weapon of a computer player (",
                       .after = ") broke up the whole planet. Only an asteroid field is left."},
                      {.between = " ist zerstört: Die Waffe eines Computergegners (",
                       .after = ") hat den ganzen Planeten zerbrochen. Nur ein Asteroidenfeld ist übrig."});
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

// Colonists on their way, one row for every planet and turn of arrival.
std::vector<ui::SummaryRow> settler_rows(Session& session, const sim::TurnState& state) {
    std::vector<ui::SummaryRow> out;
    if (!session.comforts.settlers || !session.assets) {
        return out;
    }
    const char separator = ui::stardate_separator(session.assets->language());  // as the map writes the date
    for (const sim::SettlerGroup& group : sim::settlers_under_way(state, session.viewer)) {
        out.push_back(
            {.text = ui::settler_row(printed_planet_name(session, group.star, group.planet), group.count, group.turns,
                                     state.stardate, separator, group.colony >= 0, session.language),
             .colony = group.colony});
    }
    OPENMOO2_LOG_DEBUG("app", "settler_rows: {} rows about colonists under way", out.size());
    return out;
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
    // One translation names the spy's side before the ruler.
    const bool spy_word_first = session.assets->language() == 4;
    std::vector<sim::SummaryMessage> messages;
    for (const sim::MessageRecord& record : save::queued_messages(*session.save, session.viewer)) {
        messages.push_back(sim::summary_message(*state, session.viewer, record, spy_word_first));
        OPENMOO2_LOG_INFO("app", "turn summary tells empire {}: {}", session.viewer,
                          sim::message_words(sim::message_from_bytes(record)));
    }
    auto texts = ui::summary_texts(*session.assets, messages);
    if (!texts) {
        tell_lost_window(session, "turn summary", texts.error());
        return ui::Transition::stay();
    }
    std::vector<std::string> rows;
    std::vector<int> colonies;  // per row: the viewer's colony it is about, or -1
    for (std::size_t i = 0; i < messages.size(); ++i) {
        if (!(*texts)[i].empty()) {
            rows.push_back(std::move((*texts)[i]));
            colonies.push_back(messages[i].colony);
        }
    }
    for (ui::SummaryRow& row : settler_rows(session, *state)) {
        rows.push_back(std::move(row.text));
        colonies.push_back(row.colony);
    }
    session.undo.observe(session);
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
    OPENMOO2_LOG_INFO("app", "turn summary: {} records", rows.size());
    return ui::Transition::push(std::make_unique<ui::TurnSummaryScreen>(
        *art, std::move(rows), [&session, colonies = std::move(colonies)](std::size_t row) -> ui::Transition {
            if (row >= colonies.size() || colonies[row] < 0) {
                return ui::Transition::stay();
            }
            OPENMOO2_LOG_DEBUG("app", "turn summary: colony {} opened", colonies[row]);
            auto screen = open_colony_screen(session, static_cast<std::uint16_t>(colonies[row]));
            if (!screen) {
                OPENMOO2_LOG_WARN("app", "{}", screen.error());
                return ui::Transition::stay();
            }
            return ui::Transition::push(std::move(*screen));
        }));
}

// The next box of the turn: the news studio (or one box per story), then the program's own reports.
ui::Transition next_turn_report(Session& session) {
    if (!session.pending_news.empty() && session.assets) {
        if (session.options.event_news) {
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
    std::string text = std::move(session.pending_reports.front());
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
