// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The text form of the custom race used last.
#include "openmoo2/sim/last_race.hpp"

#include <format>
#include <sstream>

#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/custom_race.hpp"

namespace openmoo2::sim {
namespace {

constexpr std::string_view kFirstLine = "openmoo2-last-race 1";
constexpr std::size_t kLongestName = 14;  // the race sheet's field

}  // namespace

std::string to_text(const LastRace& race) {
    std::string out = std::format("{}\npicture {}\npicks", kFirstLine, race.picture);
    for (const std::int8_t p : race.picks) {
        out += std::format(" {}", static_cast<int>(p));
    }
    out += "\nname " + race.name + "\n";
    return race.letters ? out + std::format("letters {}\n", data_language_word(*race.letters).code) : out;
}

Expected<LastRace, std::string> parse_last_race(std::string_view text) {
    const auto no = [](std::string message) { return Unexpected<std::string>{std::format("last race: {}", message)}; };
    std::istringstream in{std::string{text}};
    std::array<std::string, 5> lines;  // the last one is not in every file
    for (std::string& line : lines) {
        std::getline(in, line);
        if (line.ends_with('\r')) {
            line.pop_back();
        }
    }
    if (lines[0] != kFirstLine) {
        return no(std::format("line 1 is \"{}\", not \"{}\"", lines[0], kFirstLine));
    }
    LastRace race;
    std::string word;
    int number = -1;
    std::istringstream picture{lines[1]};
    if (!(picture >> word >> number) || word != "picture" || number < 0 || number >= static_cast<int>(kRaceCount)) {
        return no(std::format("line 2 \"{}\" needs a picture 0..{}", lines[1], kRaceCount - 1));
    }
    race.picture = static_cast<std::uint8_t>(number);
    std::istringstream picks{lines[2]};
    picks >> word;
    for (std::int8_t& p : race.picks) {
        if (!(picks >> number) || word != "picks" || number < -1 || number > 6) {
            return no(std::format("line 3 needs {} picks of -1..6", kPickBytes));
        }
        p = static_cast<std::int8_t>(number);
    }
    if (CustomRace::from_picks(race.picks).to_picks() != race.picks) {
        return no("line 3 holds picks the race sheet does not have");
    }
    if (!lines[3].starts_with("name")) {
        return no("line 4 needs the name");
    }
    race.name = lines[3].size() > 5 ? lines[3].substr(5, kLongestName) : std::string{};
    for (const char c : race.name) {
        if (static_cast<unsigned char>(c) < ' ') {
            return no("line 4 holds a letter no name can have");
        }
    }
    constexpr std::string_view kLetters = "letters ";
    if (lines[4].starts_with(kLetters)) {
        race.letters = data_language_of(std::string_view{lines[4]}.substr(kLetters.size()));
    }
    return race;
}

}  // namespace openmoo2::sim
