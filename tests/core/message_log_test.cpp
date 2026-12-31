// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The message log (#293): lines of the save, the limit, the filter, damaged lines.
#include "openmoo2/core/message_log.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/core/comfort_settings.hpp"

using namespace openmoo2;

namespace {
// A made-up turn event.
TurnEvent event(EventKind kind, int turn, std::string text, EventPlace place = EventPlace::none, int number = 0) {
    return {kind, turn, place, number, std::move(text)};
}
}  // namespace

TEST_CASE("message log: an event survives its line", "[core][log]") {
    const TurnEvent e = event(EventKind::fleet, 12, "Ships arrive at a star", EventPlace::star, 7);
    CHECK(event_to_line(e) == "12 fleet star 7 Ships arrive at a star");
    CHECK(event_from_line(event_to_line(e)) == e);
    for (std::size_t k = 0; k < kEventKindCount; ++k) {
        const TurnEvent each = event(static_cast<EventKind>(k), 1, "x");
        CHECK(event_from_line(event_to_line(each)) == each);
        CHECK(event_kind_from_key(event_kind_key(each.kind)) == each.kind);
    }
}

TEST_CASE("message log: only the lines between computers carry a report number", "[core][log]") {
    MessageLog log;
    log.add({.kind = EventKind::colony,
             .turn = 1,
             .place = EventPlace::colony,
             .number = 5,
             .text = "a",
             .anchor = 57,
             .report = 4294967297ULL});
    CHECK(log.to_lines() == std::vector<std::string>{"1 colony colony 5 a", "at 57"});
    CHECK(MessageLog::from_lines(log.to_lines(true), 500, nullptr, true) == log);
    const auto disk = MessageLog::from_lines(log.to_lines(true), 500);
    REQUIRE(disk.size() == 1);
    CHECK(disk.events().front().report == 0);
    auto lines = log.to_lines(true);
    lines.insert(lines.begin(), "report 1");
    lines.push_back("report 3x");
    std::size_t skipped = 0;
    CHECK(MessageLog::from_lines(lines, 500, &skipped, true) == log);
    CHECK(skipped == 2);
}

TEST_CASE("message log: a text with a line break or control character stays on its line", "[core][log]") {
    const TurnEvent e = event(EventKind::event, 3, "two\nlines\tand\rmore");
    const std::string line = event_to_line(e);
    CHECK(line.find('\n') == std::string::npos);
    CHECK(event_from_line(line)->text == "two lines and more");
}

TEST_CASE("message log: a long text is cut on a character border", "[core][log]") {
    std::string text(kEventTextMax - 1, 'a');
    text += "\xC3\xA4\xC3\xA4";  // two umlauts, the first starts one byte before the limit
    const std::string line = event_to_line(event(EventKind::event, 1, text));
    const auto back = event_from_line(line);
    REQUIRE(back);
    CHECK(back->text.size() == kEventTextMax - 1);
    CHECK(back->text.find('\xC3') == std::string::npos);
}

TEST_CASE("message log: the oldest messages go when the limit is reached", "[core][log]") {
    MessageLog log(kLogLimitMin);
    for (int turn = 1; turn <= static_cast<int>(kLogLimitMin) + 10; ++turn) {
        log.add(event(EventKind::colony, turn, "a"));
    }
    CHECK(log.size() == kLogLimitMin);
    CHECK(log.events().front().turn == 11);
    CHECK(log.events().back().turn == static_cast<int>(kLogLimitMin) + 10);
    log.set_limit(1);  // never below the smallest limit
    CHECK(log.size() == kLogLimitMin);
    CHECK(MessageLog(1'000'000).limit() == kLogLimitMax);
}

TEST_CASE("message log: newest first and by kind", "[core][log]") {
    MessageLog log;
    log.add(event(EventKind::colony, 1, "c1"));
    log.add(event(EventKind::spy, 1, "s1"));
    log.add(event(EventKind::colony, 2, "c2"));
    const auto all = log.newest_first();
    REQUIRE(all.size() == 3);
    CHECK(all.front().text == "c2");
    CHECK(all.back().text == "c1");
    const auto spies = log.newest_first(static_cast<std::uint8_t>(1U << static_cast<unsigned>(EventKind::spy)));
    REQUIRE(spies.size() == 1);
    CHECK(spies.front().text == "s1");
    CHECK(log.newest_first(0).empty());
}

TEST_CASE("message log: lines that are not messages are skipped", "[core][log]") {
    const std::vector<std::string> lines{"1 colony none 0 fine",         "",
                                         "x colony none 0 bad turn",     "2 nokind none 0 bad kind",
                                         "3 colony nowhere 0 bad place", "4 colony star",
                                         "5 spy none 0 also fine"};
    std::size_t skipped = 0;
    const MessageLog log = MessageLog::from_lines(lines, 500, &skipped);
    CHECK(skipped == 5);
    REQUIRE(log.size() == 2);
    CHECK(log.events()[1].text == "also fine");
    CHECK(MessageLog::from_lines(log.to_lines(), 500) == log);
}

TEST_CASE("message log: the planet and the star stay in a line of their own (#1144)", "[core][log]") {
    MessageLog log;
    log.add(
        {.kind = EventKind::colony, .turn = 1, .place = EventPlace::colony, .number = 5, .text = "a", .anchor = 57});
    log.add({.kind = EventKind::fleet,
             .turn = 2,
             .place = EventPlace::fleet,
             .number = 9,
             .text = "b",
             .anchor = 7,
             .owner = 1});
    log.add(event(EventKind::colony, 3, "of a save of before", EventPlace::colony, 4));
    const std::vector<std::string> lines = log.to_lines();
    CHECK(lines == std::vector<std::string>{"1 colony colony 5 a", "at 57", "2 fleet fleet 9 b", "at 7 1",
                                            "3 colony colony 4 of a save of before"});
    std::size_t skipped = 0;
    CHECK(MessageLog::from_lines(lines, 500, &skipped) == log);
    CHECK(skipped == 0);
    // A program of before knows no such line and skips it: the messages alone are what it had.
    CHECK_FALSE(event_from_line("at 57"));

    // A line that belongs to no message, or does not fit to it, changes nothing.
    const std::vector<std::string> odd{"at 3",
                                       "1 colony colony 5 a",
                                       "at x",
                                       "at 4",
                                       "2 event star 6 b",
                                       "at 5",
                                       "3 fleet fleet 9 c",
                                       "at 7",
                                       "4 colony colony 5 d",
                                       "at 1 2",
                                       "no line",
                                       "at 8"};
    const MessageLog read = MessageLog::from_lines(odd, 500, &skipped);
    REQUIRE(read.size() == 4);
    CHECK(skipped == 8);
    for (const TurnEvent& e : read.events()) {
        INFO(e.text);
        CHECK(e.anchor == -1);
        CHECK(e.owner == -1);
    }
}

TEST_CASE("message log: the names somebody gave stay in a line of their own (#2503)", "[core][log]") {
    MessageLog log;
    log.add({.kind = EventKind::colony,
             .turn = 3,
             .place = EventPlace::colony,
             .number = 4,
             .text = "Mill II is ready.",
             .anchor = 7,
             .typed = {"Mill II", "Größe 5 a"}});
    log.add({.kind = EventKind::fleet, .turn = 3, .text = "Lamp is lost.", .typed = {"Lamp"}});
    log.add({.turn = 4, .text = "names are no message"});
    const std::vector<std::string> lines = log.to_lines();
    CHECK(lines == std::vector<std::string>{"3 colony colony 4 Mill II is ready.", "at 7",
                                            "names 7 Mill II 11 Größe 5 a", "3 fleet none 0 Lamp is lost.",
                                            "names 4 Lamp", "4 event none 0 names are no message"});
    std::size_t skipped = 9;
    CHECK(MessageLog::from_lines(lines, kLogLimitDefault, &skipped) == log);
    CHECK(skipped == 0);
    // A log of before has no such lines and reads as ever.
    const std::vector<std::string> before{"3 colony colony 4 Mill II is ready.", "at 7",
                                          "3 fleet none 0 Lamp is lost."};
    const MessageLog old = MessageLog::from_lines(before, kLogLimitDefault, &skipped);
    CHECK(skipped == 0);
    CHECK(old.to_lines() == before);
    CHECK(old.events()[0].typed.empty());
    // One that is wrong is skipped, and the message stays: a length that is not there, too long, or none.
    for (const std::string bad : {"names ", "names 4", "names 5 Lamp", "names 3 Lamp", "names 0 ", "names -1 L",
                                  "names x Lamp", "names 4 Lamp ", "names 999999999999 Lamp", "names 4 Lamp 9 x"}) {
        INFO(bad);
        const MessageLog read = MessageLog::from_lines(std::vector<std::string>{"3 fleet none 0 Lamp is lost.", bad},
                                                       kLogLimitDefault, &skipped);
        CHECK(skipped == 1);
        REQUIRE(read.size() == 1);
        CHECK(read.events()[0].typed.empty());
    }
    // Without a message before it there is nothing it could belong to.
    CHECK(MessageLog::from_lines(std::vector<std::string>{"names 4 Lamp"}, kLogLimitDefault, &skipped).empty());
    CHECK(skipped == 1);
}

TEST_CASE("message log: the settings have the switches, Classic has none of them", "[core][log][settings]") {
    const ComfortSettings d = default_comfort_settings();
    CHECK(d.comforts.message_log);
    CHECK_FALSE(d.comforts.run_turns);  // off at first (S132)
    CHECK(d.comforts.log_keep == kLogKeepDefault);
    CHECK(d.comforts.run_limit == kRunLimitDefault);
    CHECK(d.comforts.stop_arrivals);
    CHECK(d.comforts.stop_summary);
    const ComfortSettings classic = effective_comfort_settings(d, true);
    CHECK_FALSE(classic.comforts.message_log);
    CHECK_FALSE(classic.comforts.run_turns);
    CHECK_FALSE(classic.comforts.stop_events);

    const ComfortParse parsed =
        parse_comfort_settings("run_limit = 7\nlog_keep = 120\nstop_spies = false\nmessage_log = off\n");
    CHECK(parsed.warnings.empty());
    CHECK(parsed.settings.comforts.run_limit == 7);
    CHECK(parsed.settings.comforts.log_keep == 120);
    CHECK_FALSE(parsed.settings.comforts.stop_spies);
    CHECK_FALSE(parsed.settings.comforts.message_log);
    CHECK(parse_comfort_settings(format_comfort_settings(parsed.settings)).settings == parsed.settings);

    const ComfortParse bad = parse_comfort_settings("run_limit = 0\nlog_keep = 5\n");
    CHECK(bad.warnings.size() == 2);
    CHECK(bad.settings.comforts.run_limit == kRunLimitDefault);
    CHECK(bad.settings.comforts.log_keep == kLogKeepDefault);
}

TEST_CASE("message log: a long message stands whole, in parts that each fit (#1843)", "[core][log]") {
    std::string names;
    for (int i = 0; i < 90; ++i) {
        names += (i == 0 ? "Switched on: " : ", ") + std::string{"rule number "} + std::to_string(i);
    }
    MessageLog log;
    log.add(event(EventKind::event, 4, names, EventPlace::star, 3));
    REQUIRE(log.size() > 1);
    std::string read;  // as the window shows them: the newest first
    for (const TurnEvent& e : log.newest_first()) {
        CHECK(e.text.size() <= kEventTextMax);
        CHECK(e.turn == 4);
        CHECK(e.number == 3);
        CHECK((read.empty() || e.text.starts_with("... ")));
        read += read.empty() ? e.text : " " + e.text.substr(4);
    }
    CHECK(read == names);
    CHECK(MessageLog::from_lines(log.to_lines(), 500) == log);
    // A word longer than a line is cut on a character border, and nothing is lost.
    std::string word;
    while (word.size() < 2 * kEventTextMax) {
        word += "\xC3\xA4";
    }
    std::string joined;
    for (const std::string& part : message_parts(word)) {
        CHECK(part.size() <= kEventTextMax);
        joined += part.starts_with("... ") ? part.substr(4) : part;
    }
    CHECK(joined == word);
    CHECK(message_parts("short") == std::vector<std::string>{"short"});
    CHECK(message_parts(std::string(kEventTextMax, 'a')).size() == 1);
}
