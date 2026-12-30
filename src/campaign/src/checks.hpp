// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Checks shared by the readers of a campaign's files (not part of the public interface).
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/fault_words.hpp"

namespace openmoo2::campaign {

// What a sentence is about, in both languages and as its subject: "the condition ..."; only for the time of a call.
struct What {
    std::string_view en, de;
    constexpr What(std::string_view english, std::string_view german) noexcept : en(english), de(german) {}
    What(const Said& said) noexcept : en(said.en), de(said.de) {}  // NOLINT(google-explicit-constructor)
};

// The name somebody meant who misspelt it by a letter or two; empty = none is near.
[[nodiscard]] std::string_view nearest(std::string_view wrong, std::span<const std::string_view> names);
// How many names nearest() has compared letter by letter on this thread, for the test that a stranger's file cannot
// make it a long work.
[[nodiscard]] std::size_t names_compared() noexcept;
// For the same kind of test: how many names check_texts() has gathered for scenes, how often it asked whether a station
// knows a name, and how many links the checks of the start have worked out, on this thread.
[[nodiscard]] std::size_t scene_names_gathered() noexcept;
[[nodiscard]] std::size_t names_looked_up() noexcept;
[[nodiscard]] std::size_t links_worked_out() noexcept;

// Whether one more problem of this kind is told: warnings and mistakes have a limit each, so that a file with many
// warnings (a newer format, a language without its texts) never hides a mistake.
[[nodiscard]] bool room_for(const std::vector<Problem>& problems, bool warning) noexcept;

[[nodiscard]] bool is_text_key(std::string_view s) noexcept;
[[nodiscard]] bool is_language(std::string_view s) noexcept;

// The script without its comments and the words between quotation marks, line for line.
[[nodiscard]] std::string lua_code(std::string_view script);
// The words between quotation marks in a script, each once: what it may name as a result, a goal or a text.
[[nodiscard]] std::set<std::string, std::less<>> script_strings(std::string_view script);
// Warnings about goals that cannot be reached in time and, with a script, about maps and ways that nothing but a
// script could save (check_campaign() cannot know what the script says). `script` = its text, null = not there.
void check_ends(const Campaign& campaign, const std::string* script, std::string_view file,
                std::vector<Problem>& problems);

// The text keys of one station without its scenes, and those of one scene, each once.
[[nodiscard]] std::vector<TextUse> station_texts(const Station& station);
[[nodiscard]] std::vector<TextUse> scene_texts(const Scene& scene);

// What needs the whole file: ids that exist once, names that lead somewhere, links without a circle.
void check_campaign(const Campaign& campaign, std::string_view file, std::vector<Problem>& problems, FilesFrom from);
// What the player may choose at the start: every choice gives a galaxy, and every race has a way to an ending
// (start_checks.cpp). Only for a campaign in which check_campaign() found no mistake.
void check_start(const Campaign& campaign, std::string_view file, std::vector<Problem>& problems, FilesFrom from);

}  // namespace openmoo2::campaign
