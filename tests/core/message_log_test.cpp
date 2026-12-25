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
