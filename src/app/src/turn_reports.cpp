// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/turn_reports.hpp"

#include <array>
#include <format>

#include "battle_questions.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/planet_words.hpp"

namespace openmoo2::app {

namespace {

// JIMTEXT2 messages " the " and "your" (entry = 6 x number + language).
constexpr std::size_t kTextThe = 0x3D, kTextYour = 0x3E;
constexpr int kResearchFieldCount = 83, kApplicationCount = 212;

std::string event_archive(unsigned language) {
    constexpr std::array<char, 6> letters{'E', 'G', 'F', 'S', 'I', 'E'};
    return std::format("EVENTMS{}.LBX", letters[language < letters.size() ? language : 0]);
}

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

std::string race_of(const Session& s, int empire) {
    return s.save && empire >= 0 && static_cast<std::size_t>(empire) < s.save->players.size()
               ? s.save->players[static_cast<std::size_t>(empire)].race
               : std::string{};
}

std::string star_name(const Session& s, int star) {
    return s.save && star >= 0 && static_cast<std::size_t>(star) < s.save->stars.size()
               ? s.save->stars[static_cast<std::size_t>(star)].name
               : std::string{};
}

std::string leader_name(const sim::TurnState& st, int record) {
    if (record < 0 || record >= st.leaders.count()) {
        return {};
    }
    std::string name;
    for (int i = 0; i < 15 && st.leaders.u8(record, i) != 0; ++i) {
        name.push_back(static_cast<char>(st.leaders.u8(record, i)));
    }
    return name;
}

std::string capitalised(std::string text) {
    if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') {
        text[0] = static_cast<char>(text[0] - 'a' + 'A');
    }
    return text;
}

}  // namespace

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

void collect_turn_reports(Session& session, sim::TurnState& state) {
    session.pending_reports.clear();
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
    for (const sim::NewsItem& it : sim::collect_news(state.events, state.planets, state.rng)) {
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
            return r >= 0 && r < state.leaders.count() ? std::optional<std::string>{leader_name(state, r)}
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
        session.pending_reports.push_back(done.text);
    }
    if (!session.options.turn_summary) {
        return;  // switched off in the GAME menu
    }
    // The messages of the turn summary for the viewer, in the order the turn made them.
    auto r_strings = session.assets->r_strings();
    if (!r_strings) {
        OPENMOO2_LOG_WARN("app", "turn summary: {}", r_strings.error());
        return;
    }
    for (const sim::TurnEffect& e : state.effects) {
        if (e.source != "message" || e.v.size() != 9 || e.v[0] != viewer) {
            continue;
        }
        sim::Message m;
        m.kind = static_cast<int>(e.v[1]);
        m.priority = static_cast<int>(e.v[2]);
        for (std::size_t i = 0; i < 6; ++i) {
            m.f[i] = static_cast<int>(e.v[3 + i]);
        }
        if (!sim::message_opens_summary(m, viewer, session.options.serious_reports)) {
            continue;
        }
        std::string text;
        for (const sim::MessageLine& line : sim::message_lines(m, viewer)) {
            const auto format = (*r_strings)->at(static_cast<std::size_t>(line.r_string));
            if (!format) {
                continue;
            }
            std::vector<std::string> names;  // keeps the argument text alive
            names.reserve(line.args.size());
            for (const sim::MessageArg& a : line.args) {
                switch (a.kind) {
                    case sim::ArgKind::number:
                        names.emplace_back();
                        break;
                    case sim::ArgKind::planet:
                        names.push_back(planet_name(session, state, a.value));
                        break;
                    case sim::ArgKind::race_of_empire:
                        names.push_back(race_of(session, a.value));
                        break;
                    case sim::ArgKind::ship:
                        names.push_back(session.save && static_cast<std::size_t>(a.value) < session.save->ships.size()
                                            ? session.save->ships[static_cast<std::size_t>(a.value)].name
                                            : std::string{});
                        break;
                    case sim::ArgKind::ship_owner_race:
                        names.push_back(
                            session.save && static_cast<std::size_t>(a.value) < session.save->ships.size()
                                ? race_of(session, session.save->ships[static_cast<std::size_t>(a.value)].owner)
                                : std::string{});
                        break;
                    case sim::ArgKind::star:
                        names.push_back(star_name(session, a.value));
                        break;
                    case sim::ArgKind::leader:
                        names.push_back(leader_name(state, a.value));
                        break;
                }
            }
            std::vector<FormatArg> args;
            for (std::size_t i = 0; i < line.args.size(); ++i) {
                if (line.args[i].kind == sim::ArgKind::number) {
                    args.emplace_back(static_cast<std::int32_t>(line.args[i].value));
                } else {
                    args.emplace_back(std::string_view{names[i]});
                }
            }
            const std::string part = format_game_text(std::string{*format}, args);
            text += (line.append && !text.empty() ? " " : "") + part;
        }
        if (!text.empty()) {
            session.pending_reports.push_back(std::move(text));
        }
    }
}

ui::Transition next_turn_report(Session& session) {
    if (session.pending_reports.empty() || !session.assets) {
        return ui::Transition::stay();
    }
    std::string text = std::move(session.pending_reports.front());
    session.pending_reports.erase(session.pending_reports.begin());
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
