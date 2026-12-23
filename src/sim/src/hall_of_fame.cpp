// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The hall of fame file: ten entries, read, written and inserted as the original does.
#include "openmoo2/sim/hall_of_fame.hpp"

#include <algorithm>
#include <format>
#include <numeric>

#include "openmoo2/core/log.hpp"

namespace openmoo2::sim {
namespace {

// Byte offsets of the file's arrays.
constexpr std::size_t kNamesAt = 2;
constexpr std::size_t kScoresAt = kNamesAt + kHallEntries * kHallNameBytes;  // 202
constexpr std::size_t kRacesAt = kScoresAt + kHallEntries * 2;               // 222
constexpr std::size_t kDifficultyAt = kRacesAt + kHallEntries * 2;           // 242
constexpr std::size_t kRaceNamesAt = kDifficultyAt + kHallEntries;           // 252
static_assert(kRaceNamesAt + kHallEntries * kHallNameBytes == kHallFileBytes);

// Little-endian words and fixed name fields.
std::int16_t word(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8)));
}

void put_word(std::vector<std::uint8_t>& out, std::size_t at, std::int16_t v) {
    out[at] = static_cast<std::uint8_t>(static_cast<std::uint16_t>(v) & 0xFF);
    out[at + 1] = static_cast<std::uint8_t>(static_cast<std::uint16_t>(v) >> 8);
}

std::string name_at(std::span<const std::uint8_t> b, std::size_t at) {
    std::string s;
    for (std::size_t i = 0; i < kHallNameBytes - 1 && b[at + i] != 0; ++i) {
        s.push_back(static_cast<char>(b[at + i]));
    }
    return s;
}

void put_name(std::vector<std::uint8_t>& out, std::size_t at, const std::string& s) {
    for (std::size_t i = 0; i < kHallNameBytes - 1 && i < s.size(); ++i) {
        out[at + i] = static_cast<std::uint8_t>(s[i]);
    }
}

}  // namespace

// Reads the file; a wrong size or marker is an error.
Expected<HallOfFame, std::string> HallOfFame::parse(std::span<const std::uint8_t> file) {
    if (file.size() != kHallFileBytes) {
        return Unexpected<std::string>{
            std::format("hall of fame file: {} bytes, expected {}", file.size(), kHallFileBytes)};
    }
    if (word(file, 0) != kHallMarker) {
        return Unexpected<std::string>{std::format("hall of fame file: first word is {}, expected {}", word(file, 0),
                                                   static_cast<int>(kHallMarker))};
    }
    HallOfFame h;
    for (std::size_t i = 0; i < kHallEntries; ++i) {
        HallEntry& e = h.entries[i];
        e.leader = name_at(file, kNamesAt + i * kHallNameBytes);
        e.score = word(file, kScoresAt + i * 2);
        e.race = word(file, kRacesAt + i * 2);
        e.difficulty = file[kDifficultyAt + i];
        e.race_name = name_at(file, kRaceNamesAt + i * kHallNameBytes);
    }
    h.normalise();
    OPENMOO2_LOG_TRACE("sim", "hall of fame: read, best score {}", h.best_score());
    return h;
}

// Writes the file.
std::vector<std::uint8_t> HallOfFame::serialize() const {
    std::vector<std::uint8_t> out(kHallFileBytes, 0);
    put_word(out, 0, kHallMarker);
    for (std::size_t i = 0; i < kHallEntries; ++i) {
        const HallEntry& e = entries[i];
        put_name(out, kNamesAt + i * kHallNameBytes, e.leader);
        put_word(out, kScoresAt + i * 2, e.score);
        put_word(out, kRacesAt + i * 2, e.race);
        out[kDifficultyAt + i] = e.difficulty;
        put_name(out, kRaceNamesAt + i * kHallNameBytes, e.race_name);
    }
    return out;
}

// The entries stay in ascending order of score.
void HallOfFame::normalise() {
    std::stable_sort(entries.begin(), entries.end(),
                     [](const HallEntry& a, const HallEntry& b) { return a.score < b.score; });
}

std::int16_t HallOfFame::best_score() const {
    std::int16_t best = entries[0].score;
    for (const HallEntry& e : entries) {
        best = std::max(best, e.score);
    }
    return best;
}

// Puts a score in its place, dropping the lowest; a cheated game gets only the message.
HallOfFame::Outcome HallOfFame::insert(const HallEntry& entry, bool cheated) {
    Outcome out;
    // The last entry in ascending order whose score is at most the new one.
    int place = -1;
    for (std::size_t i = 0; i < kHallEntries; ++i) {
        if (entries[i].score <= entry.score) {
            place = static_cast<int>(i);
        }
    }
    if (place < 0) {
        return out;
    }
    if (cheated) {
        out.message = HallMessage::cheated;
        return out;
    }
    out.message = entry.score < best_score() ? HallMessage::good : HallMessage::best;
    for (int i = 0; i < place; ++i) {
        entries[static_cast<std::size_t>(i)] = entries[static_cast<std::size_t>(i) + 1];
    }
    entries[static_cast<std::size_t>(place)] = entry;
    out.inserted = true;
    out.place = static_cast<std::size_t>(place);
    OPENMOO2_LOG_DEBUG("sim", "hall of fame: score {} entered at place {}", entry.score, place);
    return out;
}

}  // namespace openmoo2::sim
