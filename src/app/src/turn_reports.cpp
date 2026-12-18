// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/turn_reports.hpp"

#include <array>
#include <format>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/message_box.hpp"

namespace openmoo2::app {

namespace {

// JIMTEXT2 messages " the " and "your" (entry = 6 x number + language).
constexpr std::size_t kTextThe = 0x3D, kTextYour = 0x3E;

// Event kinds by what their target field names (docs/re/turn-reports.md section 2).
constexpr bool target_is_colony(int k) {
    return k == 1 || k == 2 || k == 7 || k == 16 || k == 17;
}
constexpr bool target_is_star(int k) {
    return k == 10 || k == 11 || k == 12 || k == 14 || k == 15 || (k >= 19 && k <= 25);
}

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

std::string planet_name(const Session& s, int planet) {
    if (!s.save || planet < 0 || static_cast<std::size_t>(planet) >= s.save->planets.size()) {
        return {};
    }
    const save::Planet& p = s.save->planets[static_cast<std::size_t>(planet)];
    if (p.star >= s.save->stars.size()) {
        return {};
    }
    const save::Star& star = s.save->stars[p.star];
    std::size_t place = 0;
    for (const std::uint16_t number : star.orbit) {
        place += number != 0xFFFFU ? 1 : 0;
        if (number == planet) {
            break;
        }
    }
    return std::format("{} {}", star.name, save::roman_planet_number(place));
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

std::string expand_story(std::string_view text, const StoryValues& v) {
    std::string out;
    // The word " the " keeps only its trailing space: the story's own space comes before the code.
    std::string third = v.third_word;
    third.erase(0, third.find_first_not_of(' '));
    const auto plural = [](int n) { return n == 1 ? "" : "s"; };
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x80 || c > 0x92) {
            out.push_back(ch);
            continue;
        }
        switch (c) {
            case 0x80:
                out += v.colony;
                break;
            case 0x81:
                out += std::to_string(v.count1);
                break;
            case 0x82:
                out += std::to_string(v.count2);
                break;
            case 0x83:
                out += plural(v.count1);
                break;
            case 0x84:
                out += plural(v.count2);
                break;
            case 0x85:
                out += v.subject_race;
                break;
            case 0x8B:
                out += v.star;
                break;
            case 0x8F:
                out += v.subject_is_viewer ? "" : (out.empty() ? capitalised(third) : third);
                break;
            case 0x90:
                out += v.subject_is_viewer ? v.viewer_word : v.subject_race;
                break;
            case 0x91:
                out += v.second_is_viewer ? "" : (out.empty() ? capitalised(third) : third);
                break;
            case 0x92:
                out += v.second_is_viewer ? v.viewer_word : v.second_race;
                break;
            default:
                break;  // other codes: not filled yet (docs/re/turn-reports.md)
        }
    }
    return out;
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
    for (const sim::NewsItem& it : sim::collect_news(state.events, state.rng)) {
        std::string story = message_entry(files, archive, static_cast<std::size_t>(it.story_entry));
        if (story.empty()) {
            continue;
        }
        StoryValues v = values;
        v.subject_is_viewer = it.subject == viewer;
        v.subject_race = race_of(session, it.subject);
        const int other = (it.kind == 4 || it.kind == 5 || it.kind == 34) ? it.target : -1;
        v.second_is_viewer = other == viewer;
        v.second_race = race_of(session, other);
        v.count1 = (it.kind == 6 || it.kind == 15) ? it.target : it.a;
        v.count2 = it.b;
        if (target_is_colony(it.kind) && it.target >= 0 && it.target < state.colonies.count()) {
            v.colony = planet_name(session, state.colonies.i16(it.target, 2));
        }
        if (target_is_star(it.kind)) {
            v.star = star_name(session, it.target);
        }
        session.pending_reports.push_back(expand_story(story, v));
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
        if (!sim::message_opens_summary(m, viewer, false)) {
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
                        names.push_back(planet_name(session, a.value));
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
