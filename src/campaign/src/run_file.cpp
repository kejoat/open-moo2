// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The file of a run through a campaign (run_file.hpp): writer, reader, and what one way has to do with another.
#include "openmoo2/campaign/run_file.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <iterator>
#include <limits>
#include <optional>
#include <system_error>

#include "openmoo2/campaign/card.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"

namespace openmoo2::campaign {
namespace {

using Bytes = std::vector<std::uint8_t>;
using Tag = std::array<char, 4>;
constexpr Tag kMeta{'M', 'E', 'T', 'A'}, kCamp{'C', 'A', 'M', 'P'}, kFiles{'C', 'D', 'E', 'F'},
    kSums{'S', 'U', 'M', 'S'}, kCard{'c', 'a', 'r', 'd'};
constexpr std::size_t kHead = kRunMagic.size() + 4, kSectionHead = 8;
constexpr std::size_t kMostEntrances = 1000;  // a campaign has 200 stations at most; the rest is for other ways
// Bound the extra memory a short file can request: every station with as many ships as can wait.
constexpr std::size_t kMostCopied = kMostEntrances * kMostWaiting;
constexpr std::size_t kMostName = 100;  // characters of one name
constexpr int kHighestBanner = 255;

void append(Bytes& out, std::uint32_t value, int bytes) {
    for (int k = 0; k < bytes; ++k) {
        out.push_back(static_cast<std::uint8_t>(value >> (8 * k)));
    }
}
std::uint32_t number_at(std::span<const std::uint8_t> in, std::size_t at, int bytes) {
    std::uint32_t out = 0;
    for (int k = 0; k < bytes; ++k) {
        out |= std::uint32_t{in[at + static_cast<std::size_t>(k)]} << (8 * k);
    }
    return out;
}
void append_section(Bytes& out, const Tag& tag, std::span<const std::uint8_t> bytes) {
    out.insert(out.end(), tag.begin(), tag.end());
    append(out, static_cast<std::uint32_t>(bytes.size()), 4);
    out.insert(out.end(), bytes.begin(), bytes.end());
}
Bytes text_bytes(const std::string& text) {
    return {text.begin(), text.end()};
}

// A name in the characters of the game as a word of a line; "-" = none.
std::string hex_of(const std::string& name) {
    std::string out;
    for (const char c : name.substr(0, kMostName)) {
        out += std::format("{:02x}", static_cast<unsigned>(static_cast<unsigned char>(c)));
    }
    return out.empty() ? "-" : out;
}
bool from_hex(std::string_view word, std::string& out) {
    out.clear();
    if (word == "-") {
        return true;
    }
    if (word.empty() || word.size() % 2 != 0 || word.size() > 2 * kMostName) {
        return false;
    }
    for (std::size_t at = 0; at < word.size(); at += 2) {
        unsigned value = 0;
        const std::string_view digits = word.substr(at, 2);
        const auto [end, error] = std::from_chars(digits.data(), digits.data() + 2, value, 16);
        if (error != std::errc{} || end != digits.data() + 2) {
            return false;
        }
        out += static_cast<char>(static_cast<unsigned char>(value));
    }
    return true;
}
bool to_int(std::string_view word, int most, int& out) {
    const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), out);
    return !word.empty() && error == std::errc{} && end == word.data() + word.size() && out >= 0 && out <= most;
}
bool yes_or_no(std::string_view word, bool& out) {
    out = word == "yes";
    return out || word == "no";
}

std::vector<std::string_view> parts(std::string_view text, char between) {
    std::vector<std::string_view> out;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find(between), text.size());
        out.push_back(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return out;
}

constexpr std::string_view kNobodyKnows = "unknown";  // in the line `letters`, in the place of a language

using Wrong = std::optional<RunFileError>;
RunFileError bad_line(std::string_view section, std::string_view line) {
    return {.text = std::format("{}: the line \"{}\" is not valid", section, log::untrusted(line, 80))};
}

std::string stations_text(const std::vector<Entrance>& entrances) {
    std::string out;
    const Bag* previous = nullptr;
    std::size_t copied = 0;
    for (const Entrance& e : entrances) {
        out += "entrance\n";
        const auto& ships = e.run.bag.ships;
        // Survivors still waiting keep their order, even when some in between came along.
        std::size_t same = 0, prior = 0;
        while (previous && same < ships.size() && prior < previous->ships.size() && copied < kMostCopied) {
            if (ships[same] != previous->ships[prior]) {
                ++prior;
                continue;
            }
            const auto start = prior;
            do {
                ++same;
                ++prior;
                ++copied;
            } while (same < ships.size() && prior < previous->ships.size() && copied < kMostCopied &&
                     ships[same] == previous->ships[prior]);
            out += std::format("keep {} {}\n", start, prior - start);
        }
        Run delta = e.run;
        if (same) {
            delta.bag.ships.erase(delta.bag.ships.begin(), delta.bag.ships.begin() + static_cast<std::ptrdiff_t>(same));
        }
        previous = &e.run.bag;
        for (const std::string& line : run_lines(delta)) {
            out += "run " + line + "\n";
        }
        for (const NamesBehind::Empire& m : e.behind.empires) {
            out += std::format("empire {} {} {}\n", hex_of(m.ruler), hex_of(m.race), m.race_number);
        }
        for (const NamesBehind::Star& s : e.behind.stars) {
            out += std::format("star {} {}\n", s.number, hex_of(s.name));
        }
    }
    return out;
}

// One line of a station but those of its run.
bool read_name(const std::vector<std::string_view>& w, NamesBehind& out) {
    int number = 0;
    if (w.size() == 4 && w[0] == "empire" && out.empires.size() < kMostEmpiresBehind) {
        NamesBehind::Empire m;
        const bool ok = from_hex(w[1], m.ruler) && from_hex(w[2], m.race) &&
                        to_int(w[3], std::numeric_limits<std::uint8_t>::max(), number);
        m.race_number = static_cast<std::uint8_t>(number);
        out.empires.push_back(std::move(m));
        return ok;
    }
    if (w.size() == 3 && w[0] == "star" && out.stars.size() < kMostStarsBehind) {
        NamesBehind::Star s;
        const bool ok = to_int(w[1], static_cast<int>(kMostStarsBehind) - 1, number) && from_hex(w[2], s.name);
        s.number = static_cast<std::uint16_t>(number);
        out.stars.push_back(std::move(s));
        return ok;
    }
    return false;
}

Wrong read_stations(std::string_view text, std::vector<Entrance>& out) {
    std::vector<std::string> run;  // the lines of the last station
    std::vector<sim::FleetShip> kept;
    std::size_t copied = 0;
    int last = 0;
    const auto close = [&]() -> Wrong {
        if (out.empty()) {
            return std::nullopt;
        }
        auto parsed = parse_run(run);
        run.clear();
        if (!parsed) {
            return RunFileError{.text = std::format("CAMP: station {}: {}", out.size(), parsed.error())};
        }
        auto& bag = parsed->bag;
        if (bag.ships.size() + kept.size() > kMostWaiting) {
            return RunFileError{.text = "CAMP: fleet history too large"};
        }
        if (!kept.empty()) {
            for (const auto& ship : kept) {
                const int id = ship.officer;
                if (id >= 0 && (std::ranges::find(bag.leaders, id, &BagLeader::number) == bag.leaders.end() ||
                                std::ranges::find(bag.ships, id, &sim::FleetShip::officer) != bag.ships.end())) {
                    return RunFileError{.text = "CAMP: invalid officer on waiting ship"};
                }
            }
            kept.insert(kept.end(), bag.ships.begin(), bag.ships.end());
            bag.ships.swap(kept);
            kept.clear();
            last = 0;
        }
        out.back().run = std::move(*parsed);
        return std::nullopt;
    };
    constexpr std::string_view kRun = "run ";
    for (const std::string_view line : parts(text, '\n')) {
        if (line == "entrance") {
            if (Wrong fault = close()) {
                return fault;
            }
            if (out.size() == kMostEntrances) {
                return RunFileError{.text = "CAMP: too many stations"};
            }
            out.emplace_back();
        } else if (line.starts_with("keep ")) {
            if (out.size() < 2 || line.size() > 32) {
                return bad_line("CAMP", line);
            }
            const auto& prior = out[out.size() - 2].run.bag.ships;
            const auto fields = parts(line.substr(5), ' ');
            int start = 0, count = 0;
            if (fields.size() != 2 || !to_int(fields[0], static_cast<int>(prior.size()), start) || start < last ||
                !to_int(fields[1], static_cast<int>(prior.size()) - start, count) || !count ||
                copied + static_cast<std::size_t>(count) > kMostCopied) {
                return bad_line("CAMP", line);
            }
            last = start + count;
            copied += static_cast<std::size_t>(count);
            kept.insert(kept.end(), prior.begin() + start, prior.begin() + last);
        } else if (!out.empty() && line.starts_with(kRun)) {
            run.emplace_back(line.substr(kRun.size()));
        } else if (out.empty() || !read_name(parts(line, ' '), out.back().behind)) {
            return bad_line("CAMP", line);
        }
    }
    return close();
}

// The line about the letters of the names: the player's two, then those behind each station, in their order. Two words,
// because a program from before it passes over such a line. Empty when nobody knows any of them.
std::string letters_line(const RunFile& file) {
    const auto word = [](std::optional<DataLanguage> letters) {
        const bool known = letters && *letters != DataLanguage::automatic;
        return known ? data_language_word(*letters).code : kNobodyKnows;
    };
    std::string out{word(file.letters)};
    bool known = out != kNobodyKnows;
    for (const Entrance& e : file.entrances) {
        const std::string_view one = word(e.behind.letters);
        known = known || one != kNobodyKnows;
        out += std::format(",{}", one);
    }
    return known ? std::format("letters {}\n", out) : std::string{};
}

// A line that does not fit the stations says nothing, nor does a language this program does not know.
void read_letters(std::string_view text, RunFile& out) {
    const std::vector<std::string_view> words = parts(text, ',');
    if (words.size() != out.entrances.size() + 1) {
        return;
    }
    const auto letters = [](std::string_view word) {
        const auto language = data_language_of(word);
        return language == DataLanguage::automatic ? std::nullopt : language;
    };
    out.letters = letters(words.front());
    for (std::size_t n = 0; n < out.entrances.size(); ++n) {
        out.entrances[n].behind.letters = letters(words[n + 1]);
    }
}

// `letters`: what the line about them says; it is read when the stations are known.
Wrong read_player(std::string_view text, RunFile& out, std::string& letters) {
    for (const std::string_view line : parts(text, '\n')) {
        const auto w = parts(line, ' ');
        bool ok = w.size() == 2;
        if (ok && w[0] == "ruler") {
            ok = from_hex(w[1], out.ruler);
        } else if (ok && w[0] == "race") {
            ok = from_hex(w[1], out.race_name);
        } else if (ok && w[0] == "banner") {
            ok = to_int(w[1], kHighestBanner, out.banner);
        } else if (ok && w[0] == "finished") {
            ok = yes_or_no(w[1], out.finished);
        } else if (ok && w[0] == "unread") {
            ok = yes_or_no(w[1], out.result_unread);
        } else if (ok && w[0] == "played") {
            ok = yes_or_no(w[1], out.played);
        } else if (ok && w[0] == "letters") {
            letters = w[1];
        } else if (int at = 0; ok && w[0] == "current") {
            ok = to_int(w[1], static_cast<int>(kMostEntrances), at);
            out.current = static_cast<std::size_t>(at);
        }  // another word is one of a later program that changes nothing here
        if (!ok) {
            return bad_line("META", line);
        }
    }
    return std::nullopt;
}

bool is_run_file(std::span<const std::uint8_t> bytes) {
    return bytes.size() >= kHead && bytes.size() <= kMaxRunFile &&
           std::equal(kRunMagic.begin(), kRunMagic.end(), bytes.begin(),
                      [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

}  // namespace

std::vector<std::uint8_t> write_run_file(const RunFile& file) {
    const auto word = [](bool yes) { return yes ? "yes" : "no"; };
    Bytes out{kRunMagic.begin(), kRunMagic.end()};
    append(out, kRunFormatMajor, 2);
    const bool later = std::ranges::any_of(
        file.entrances, [](const Entrance& e) { return !e.run.bag.empty() || !e.run.file_sha256.empty(); });
    const bool fleet = std::ranges::any_of(
        file.entrances, [](const Entrance& e) { return !e.run.bag.ships.empty() || !e.run.bag.designs.empty(); });
    const bool prizes = std::ranges::any_of(
        file.entrances, [](const Entrance& e) { return std::ranges::any_of(e.run.bag.ships, sim::built_by_nobody); });
    append(out, prizes ? kRunFormatMinor : fleet ? 2U : later ? 1U : 0U, 2);
    append_section(
        out, kMeta,
        text_bytes(std::format("ruler {}\nbanner {}\nrace {}\nfinished {}\nunread {}\nplayed {}\ncurrent {}\n",
                               hex_of(file.ruler), std::clamp(file.banner, 0, kHighestBanner), hex_of(file.race_name),
                               word(file.finished), word(file.result_unread), word(file.played), file.current) +
                   letters_line(file)));
    append_section(out, kCamp, text_bytes(stations_text(file.entrances)));
    append_section(out, kFiles, file.files);
    std::vector<const Run*> runs;
    if (file.current < file.entrances.size()) {  // of two that the lines cannot tell apart his own counts
        runs.push_back(&file.entrances[file.current].run);
    }
    std::ranges::transform(file.entrances, std::back_inserter(runs), [](const Entrance& e) { return &e.run; });
    if (const std::vector<std::string> lines = card_lines(runs); !lines.empty()) {
        std::string text;
        for (const std::string& line : lines) {
            text += line + "\n";
        }
        append_section(out, kCard, text_bytes(text));
    }
    for (const auto& [tag, bytes] : file.unknown) {
        append_section(out, tag, bytes);
    }
    Sha256 sum;
    sum.update(std::span<const std::uint8_t>{out});
    append_section(out, kSums, sum.finish());
    return out;
}

void forget_oldest(RunFile& file, std::size_t count) {
    count = std::min(count, file.entrances.size() - std::min<std::size_t>(file.entrances.size(), 1));
    const std::size_t before = std::min(count, file.current);  // so many go that are older than where he stands
    const auto here = file.entrances.begin() + static_cast<std::ptrdiff_t>(file.current);
    file.entrances.erase(here + 1, here + 1 + static_cast<std::ptrdiff_t>(count - before));
    file.entrances.erase(file.entrances.begin(), file.entrances.begin() + static_cast<std::ptrdiff_t>(before));
    file.current -= before;
}

FittingRunFile write_fitting_run_file(const RunFile& file) {
    FittingRunFile out{.bytes = write_run_file(file)};
    const std::size_t whole = out.bytes.size();
    if (whole <= kMaxRunFile || file.entrances.size() < 2) {
        return out;
    }
    const std::size_t most = file.entrances.size() - 1;
    const auto without = [&file](std::size_t count) {
        RunFile shorter = file;
        forget_oldest(shorter, count);
        return FittingRunFile{.bytes = write_run_file(shorter), .forgotten = count};
    };
    // Mostly one is enough, as a run grows by one station at a time. Else twice as many each time, then the smallest
    // number between the last two that is enough.
    std::size_t too_few = 0;
    for (std::size_t count = 1;; count = std::min(count * 2, most)) {
        out = without(count);
        if (out.bytes.size() <= kMaxRunFile || count == most) {
            break;
        }
        too_few = count;
    }
    while (out.forgotten - too_few > 1) {
        const std::size_t half = too_few + (out.forgotten - too_few) / 2;
        if (auto shorter = without(half); shorter.bytes.size() <= kMaxRunFile) {
            out = std::move(shorter);
        } else {
            too_few = half;
        }
    }
    OPENMOO2_LOG_WARN("campaign", "a run of {} bytes is too large: it goes on without its oldest {} of {} stations",
                      whole, out.forgotten, file.entrances.size());
    return out;
}

Expected<RunFile, RunFileError> read_run_file(std::span<const std::uint8_t> bytes, bool check_sum) {
    const auto damaged = [](std::string text) { return Unexpected<RunFileError>{{.text = std::move(text)}}; };
    if (!is_run_file(bytes)) {
        return damaged(std::format("{} bytes, no file of a run", bytes.size()));
    }
    if (const std::uint32_t major = number_at(bytes, kRunMagic.size(), 2); major != kRunFormatMajor) {
        return Unexpected<RunFileError>{
            {.newer = major > kRunFormatMajor,
             .text = std::format("version {}, this program reads version {}", major, kRunFormatMajor)}};
    }
    const bool newer = number_at(bytes, kRunMagic.size() + 2, 2) > kRunFormatMinor;
    RunFile out;
    std::string letters;
    std::vector<std::string> card;
    std::vector<Tag> seen;
    std::size_t at = kHead;
    bool whole = false;
    // The check number first: what is damaged is never called the work of a newer program.
    constexpr std::size_t kSumsSize = kSectionHead + std::tuple_size_v<Sha256Digest>;
    if (bytes.size() < kHead + kSumsSize) {
        return damaged("cut off");
    }
    Sha256 sum;
    sum.update(bytes.first(bytes.size() - kSumsSize));
    if (check_sum && !std::ranges::equal(sum.finish(), bytes.last(std::tuple_size_v<Sha256Digest>))) {
        return damaged("its check number is wrong");
    }
    while (at < bytes.size() && !whole) {
        if (bytes.size() - at < kSectionHead) {
            return damaged(std::format("cut off at byte {}", at));
        }
        Tag tag{};
        std::ranges::transform(bytes.subspan(at, tag.size()), tag.begin(),
                               [](std::uint8_t b) { return static_cast<char>(b); });
        const std::size_t size = number_at(bytes, at + tag.size(), 4);
        if (size > bytes.size() - at - kSectionHead) {
            return damaged(std::format("a part at byte {} has {} bytes, there are {}", at, size,
                                       bytes.size() - at - kSectionHead));
        }
        const auto body = bytes.subspan(at + kSectionHead, size);
        if (seen.empty() != (tag == kMeta) || std::ranges::find(seen, tag) != seen.end()) {
            return damaged(std::format("the parts are not in their order at byte {}", at));
        }
        seen.push_back(tag);
        const std::string text{body.begin(), body.end()};
        Wrong fault;
        if (tag == kSums) {
            whole = size == std::tuple_size_v<Sha256Digest>;
        } else if (tag == kMeta) {
            fault = read_player(text, out, letters);
        } else if (tag == kCamp) {
            fault = read_stations(text, out.entrances);
        } else if (tag == kFiles) {
            out.files.assign(body.begin(), body.end());
        } else if (tag == kCard) {
            std::ranges::transform(parts(text, '\n'), std::back_inserter(card),
                                   [](std::string_view line) { return std::string{line}; });
        } else if (tag[0] >= 'a' && tag[0] <= 'z') {
            out.unknown.emplace_back(tag, Bytes{body.begin(), body.end()});
        } else {
            fault = RunFileError{.text = std::format("an unknown part at byte {}", at)};
        }
        if (fault) {
            fault->newer = newer;
            return Unexpected<RunFileError>{std::move(*fault)};
        }
        at += kSectionHead + size;
    }
    if (!whole || at != bytes.size() || out.entrances.empty() || out.files.empty() ||
        out.current >= out.entrances.size()) {
        return damaged("a part of it is missing, or something stands behind its end");
    }
    if (!std::ranges::all_of(out.entrances,
                             [&](const Entrance& e) { return same_run(e.run, out.entrances.front().run); })) {
        return damaged("its stations are not of one run");
    }
    read_letters(letters, out);
    std::vector<Run*> runs;
    std::ranges::transform(out.entrances, std::back_inserter(runs), [](Entrance& e) { return &e.run; });
    read_card(card, runs);
    return out;
}

bool same_run(const Run& a, const Run& b) {
    return a.campaign == b.campaign && a.sha256 == b.sha256 && a.seed == b.seed && a.again == b.again;
}

bool same_visit(const Run& a, const Run& b) {
    if (a.station != b.station) {
        return false;
    }
    Run other = b;
    other.attempts = a.attempts;
    other.numbers = a.numbers;  // what the card tells makes no other visit of it
    other.tried = a.tried;
    return a == other;
}

bool on_the_way(const Run& a, const Run& b) {
    const auto begins = [](const auto& part, const auto& all) {
        return part.size() <= all.size() && std::equal(part.begin(), part.end(), all.begin());
    };
    return begins(a.results, b.results) && begins(a.decisions, b.decisions);
}

bool has_history(const Run& run) noexcept {
    return !run.results.empty() || !run.decisions.empty();
}

NamesBehind names_behind(const RunFile& file, const Run& run) {
    if (run.results.empty()) {
        return {};  // no map is behind him
    }
    const auto knows = std::ranges::find_if(file.entrances, [&](const Entrance& e) {
        return !e.behind.empty() && e.run.results == run.results && on_the_way(e.run, run);
    });
    return knows == file.entrances.end() ? NamesBehind{} : knows->behind;
}

std::size_t take_entrance(RunFile& file, Entrance entrance) {
    if (entrance.behind.empty()) {
        entrance.behind = names_behind(file, entrance.run);
    }
    const auto found =
        std::ranges::find_if(file.entrances, [&](const Entrance& e) { return same_visit(e.run, entrance.run); });
    if (found != file.entrances.end()) {
        if (entrance.run.attempts >= found->run.attempts) {
            found->run.attempts = entrance.run.attempts;
            found->run.tried = entrance.run.tried;
        }
        if (!entrance.run.numbers.empty()) {  // the end that counts now may be another one with the same points
            found->run.numbers = std::move(entrance.run.numbers);
        }
        if (found->behind.empty()) {
            found->behind = std::move(entrance.behind);
        }
        return static_cast<std::size_t>(found - file.entrances.begin());
    }
    if (file.entrances.size() == kMostEntrances) {
        // The oldest one that is on another way than the new one goes, never the one where he stands: `current` has to
        // name the same station afterwards, for not every caller sets it anew.
        std::size_t goes = file.current == 0 ? 1 : 0;
        for (std::size_t n = 0; n < file.entrances.size(); ++n) {
            if (n != file.current && !on_the_way(file.entrances[n].run, entrance.run)) {
                goes = n;
                break;
            }
        }
        file.current -= goes < file.current ? std::size_t{1} : std::size_t{0};
        file.entrances.erase(file.entrances.begin() + static_cast<std::ptrdiff_t>(goes));
    }
    file.entrances.push_back(std::move(entrance));
    return file.entrances.size() - 1;
}

RunFile begin_again(const RunFile& file, std::size_t at, std::uint32_t again) {
    RunFile out{.ruler = file.ruler,
                .banner = file.banner,
                .race_name = file.race_name,
                .letters = file.letters,
                .files = file.files};
    const Entrance& target = file.entrances.at(at);
    for (std::size_t i = 0; i <= at; ++i) {
        const Entrance& e = file.entrances[i];
        if (i == at || on_the_way(e.run, target.run)) {
            out.entrances.push_back(e);
            out.entrances.back().run.again = again;
        }
    }
    out.current = out.entrances.size() - 1;
    out.entrances.back().run.attempts = 1;
    out.entrances.back().run.tried.reset();
    return out;
}

}  // namespace openmoo2::campaign
