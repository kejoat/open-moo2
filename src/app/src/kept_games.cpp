// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Keeping what stands in the way of a save (kept_games.hpp, docs/design/kept-games.md).
#include "openmoo2/app/kept_games.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <compare>
#include <format>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <system_error>
#include <tuple>
#include <utility>

#include "campaign_runs.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/running_rules.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/campaign/run_file.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/seats.hpp"
#include "save_look.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;
namespace {

constexpr std::string_view kOriginalSuffix = ".GAM";
constexpr std::uint16_t kFirstStardate = 35000;
constexpr int kMostBackups = 10;  // of one file

// The run of the campaign a save belongs to.
std::optional<campaign::Run> run_of(const save::Sidecar* sidecar) {
    if (sidecar == nullptr || sidecar->campaign_run.empty()) {
        return std::nullopt;
    }
    auto run = campaign::parse_run(sidecar->campaign_run);
    return run ? std::optional{std::move(*run)} : std::nullopt;
}

// How a campaign has come to the map it is at: the whole run but the attempts at this map. Empty = no campaign.
std::string way_of(const campaign::Run* run) {
    std::string out;
    if (run != nullptr) {
        campaign::Run entered = *run;
        entered.attempts = 1;
        for (const std::string& line : campaign::run_lines(entered)) {
            out += line + '\n';
        }
    }
    return out;
}

// A name for the comparison of two saves: every sign that shows a letter with the data of some language is the same
// one. So a game is the same in a save of each language, also in one that does not say its own (#2149).
std::string compared_name(std::string name) {
    static constexpr std::string_view kLetterSigns = "#$&<=>[]`{|}";
    static constexpr unsigned char kLastSign = 0x7E;
    std::ranges::replace_if(
        name,
        [](char c) {
            return static_cast<unsigned char>(c) > kLastSign || kLetterSigns.find(c) != std::string_view::npos;
        },
        '#');
    return name;
}

GameIdentity identity_of(const save::SaveFile& save, const campaign::Run* run) {
    GameIdentity out;
    if (run != nullptr) {
        out.campaign = std::format("{} {}", run->campaign, run->seed);
        if (run->again != 0) {  // begun again from a station: a game of its own beside the first one (#2103)
            out.campaign += std::format(" {}", run->again);
        }
        return out;
    }
    for (std::size_t i = 0; i < std::min<std::size_t>(save.star_count, save.stars.size()); ++i) {
        out.stars.emplace_back(save.stars[i].x, save.stars[i].y);
    }
    for (std::size_t i = 0; i < std::min<std::size_t>(save.player_count, save.players.size()); ++i) {
        out.empires.emplace_back(compared_name(save.players[i].leader), compared_name(save.players[i].race));
    }
    return out;
}

GameProgress progress_of(const save::SaveFile& save, const campaign::Run* run) {
    GameProgress out{.stardate = save::full_stardate(save)};
    if (run != nullptr) {
        out.maps = static_cast<std::int64_t>(run->results.size());
        out.attempt = run->attempts;
    }
    return out;
}

// The automatic save the original writes as soon as a new game is made (#990): no name, the first date.
bool nobody_played(const save::SaveFile& save) {
    return save.header.description.empty() && save::full_stardate(save) == kFirstStardate;
}

// A game that is over for every person in it: older versions wrote one when the window was closed at its end (#1130).
// After a victory a save does not tell it.
bool nobody_left(const save::SaveFile& save) {
    const std::size_t empires = std::min<std::size_t>(save.player_count, save.players.size());
    const auto human = [](const save::Player& p) { return p.raw[save::kSeatControlOffset] == save::kHumanControl; };
    return std::any_of(save.players.begin(), save.players.begin() + static_cast<std::ptrdiff_t>(empires), human) &&
           save::living_seats(save).empty();
}

// Whether a file that could be read is a save at all: any 208,000 bytes read as one of the original.
bool is_save(const save::LoadedSave& save) {
    return save.format == save::SaveFormat::remake || save.save.header.header_u32_0 == save::kFormatVersion;
}

// What the orders of the running game began with, as a save of it says it.
std::string origin_of(const Session& session) {
    return std::format("{} {}", session.origin.empty() ? save::kOriginNewGame : std::string_view{session.origin},
                       session.origin_sha256);
}

// Whose game it is, for a question (UTF-8): the ruler of its person. Of several people only how many they are, for
// whoever sits at this computer reads it (#572, #1951). Classic keeps the name.
std::string ruler_of(const Session& session, const save::LoadedSave& loaded) {
    const save::SaveFile& save = loaded.save;
    const auto seats = save::living_seats(save);
    if (seats.size() > 1 && !session.program_is_classic()) {
        return std::format("{} {}", seats.size(), session.language == Language::german ? "Personen" : "people");
    }
    const std::size_t empire = seats.empty() ? 0 : seats.front().empire;
    return empire < save.players.size()
               ? data_name(session, shown_name(save.players[empire].leader, loaded.sidecar, names_shown(session)))
               : std::string{};
}

// Whether `file` and its sidecar are still this content; any doubt is a no.
bool holds(const fs::path& file, const save::SaveContent& content, std::chrono::milliseconds patience = {}) {
    const auto save = read_file_bytes(file, save::kRemakeMaxFileSize, patience);
    if (!save || *save != content.save) {
        return false;
    }
    const auto sidecar = read_file_text(save::sidecar_path(file), save::kMaxSidecarFile, patience);
    return sidecar ? content.sidecar && *sidecar == *content.sidecar
                   : !content.sidecar && sidecar.error().why == ReadError::Why::missing;
}

// A save that was built or read just now ends with its own SHA-256: that is taken over instead of working out another.
ContentMark mark_of(std::span<const std::uint8_t> bytes) {
    if (const auto sum = save::remake_save_sum(bytes)) {
        return {.size = bytes.size(), .digest = *sum, .own_sum = true};
    }
    Sha256 sha;
    sha.update(bytes);
    return {.size = bytes.size(), .digest = sha.finish()};
}
// Whether these are the marked bytes. Of a Remake save the checksum is worked out anew: a file changed from outside may
// still end with the old one.
bool are(std::span<const std::uint8_t> bytes, const ContentMark& mark) {
    if (bytes.size() != mark.size || (mark.own_sum && save::remake_save_sum(bytes) != mark.digest)) {
        return false;
    }
    Sha256 sha;
    sha.update(mark.own_sum ? bytes.first(bytes.size() - save::kRemakeSumsSize) : bytes);
    return sha.finish() == mark.digest;
}
// The same as holds() for a file of the session.
bool holds(const fs::path& file, const OwnFile& own) {
    std::error_code ec;
    if (fs::file_size(file, ec) != own.save.size || ec) {
        return false;  // no need to read it
    }
    const auto save = read_file_bytes(file, save::kRemakeMaxFileSize);
    if (!save || !are(*save, own.save)) {
        return false;
    }
    const auto sidecar = read_file_text(save::sidecar_path(file), save::kMaxSidecarFile);
    return sidecar ? own.sidecar && are(bytes_of(*sidecar), *own.sidecar)
                   : !own.sidecar && sidecar.error().why == ReadError::Why::missing;
}

// The number of a kept game; 0 = the name of something else. In any letter case.
int kept_number(const fs::path& file) {
    const std::string name = content::to_upper_ascii(content::to_utf8(file.stem()));
    const std::string ending = content::to_upper_ascii(content::to_utf8(file.extension()));
    int number = 0;
    if (!name.starts_with(kKeptName) ||
        (ending != content::to_upper_ascii(save::kRemakeSuffix) && ending != kOriginalSuffix)) {
        return 0;
    }
    const std::string_view digits = std::string_view{name}.substr(kKeptName.size());
    const auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), number);
    return ec == std::errc{} && end == digits.data() + digits.size() && number > 0 ? number : 0;
}

// The files of a folder that a name belongs to; none when it cannot be looked into.
std::vector<fs::path> files_in(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        if (it->is_regular_file(type_ec)) {
            out.push_back(it->path());
        }
    }
    return out;
}

}  // namespace

// A save and what it holds, also the running game as it would be written.
struct SavedState {
    fs::path file{};
    WrittenAt written{};
    bool known = false;   // it could be read, and somebody is still in the game
    bool broken = false;  // it is no save any more, or a game that is over
    GameIdentity game{};
    std::string old_mark{};  // the game's mark in answers from before #2149, which took the names as they are written
    GameProgress progress{};
    std::string way{};                   // to the map of a campaign (way_of)
    std::optional<campaign::Run> run{};  // of that campaign
    bool map_done = false;               // its map has ended without a defeat, only the box of the result is open
    std::string result{};                // how its map has ended, whatever it is; empty = it runs (#2002)
    bool plays_on = false;               // its map is won, and he has chosen to stay on it (#2101)
    // Every order of the game, oldest first: "<stardate x 10> <command>"; and what they began with. `whole` = false:
    // there are none (a save of the original), or the oldest are missing.
    bool whole = false;
    std::string origin{};
    std::vector<std::string> orders{};
    // The rules it goes by; not known for a save of the original.
    std::optional<std::vector<std::string>> rules{};
};

// Whether a program of ours has written the save, by its names alone: an original one may be older than we are.
static bool is_ours(const fs::path& file) {
    std::error_code ec;
    const std::string name = content::to_upper_ascii(content::to_utf8(file.filename()));
    return name.find(content::to_upper_ascii(save::kRemakeSuffix)) != std::string::npos ||
           name.ends_with(content::to_upper_ascii(campaign::kRunSuffix)) || fs::exists(save::sidecar_path(file), ec);
}

WrittenAt written_at(const fs::path& file, fs::file_time_type now) {
    std::error_code ec;
    WrittenAt out{.time = fs::last_write_time(file, ec)};
    if (ec) {
        return {.time = fs::file_time_type::min()};
    }
    constexpr auto kAhead = std::chrono::minutes{1};  // a folder of another machine may be a little ahead
    constexpr std::chrono::sys_days kFirstYear{std::chrono::year{2026} / std::chrono::January / 1};
    if (out.time > now + kAhead) {
        out.clock = WrittenAt::Clock::ahead;
    } else if (now - out.time > std::chrono::system_clock::now() - kFirstYear &&  // the file clocks begin differently
               is_ours(file)) {
        out.clock = WrittenAt::Clock::behind;
    }
    return out;
}

std::partial_ordering written_order(const WrittenAt& a, const WrittenAt& b) {
    // An empty battery begins at the same day every time, so two such times say nothing about each other.
    return a.clock == b.clock && a.clock != WrittenAt::Clock::behind ? std::partial_ordering{a.time <=> b.time}
                                                                     : std::partial_ordering::unordered;
}

namespace {

// The same of two states: at one time (a copied folder) the further one of a game counts as the later.
std::partial_ordering written_order(const SavedState& a, const SavedState& b) {
    const std::partial_ordering order = app::written_order(a.written, b.written);
    if (order != std::partial_ordering::equivalent) {
        return order;
    }
    return a.game == b.game && a.progress != b.progress ? std::partial_ordering{a.progress <=> b.progress}
                                                        : std::partial_ordering::unordered;
}

bool surely_older(const WrittenAt& a, const WrittenAt& b) {
    return app::written_order(a, b) == std::partial_ordering::less;
}
bool surely_older(const SavedState& a, const SavedState& b) {
    return written_order(a, b) == std::partial_ordering::less;
}

// The latest time it can have been written, where one of many has to go: far behind, that is just now.
fs::file_time_type latest(const WrittenAt& at) {
    return at.clock == WrittenAt::Clock::behind ? fs::file_time_type::max() : at.time;
}

std::string mark_of(const GameIdentity& game);  // below, with the answers

SavedState state_of(const fs::path& file, save::LoadedSave& save) {
    SavedState out{.file = file, .written = written_at(file)};
    const save::Sidecar* sidecar = save.sidecar ? &*save.sidecar : nullptr;
    out.known = !nobody_left(save.save);
    out.broken = !out.known;
    out.game = game_identity(save.save, sidecar);
    GameIdentity as_written = out.game;  // a campaign has no names there
    for (std::size_t i = 0; i < as_written.empires.size(); ++i) {
        as_written.empires[i] = {save.save.players[i].leader, save.save.players[i].race};
    }
    out.old_mark = mark_of(as_written);
    out.progress = game_progress(save.save, sidecar);
    out.run = run_of(sidecar);
    out.way = way_of(out.run ? &*out.run : nullptr);
    if (out.run) {
        const auto map = campaign::parse_mission(sidecar->campaign_map);
        out.result = map ? map->result : std::string{};
        out.plays_on = map && map->play_on == sim::PlayOn::chosen;
        out.map_done = !out.result.empty() && out.result != sim::kMissionLost;
    }
    if (save.remake) {
        out.origin = save.remake->origin + " " + save.remake->origin_sha256;
    }
    if (save.sidecar) {
        out.whole = save::journal_is_whole(save.sidecar->journal);
        out.orders = std::move(save.sidecar->journal);
        out.rules = known_ones(save.sidecar->options);
    }
    return out;
}
SavedState look_at(const fs::path& file) {
    auto save = look_into_save(file);
    if (save && is_save(*save)) {
        return state_of(file, *save);
    }
    SavedState out{.file = file, .written = written_at(file)};
    // Not one that only cannot be read now, or only by this program.
    using Code = save::SaveErrorCode;
    out.broken = save || (save.error().code != Code::held && save.error().code != Code::io &&
                          save.error().code != Code::newer_program);
    return out;
}
std::vector<SavedState> kept_games(const fs::path& dir) {
    std::vector<SavedState> out;
    for (const fs::path& file : files_in(dir)) {
        if (kept_number(file) != 0) {
            out.push_back(look_at(file));
        }
    }
    return out;
}

// ---- the ways of one game ----

std::int64_t date_of_order(std::string_view order) {
    std::int64_t date = 0;
    (void)std::from_chars(order.data(), order.data() + order.size(), date);
    return date;
}

// The rules of the game changed here (#1094).
bool is_rules_line(std::string_view order) {
    const std::size_t space = order.find(' ');
    return space != std::string_view::npos && order.substr(space + 1).starts_with(kRulesOrder) &&
           order.substr(space + 1 + kRulesOrder.size()).starts_with(' ');
}

// Whether `b` is what came of `a` after a change of the rules: `a` is then the last state with the old ones.
bool before_rules_change(const SavedState& a, const SavedState& b) {
    const auto [i, j] = std::ranges::mismatch(a.orders, b.orders);
    return i == a.orders.end() && j != b.orders.end() && is_rules_line(*j);
}

// Whether two states of one game belong to one playing of a map: always without a campaign. In one the map was reached
// in the same way, with the same results and variables, and it is the same attempt; the number of maps alone would take
// two branches for one (#1575).
bool same_playing(const SavedState& a, const SavedState& b) {
    return a.way == b.way && a.progress.attempt == b.progress.attempt;
}

// Whether two states of a campaign stand on two branches: from some map on each went to another station (#1577), or the
// player answered a choice in another way (#1778). Not
// when one is on an earlier map that the other one has behind it, nor for other points on the same maps.
bool other_branch(const SavedState& a, const SavedState& b) {
    if (!a.run || !b.run) {
        return false;
    }
    const auto [i, j] = std::ranges::mismatch(a.run->decisions, b.run->decisions);
    if (i != a.run->decisions.end() && j != b.run->decisions.end()) {
        return true;
    }
    const campaign::Run& shorter = a.run->results.size() <= b.run->results.size() ? *a.run : *b.run;
    const campaign::Run& longer = &shorter == &*a.run ? *b.run : *a.run;
    const std::size_t maps = shorter.results.size();
    if (!std::ranges::equal(shorter.results, longer.results | std::views::take(static_cast<std::ptrdiff_t>(maps)), {},
                            &campaign::MapResult::station, &campaign::MapResult::station)) {
        return true;
    }
    return shorter.station != (maps < longer.results.size() ? longer.results[maps].station : longer.station);
}

// Whether the orders tell how two states of one game stand to each other: both are whole and began alike.
bool orders_tell(const SavedState& a, const SavedState& b) {
    return a.whole && b.whole && a.origin == b.origin && same_playing(a, b);
}

// The date up to which two states went the same way (orders_tell).
std::int64_t parting(const SavedState& a, const SavedState& b) {
    const auto [i, j] = std::ranges::mismatch(a.orders, b.orders);
    std::int64_t date = std::min(a.progress.stardate, b.progress.stardate);
    if (i != a.orders.end()) {
        date = std::min(date, date_of_order(*i));
    }
    return j != b.orders.end() ? std::min(date, date_of_order(*j)) : date;
}

// Whether `a` lies on the way to `b`, so that nothing is lost with it: the orders of `a` are the beginning of those of
// `b`, and what `b` has more came after it. The whole rule: docs/design/kept-games.md "On the way".
bool on_the_way(const SavedState& a, const SavedState& b) {
    if (!same_playing(a, b)) {
        // The last state of a map is a way of its own: he may want to end that map better. So is another branch, and
        // an attempt: its number does not tell whether it was lost or is played on from an older save.
        return false;
    }
    if (a.result != b.result) {
        return false;  // an ended map and a running one never take each other's place (#2002)
    }
    if (orders_tell(a, b)) {
        const auto [i, j] = std::ranges::mismatch(a.orders, b.orders);
        return a.progress <= b.progress && i == a.orders.end() &&
               (j == b.orders.end() || (date_of_order(*j) >= a.progress.stardate && !is_rules_line(*j)));
    }
    // Without orders only the date and the time are left, and they cannot tell two ways apart. But other rules can: the
    // last state with the old ones is a way of its own (#1094).
    return surely_older(a.written, b.written) && a.progress == b.progress &&
           (!a.rules || !b.rules || a.rules == b.rules);
}

// The maps `s` has behind it since the two went different ways. The number of maps alone would take a whole branch for
// nothing beside another one of the same length.
std::int64_t maps_since_parting(const SavedState& s, const SavedState& other) {
    if (!s.run || !other.run) {
        return 0;
    }
    const auto [i, j] = std::ranges::mismatch(s.run->results, other.run->results);
    return s.run->results.end() - i;
}

// What is lost with a state when another one stays: the maps, then the turns since their ways parted.
struct Loss {
    std::int64_t maps = 0;
    std::int64_t turns = 0;
    friend auto operator<=>(const Loss&, const Loss&) = default;
};
Loss loss_beside(const SavedState& s, const SavedState& other) {
    // An ended map cannot be played on: beside it a running state counts with all its turns (#2002).
    const bool tell = orders_tell(s, other) && s.result == other.result;
    Loss out{.maps = maps_since_parting(s, other),
             .turns = s.progress.stardate - (tell ? parting(s, other) : std::int64_t{kFirstStardate})};
    if (tell && (before_rules_change(s, other) || before_rules_change(other, s))) {
        constexpr std::int64_t kOldRules = 10;  // no turn is lost with it, but the way back to the old rules
        out.turns = std::max(out.turns, kOldRules);
    }
    return out;
}

// Whether `other` came from the attempt of `s`: it ended the map, no earlier than `s` stands, and the story went on.
bool went_on(const SavedState& s, const SavedState& other) {
    if (!s.run || !other.run || other.run->results.size() <= s.run->results.size()) {
        return false;
    }
    const auto [i, j] = std::ranges::mismatch(s.run->results, other.run->results);
    return i == s.run->results.end() && j->station == s.run->station && j->attempts == s.run->attempts &&
           kFirstStardate + j->turns >= s.progress.stardate;
}

// Whether a later attempt at the same map of a campaign got as far as `s`. Then `s` was lost or given up, unless its
// attempt has ended the map (went_on, map_done).
bool tried_again(const SavedState& s, const SavedState& other) {
    return s.way == other.way && s.progress.attempt < other.progress.attempt &&
           s.progress.stardate <= other.progress.stardate;
}

// Which states of one game stay: the end of every way he has played. Above kStatesOfGame an attempt goes first that a
// later one got as far as and that did not end its map, then the one with which the least is lost beside the others and
// the running game, counted anew after each; one that may be the last written (after a wrong clock there are two) only
// when it is worth less than four turns, as after a quick load.
std::vector<const SavedState*> ways_that_stay(std::vector<const SavedState*> states, const SavedState* running) {
    // The furthest first, so a state goes only for one that stays itself: whatever times and orders say in a circle, no
    // way is left without its end. Of equal ones the one written last stays.
    std::ranges::sort(states, std::ranges::greater{}, [](const SavedState* s) {
        return std::tuple{s->progress, s->whole ? s->orders.size() : std::size_t{0}, latest(s->written)};
    });
    std::vector<const SavedState*> out;
    for (const SavedState* s : states) {
        if (std::ranges::none_of(out, [s](const SavedState* stays) { return on_the_way(*s, *stays); })) {
            out.push_back(s);
        }
    }
    std::ranges::sort(out, std::ranges::greater{},  // the one written last first
                      [](const SavedState* s) { return std::pair{latest(s->written), s->progress}; });
    const auto loss = [&](const SavedState* s) {
        Loss least{.maps = std::numeric_limits<std::int64_t>::max()};
        for (const SavedState* other : out) {
            least = other != s ? std::min(least, loss_beside(*s, *other)) : least;
        }
        return running != nullptr ? std::min(least, loss_beside(*s, *running)) : least;
    };
    const auto wanted = [&](const SavedState* s) {
        const auto any = [&](auto says) {
            return std::ranges::any_of(out, [&](const SavedState* other) { return says(*s, *other); }) ||
                   (running != nullptr && says(*s, *running));
        };
        return s->map_done || any(went_on) || !any(tried_again);
    };
    constexpr Loss kWorthIt{.turns = 4};
    // The one written last stays, too, when the running game cannot stand for it: one of the two has ended its map.
    const auto apart = [running](const SavedState* s) {
        return running != nullptr && same_playing(*s, *running) && s->result != running->result;
    };
    const auto held_as_last = [&](const SavedState* s) {
        return (apart(s) || loss(s) >= kWorthIt) &&
               std::ranges::none_of(out, [s](const SavedState* other) { return surely_older(*s, *other); });
    };
    while (out.size() > kStatesOfGame) {
        out.erase(std::ranges::min_element(out, {}, [&](const SavedState* s) {
            return std::tuple{held_as_last(s), wanted(s), loss(s), latest(s->written)};
        }));
    }
    return out;
}

// A name for one more kept game. A number is free when neither format has it and nothing stands at the names it needs:
// no folder, and no companion file that an end in the middle has left. Empty = there is none. The names are looked at
// one by one, too: a folder may not tell what is in it.
fs::path free_place(const fs::path& dir, const fs::path& ending) {
    std::vector<std::string> taken;  // "KEPT3."
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = content::to_upper_ascii(content::to_utf8(it->path().filename()));
        if (name.starts_with(kKeptName) && name.find(".BACKUP") == std::string::npos) {
            taken.push_back(name.substr(0, name.find('.')) + ".");
        }
    }
    for (int n = 1; n <= kMostNumbers; ++n) {
        const std::string stem = std::format("{}{}", kKeptName, n);
        fs::path place = dir / stem;
        place += ending;
        if (std::ranges::find(taken, stem + ".") == taken.end() &&
            fs::symlink_status(place, ec).type() == fs::file_type::not_found) {
            return place;
        }
    }
    return {};
}

bool same_format(const fs::path& a, const fs::path& b) {
    return content::to_upper_ascii(content::to_utf8(a.extension())) ==
           content::to_upper_ascii(content::to_utf8(b.extension()));
}

// Writes the content of `from` as `to`, the sidecar first, and reads both back; the reason when it did not work, and
// nothing is left then.
std::string copy_to(const save::SaveContent& content, const fs::path& from, const fs::path& to) {
    std::error_code ec;
    const fs::path sidecar = save::sidecar_path(to);
    std::vector<fs::path> written;  // by this call: nothing else is taken away again
    const auto give_up = [&](std::string why) {
        for (const fs::path& file : written) {
            if (fs::remove(file, ec); ec) {
                break;  // a scanner has it: a save that stays keeps its sidecar, too
            }
        }
        return why;
    };
    if (content.sidecar) {
        if (const auto problem = openmoo2::replace_file(sidecar, bytes_of(*content.sidecar))) {
            return give_up(file_problem_text(*problem, content.sidecar->size()));
        }
        written.push_back(sidecar);
    }
    if (const auto problem = openmoo2::replace_file(to, content.save)) {
        return give_up(file_problem_text(*problem, content.save.size()));
    }
    written.insert(written.begin(), to);  // the save goes first, so no other end leaves one without its sidecar
    if (!holds(to, content, kPatience)) {
        return give_up("the copy is not complete");
    }
    // The time of the original, also one of a wrong clock: the copy is no other state.
    if (const auto stamp = fs::last_write_time(from, ec); !ec) {
        fs::last_write_time(to, stamp, ec);
    }
    return {};
}

// Takes a kept game away; false when it had to stay.
bool remove_kept(const fs::path& file) {
    std::error_code ec;
    const fs::path companion = save::sidecar_path(file);
    if (fs::remove(file, ec); ec) {
        OPENMOO2_LOG_INFO("app", "{} is not needed any more and cannot be removed now: {}", log::path_str(file),
                          ec.message());
        return false;
    }
    fs::remove(companion, ec);
    OPENMOO2_LOG_INFO("app", "kept state {} removed, another one has its place", log::path_str(file));
    return true;
}

bool young(const GameProgress& p) {
    return p.maps == 0 && p.stardate < kFirstStardate + kYoungTurns;
}

// The kept states of one game in one format, or one file that holds none any more.
struct KeptGame {
    bool broken = false;
    GameIdentity game{};
    GameProgress furthest{};
    fs::file_time_type played = fs::file_time_type::min();
    std::vector<SavedState> files{};
};
// The kept games but that of `coming`. A file that is held just now counts for none and never goes.
std::vector<KeptGame> by_game(const std::vector<SavedState>& all, const SavedState& coming) {
    std::vector<KeptGame> out;
    for (const SavedState& k : all) {
        if (k.broken) {
            out.push_back({.broken = true, .played = latest(k.written), .files = {k}});
            continue;
        }
        if (!k.known || (k.game == coming.game && same_format(k.file, coming.file))) {
            continue;
        }
        auto at = std::ranges::find_if(out, [&](const KeptGame& g) {
            return !g.broken && g.game == k.game && same_format(g.files.front().file, k.file);
        });
        if (at == out.end()) {
            at = out.insert(at, KeptGame{.game = k.game});
        }
        at->furthest = std::max(at->furthest, k.progress);
        at->files.push_back(k);
    }
    return out;
}
// When each of them was played last: the newest time of all its saves in the folder, not only of the kept ones.
void look_when_played(const fs::path& dir, std::vector<KeptGame>& games) {
    for (const fs::path& file : files_in(dir)) {
        if (!same_format(file, "a.GAM") && !same_format(file, "a.omsave")) {
            continue;
        }
        const SavedState save = look_at(file);
        for (KeptGame& g : games) {
            if (save.known && !g.broken && save.game == g.game) {
                g.played = std::max(g.played, latest(save.written));
            }
        }
    }
}

// "3520.0" without the units of the data, for the log.
std::string date_text(std::uint32_t stardate_x10) {
    return std::format("{}.{}", stardate_x10 / 10, stardate_x10 % 10);
}

}  // namespace

GameIdentity game_identity(const save::SaveFile& save, const save::Sidecar* sidecar) {
    const auto run = run_of(sidecar);
    return identity_of(save, run ? &*run : nullptr);
}

std::string game_mark(const GameIdentity& game) {
    return mark_of(game);
}

GameProgress game_progress(const save::SaveFile& save, const save::Sidecar* sidecar) {
    const auto run = run_of(sidecar);
    GameProgress out = progress_of(save, run ? &*run : nullptr);
    out.in_turn = sidecar != nullptr && !sidecar->turn.empty();
    out.date_shift = shift_of_save(sidecar);
    return out;
}

GameIdentity game_of(const Session& session, const save::SaveFile& written) {
    return identity_of(written, session.campaign ? &session.campaign->run : nullptr);
}

GameProgress running_progress(const Session& session, const save::SaveFile& written) {
    GameProgress out = progress_of(written, session.campaign ? &session.campaign->run : nullptr);
    out.in_turn = !turn_record_lines(session).empty();
    out.date_shift = date_shift(session);
    return out;
}

int shift_of_save(const save::Sidecar* sidecar) {
    return sidecar == nullptr ? 0 : campaign::parse_date(sidecar->campaign_map) - campaign::kUsualDate;
}

bool is_kept_game(const fs::path& file) {
    return kept_number(file) != 0;
}

OwnFile own_file(const save::SaveContent& content, GameIdentity game, GameProgress progress) {
    return {.save = mark_of(content.save),
            .sidecar = content.sidecar ? std::optional{mark_of(bytes_of(*content.sidecar))} : std::nullopt,
            .game = std::move(game),
            .progress = progress};
}

bool still_holds(const Session& session, const fs::path& file) {
    const auto known = session.own_files->files.find(file);
    return known != session.own_files->files.end() && holds(file, known->second);
}

Keeping::Keeping(const Session& session, SaveWriter who, const save::SaveFile& game)
    : session_(session),
      who_(who),
      classic_(session.game_is_classic()),
      running_(game_of(session, game)),
      now_(running_progress(session, game)) {}

bool Keeping::make_way(const fs::path& file) {
    OwnFiles& own = *session_.own_files;
    own.in_the_way = {};
    target_ = file;
    kept_.clear();
    std::error_code ec;
    const fs::file_type kind = fs::status(file, ec).type();
    if (!session_.save || kind == fs::file_type::not_found || kind == fs::file_type::directory) {
        return true;  // over a folder nothing is written anyway
    }
    // How the running map of a campaign has ended; empty = it runs, or there is no campaign.
    const std::string result = session_.campaign ? session_.campaign->state.result : std::string{};
    // Byte for byte what the session wrote or loaded: nothing to take apart (#580). Anything else, and any doubt,
    // takes the whole check. So does a campaign: whether the file holds an ended map is only in it (#2002).
    const auto known = own.files.find(file);
    const bool ours = known != own.files.end() && known->second.game == running_ &&
                      known->second.progress.maps == now_.maps && (classic_ || known->second.progress <= now_) &&
                      holds(file, known->second);
    if (ours && !session_.campaign) {
        OPENMOO2_LOG_DEBUG("app", "{} holds what this game left there: nothing to check", log::path_str(file));
        own.waited_for.erase(file);
        return true;
    }
    ++own.full_checks;
    OPENMOO2_LOG_DEBUG("app", "{} is read to see whose game it holds", log::path_str(file));
    // A saving that did not end: its right sidecar comes to its place (#992).
    const bool settled = save::settle_sidecar(file).in_place;
    std::optional<save::SaveContent> content;
    auto old = [&] {
        const log::Quiet quiet;  // a look at the old file is no loading
        return who_ == SaveWriter::automatic && !own.waited_for.contains(file)
                   ? save::load_save_patiently(file, &content)
                   : save::load_save_with_sidecar(file, &content);
    }();
    const bool held = !settled || (!old && old.error().code == save::SaveErrorCode::held);
    if (!held) {
        own.waited_for.erase(file);
    } else if (who_ == SaveWriter::automatic) {
        own.waited_for.insert(file);  // as long as it stays so, no turn stands still for it again
    }
    if (held) {  // nobody can say whose game it is (#1111)
        OPENMOO2_LOG_WARN("app", "{} or its sidecar is held by another program and is not written over",
                          log::path_str(file));
        own.in_the_way = {.why = InTheWay::Why::held, .file = file};
        return false;
    }
    if (!old || !content || !is_save(*old)) {
        if (keep_as_backup(file, own.spared) || who_ == SaveWriter::confirmed) {
            return true;
        }
        own.in_the_way = {.why = InTheWay::Why::no_copy, .file = file};
        return classic_ && who_ == SaveWriter::player;
    }
    const bool first_save = nobody_played(old->save);
    const std::string ruler = ruler_of(session_, *old);
    const SavedState there = state_of(file, *old);
    const bool same_game = there.game == running_;
    if (!there.known || (first_save && !same_game) || (same_game && classic_)) {
        return true;
    }
    SavedState now;  // the running game as it is to be written
    if (same_game) {
        now = {.known = true,
               .game = running_,
               .progress = now_,
               .way = way_of(session_.campaign ? &session_.campaign->run : nullptr),
               .run = session_.campaign ? std::optional{session_.campaign->run} : std::nullopt,
               .map_done = !result.empty() && result != sim::kMissionLost,
               .result = result,
               .whole = save::journal_is_whole(session_.journal),
               .origin = origin_of(session_),
               .orders = session_.journal};
        if (session_.sidecar) {
            now.rules = known_ones(session_.sidecar->options);
        }
        if (const OpenWindow* unread = unread_window(session_); unread != nullptr) {
            now.orders.resize(std::min(unread->journal, now.orders.size()));
        }
        // Without orders: what the session has not left there itself is another way, however far it is (#2075), unless
        // it is older than the state this game was loaded from.
        const bool other_way = !ours && (!own.loaded_at || !surely_older(there.written, *own.loaded_at));
        if (orders_tell(there, now) || !same_playing(there, now)
                ? on_the_way(there, now)
                : there.progress <= now_ && !other_way && there.result == result) {
            return true;
        }
    }
    own.in_the_way = {.why = InTheWay::Why::no_copy,
                      .file = file,
                      .same_game = same_game,
                      .ruler = ruler,
                      .stardate = there.progress.stardate,
                      .date_shift = there.progress.date_shift};
    if (keep(there, *content, same_game ? &now : nullptr)) {
        own.in_the_way = {};
        return true;
    }
    OPENMOO2_LOG_WARN("app", "{} holds {} of stardate {} that is not kept", log::path_str(file),
                      same_game ? "another state of this game" : "another game", date_text(there.progress.stardate));
    // The player has said yes, or he writes over it as in the original.
    return who_ == SaveWriter::confirmed || (classic_ && who_ == SaveWriter::player);
}

// The state that stands in the way and the kept ones of its game: see ways_that_stay. `running` = it is this game.
bool Keeping::keep(const SavedState& coming, const save::SaveContent& content, const SavedState* running) {
    const fs::path& file = coming.file;
    const fs::path dir = file.parent_path();
    const std::vector<SavedState> all = kept_games(dir);
    std::vector<const SavedState*> states;
    const SavedState* there = nullptr;  // this very state is kept: a saving did not end, or it stands in two slots
    for (const SavedState& k : all) {
        if (k.known && k.game == coming.game && same_format(k.file, file)) {
            states.push_back(&k);
            if (there == nullptr && k.progress == coming.progress && holds(k.file, content)) {
                there = &k;
            }
        }
    }
    if (there == nullptr) {
        states.push_back(&coming);
    }
    const std::vector<const SavedState*> stay = ways_that_stay(states, running);
    const auto stays = [&stay](const SavedState* k) { return std::ranges::find(stay, k) != stay.end(); };
    // Only when this has worked: else the state that comes may be written over without a copy of it.
    std::vector<Superseded> goes;
    for (const SavedState* k : states) {
        if (k != &coming && !stays(k)) {
            goes.push_back({.file = k->file, .stamp = k->written.time});
        }
    }
    const auto kept = [&] {
        superseded_.insert(superseded_.end(), goes.begin(), goes.end());
        return true;
    };
    if (there != nullptr) {
        kept_ = running != nullptr && stays(there) ? there->file : fs::path{};
        // One that could not be removed the last time goes now, and with it the only copy of this file.
        return (stays(there) || running != nullptr || keep_as_backup(file, session_.own_files->spared)) && kept();
    }
    if (!stays(&coming)) {
        OPENMOO2_LOG_INFO("app", "{} lies on the way to a kept state of its game", log::path_str(file));
        // Of another game the file gets a backup all the same: nobody was asked, and it may have had a name.
        return (running != nullptr || keep_as_backup(file, session_.own_files->spared)) && kept();
    }
    const fs::path place = free_place(dir, file.extension());
    if (const std::string why = place.empty() ? "no free number" : copy_to(content, file, place); !why.empty()) {
        OPENMOO2_LOG_WARN("app", "{} cannot be kept as {}: {}", log::path_str(file), log::path_str(place), why);
        return false;
    }
    OPENMOO2_LOG_INFO("app", "{} holds {} of stardate {}: kept as {}", log::path_str(file),
                      running != nullptr ? "another state of this game" : "another game",
                      date_text(coming.progress.stardate), log::path_str(place));
    kept_ = running != nullptr ? place : fs::path{};
    make_room(all, coming, goes);
    return kept();
}

// One game more than there are places for: it becomes a backup.
void Keeping::make_room(const std::vector<SavedState>& all, const SavedState& coming,
                        std::vector<Superseded>& goes) const {
    const fs::path dir = coming.file.parent_path();
    std::vector<KeptGame> games = by_game(all, coming);
    if (games.size() + 1 > kKeptGames) {
        const std::size_t too_many = games.size() + 1 - kKeptGames;
        std::erase_if(games, [&](const KeptGame& g) { return !g.broken && g.game == running_; });
        look_when_played(dir, games);
        std::ranges::sort(games, {}, [](const KeptGame& g) {
            return std::tuple{!g.broken, !young(g.furthest), g.played, g.furthest};
        });
        for (std::size_t i = 0; i < std::min(too_many, games.size()); ++i) {
            for (const SavedState& k : games[i].files) {
                goes.push_back({.file = k.file, .stamp = k.written.time, .backup = true});
            }
        }
    }
}

fs::path next_kept_file(const fs::path& dir) {
    return free_place(dir, save::kRemakeSuffix);
}

fs::path Keeping::keep_running(const fs::path& dir, const save::SaveFile& game, std::string& problem) {
    const fs::path place = next_kept_file(dir);
    problem = place.empty() ? "no free number" : write_game_save(session_, game, place);
    if (!problem.empty()) {
        return {};
    }
    std::error_code ec;
    if (const SavedState back = look_at(place); !back.known || back.progress != now_ || back.game != running_) {
        problem = "the copy cannot be read back";
        fs::remove(place, ec);
        session_.own_files->files.erase(place);
        return {};
    }
    // It has a place whatever else is there; of the other states of this game only the ends of their ways stay.
    const std::vector<SavedState> all = kept_games(dir);
    std::vector<const SavedState*> states;
    for (const SavedState& k : all) {
        if (k.known && k.game == running_ && same_format(k.file, place)) {
            states.push_back(&k);
        }
    }
    const std::vector<const SavedState*> stay = ways_that_stay(states, nullptr);
    std::vector<Superseded> goes;
    SavedState coming{.file = place, .game = running_, .progress = now_};
    for (const SavedState* k : states) {
        if (k->file != place && std::ranges::find(stay, k) == stay.end()) {
            goes.push_back({.file = k->file, .stamp = k->written.time});
        }
    }
    make_room(all, coming, goes);
    superseded_.insert(superseded_.end(), goes.begin(), goes.end());
    OPENMOO2_LOG_INFO("app", "the running game of stardate {} is kept as {}", date_text(now_.stardate),
                      log::path_str(place));
    return place;
}

void Keeping::written() {
    note_replaced();
    for (const Superseded& s : std::exchange(superseded_, {})) {
        std::error_code ec;
        if (fs::last_write_time(s.file, ec) != s.stamp || ec) {
            continue;  // another program has used the number for something else meanwhile
        }
        if (same_file(s.file, session_.own_files->spared)) {
            continue;  // the player is about to load it; it goes another time
        }
        if (s.backup && !keep_as_backup(s.file, session_.own_files->spared)) {
            continue;  // tried again the next time
        }
        if (remove_kept(s.file)) {
            session_.own_files->files.erase(s.file);  // another state may get this number
        }
    }
}

bool same_file(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    return !a.empty() && !b.empty() && (a == b || fs::equivalent(a, b, ec));
}

bool keep_as_backup(const fs::path& file, const fs::path& spared) {
    std::error_code ec;
    const auto content = read_file_bytes(file, save::kRemakeMaxFileSize);
    const auto sidecar = read_file_text(save::sidecar_path(file), save::kMaxSidecarFile);
    if (!content || (!sidecar && sidecar.error().why != ReadError::Why::missing)) {
        OPENMOO2_LOG_WARN("app", "{} cannot be read, so no backup of it is made", log::path_str(file));
        return false;
    }
    const auto backup_of = [&file](int n) {
        fs::path out = file;
        out += n == 1 ? std::string{kBackupSuffix} : std::format("{}-{}", kBackupSuffix, n);
        return std::pair{out, save::sidecar_path(out)};  // the companion as the writer names it (#2244)
    };
    const auto keep_as = [&](const fs::path& place) {
        // `place` may be an older backup: it stays whole with its companion file when this one cannot be made (#1532).
        if (const std::string problem = save::replace_save_files(place, *content, sidecar ? &*sidecar : nullptr);
            !problem.empty()) {
            OPENMOO2_LOG_WARN("app", "no backup of {} can be made: {}", log::path_str(file), problem);
            return false;
        }
        fs::last_write_time(place, fs::last_write_time(file, ec), ec);
        OPENMOO2_LOG_INFO("app", "{} has a backup now: {}", log::path_str(file), log::path_str(place));
        return true;
    };
    for (int n = 1; n <= kMostBackups; ++n) {
        const auto [place, beside] = backup_of(n);
        const auto there = read_file_bytes(place, save::kRemakeMaxFileSize);
        const auto sidecar_there = read_file_text(beside, save::kMaxSidecarFile);
        const auto missing = [](const auto& read) { return !read && read.error().why == ReadError::Why::missing; };
        if (there && *there == *content &&
            (sidecar ? sidecar_there && *sidecar_there == *sidecar : missing(sidecar_there))) {
            return true;  // kept already
        }
        if (missing(there) && missing(sidecar_there)) {
            return keep_as(place);
        }
    }
    // All names are taken: the oldest makes room, never the first one, which may be another game of an older version.
    int oldest = 0;
    for (int n = 2; n <= kMostBackups; ++n) {
        const fs::path place = backup_of(n).first;
        if (fs::is_regular_file(place, ec) && !same_file(place, spared) &&
            (oldest == 0 || latest(written_at(place)) < latest(written_at(backup_of(oldest).first)))) {
            oldest = n;
        }
    }
    if (oldest == 0) {
        OPENMOO2_LOG_WARN("app", "there is no free name for a backup of {}", log::path_str(file));
        return false;
    }
    const fs::path place = backup_of(oldest).first;
    OPENMOO2_LOG_WARN("app", "{} backups of one file are the most: {} makes room", kMostBackups, log::path_str(place));
    return keep_as(place);
}

std::vector<fs::path> kept_files(const fs::path& dir) {
    std::vector<std::pair<fs::file_time_type, fs::path>> kept;
    std::vector<std::pair<fs::file_time_type, fs::path>> backups;
    for (const fs::path& file : files_in(dir)) {
        std::error_code ec;
        if (is_kept_game(file)) {
            kept.emplace_back(fs::last_write_time(file, ec), file);
        } else if (save::is_backup(file) && content::to_upper_ascii(content::to_utf8(file.stem().extension())) !=
                                                content::to_upper_ascii(save::kSidecarSuffix)) {
            backups.emplace_back(fs::last_write_time(file, ec), file);
        }
    }
    std::vector<fs::path> out;
    for (auto* files : {&kept, &backups}) {
        std::ranges::sort(*files, std::ranges::greater{});
        for (auto& [time, file] : *files) {
            out.push_back(std::move(file));
        }
    }
    return out;
}

// ---- Continue ----

namespace {

// "<game>:<state>:<state>...": what an answer covers; the game as the start of a hash, so no name stands in the
// settings, a state as the time of its file, in the units of the file system, and its date in the game. Of a damaged
// file only the time is known.
constexpr std::string_view kDamaged = "0";  // in the place of the game: nobody knows whose it is

std::string stamp_text(const WrittenAt& at) {
    return std::format(":{}", static_cast<std::int64_t>(at.time.time_since_epoch().count()));
}

std::string stamp_text(const SavedState& state) {
    return std::format("{}-{}", stamp_text(state.written), state.progress.stardate);
}

std::string mark_of(const GameIdentity& game) {
    Sha256 sha;
    for (const auto& [x, y] : game.stars) {
        sha.update(std::format("{} {}\n", x, y));
    }
    for (const auto& [ruler, race] : game.empires) {
        sha.update(std::format("{}\n{}\n", ruler, race));
    }
    sha.update(game.campaign);
    constexpr std::size_t kLetters = 16;
    return to_hex(sha.finish()).substr(0, kLetters);
}

std::vector<std::string_view> parts_of(std::string_view text, char between) {
    std::vector<std::string_view> out;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find(between), text.size());
        if (end > 0) {
            out.push_back(text.substr(0, end));
        }
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return out;
}

// Whether an answer covers this very state: `game` = mark_of() or kDamaged. A state written later has another time.
// `stamp` = stamp_text().
bool answered(std::string_view answers, std::string_view game, std::string_view stamp) {
    stamp.remove_prefix(1);
    return std::ranges::any_of(parts_of(answers, ' '), [&](std::string_view mark) {
        const auto parts = parts_of(mark, ':');
        return parts.size() > 1 && parts.front() == game &&
               std::ranges::find(parts.begin() + 1, parts.end(), stamp) != parts.end();
    });
}
bool answered(const Session& session, std::string_view now, const SavedState& state) {
    const std::string game = mark_of(state.game), stamp = stamp_text(state);
    return answered(session.options.declined_states, game, stamp) || answered(now, game, stamp) ||
           answered(session.options.declined_states, state.old_mark, stamp);
}

bool either_format(const fs::path& file) {
    return same_format(file, "a.GAM") || same_format(file, "a.omsave");
}

}  // namespace

// What the program writes by itself: Continue asks about it whichever game it is.
static bool is_automatic(const fs::path& file) {
    const std::string stem = content::to_upper_ascii(content::to_utf8(file.stem()));
    return stem == kErrorSaveName || stem.starts_with("AUTOSAVE") || stem == kClosedSaveName || stem == "SAVE10";
}

std::string no_to(const fs::path& file, const fs::path& chosen) {
    const SavedState state = look_at(file);
    std::vector<SavedState> older;
    for (const fs::path& other : files_in(file.parent_path())) {
        if (other == file || other == chosen || !either_format(other)) {
            continue;
        }
        if (const SavedState s = look_at(other); s.known && s.game == state.game && surely_older(s, state)) {
            older.push_back(s);
        }
    }
    std::ranges::sort(older, std::ranges::greater{},
                      [](const SavedState& s) { return s.written.time; });  // with_declined keeps the first ones
    std::string out = mark_of(state.game) + stamp_text(state);
    for (const SavedState& s : older) {
        out += stamp_text(s);
    }
    return out;
}

std::string seen_damaged(const fs::path& file) {
    return std::string{kDamaged} + stamp_text(written_at(file));
}

std::string answer_about(std::string_view what, const fs::path& file) {
    return std::string{what} + stamp_text(written_at(file));
}

bool answered_about(const Session& session, std::string_view answers, std::string_view what, const fs::path& file) {
    const std::string stamp = stamp_text(written_at(file));
    return answered(session.options.declined_states, what, stamp) || answered(answers, what, stamp);
}

bool on_the_way_to(const fs::path& file, const fs::path& further) {
    SavedState a = look_at(file);
    const SavedState b = look_at(further);
    // The kept games hold both sides of the end of a map; who goes on wants the last one.
    if ((a.result.empty() && !b.result.empty()) || (a.result == sim::kMissionWon && b.plays_on)) {
        a.result = b.result;
    }
    return a.known && b.known && a.game == b.game && on_the_way(a, b);
}

std::string settled_by(const Session& session, const fs::path& file, bool named) {
    const SavedState state = look_at(file);
    std::string others, own;
    if (named) {
        own = state.known ? mark_of(state.game) + stamp_text(state) : seen_damaged(file);
    }
    if (same_file(file.parent_path(), session.save_dir)) {
        for (const fs::path& other : files_in(file.parent_path())) {
            if (other == file || !either_format(other)) {
                continue;
            }
            const SavedState s = look_at(other);
            const bool older = surely_older(s.written, state.written) || surely_older(s, state);
            if (!s.known) {  // also one that is only held just now: it is no newer when it is free again
                others = older && is_automatic(other) ? add_answers(others, seen_damaged(other)) : others;
            } else if (!named) {
                continue;
            } else if (state.known && s.game == state.game) {
                if (on_the_way(s, state) || (older && s.progress <= state.progress)) {  // a further one is still asked
                    own += stamp_text(s);
                }
            } else if (older && is_automatic(other)) {
                others = add_answers(others, mark_of(s.game) + stamp_text(s));
            }
        }
    }
    return add_answers(others, own);  // his own game last: the first ones go when there are too many
}

std::string seen_by_loading(const Session& session, const fs::path& file) {
    return written_at(file).clock == WrittenAt::Clock::right ? std::string{}  // the next save is surely later
                                                             : settled_by(session, file);
}

// The name of an answer that a kept state is the older one, for it had to make room for just this save.
static std::string replaced_mark(const SavedState& by) {
    constexpr std::size_t kLetters = 16;
    Sha256 sha;
    sha.update("replaced by " + mark_of(by.game) + stamp_text(by));
    return to_hex(sha.finish()).substr(0, kLetters);
}

void Keeping::note_replaced() {
    const SavedState by{.file = target_, .written = written_at(target_), .game = running_, .progress = now_};
    const fs::path kept = std::exchange(kept_, {});
    if (kept.empty() || session_.program_is_classic() || surely_older(written_at(kept), by.written)) {
        return;  // the times say it
    }
    OPENMOO2_LOG_INFO("app",
                      "{} is older than {}, which took its place, though its time is not: the clock was put back",
                      log::path_str(kept), log::path_str(target_));
    const std::string known = answer_about(replaced_mark(by), kept);
    OwnFiles& own = *session_.own_files;
    own.declined = add_answers(own.declined, known);  // the next turn remembers it with his answers
    if (session_.remember_options) {                  // and if there is none, this does
        GameOptions now = session_.options;
        now.declined_states = with_declined(now.declined_states, known);
        session_.remember_options(now);
    }
}

NewerStates newer_states(const Session& session, const fs::path& chosen, std::string_view answers) {
    NewerStates out;
    const SavedState mine = chosen.empty() ? SavedState{} : look_at(chosen);
    struct Later {
        bool surely = false;  // else nobody knows: another clock, or the same time
        WrittenAt at{};
        fs::path file{};
        GameProgress progress{};  // only looked up where two have the same time
    };
    std::vector<Later> later;
    for (const fs::path& file : files_in(session.save_dir)) {
        if (file == chosen || !either_format(file)) {
            continue;
        }
        const WrittenAt at = written_at(file);
        if (chosen.empty() || !surely_older(at, mine.written)) {
            later.push_back({chosen.empty() || surely_older(mine.written, at), at, file});
        }
    }
    for (Later& l : later) {
        if (std::ranges::count(later, l.at.time, [](const Later& other) { return other.at.time; }) > 1) {
            l.progress = look_at(l.file).progress;
        }
    }
    std::ranges::sort(later, std::ranges::greater{},
                      [](const Later& l) { return std::tuple{l.surely, l.at.time, l.progress, l.file}; });
    WrittenAt offered{};  // of `newest`
    for (const auto& [surely, at, file, progress] : later) {
        // Behind the one that is offered only what is held and may be newer still counts: it is told before the
        // question, for a YES would end at it (#2076).
        if (out.newest && (out.held || !is_automatic(file) || surely_older(at, offered))) {
            continue;
        }
        const std::string stem = content::to_upper_ascii(content::to_utf8(file.stem()));
        const bool rescued = stem == kErrorSaveName;
        const bool automatic = is_automatic(file);
        std::optional<save::LoadedSave> save;  // read once: another program may hold it a moment later (#2904)
        const SaveSlot slot = read_save_slot(file, kAutoSaveSlot, names_shown(session), &save);
        if (slot.state != SlotState::ready || !save) {
            const bool held = slot.trouble == SaveTrouble::held;
            if (automatic && slot.state == SlotState::damaged &&
                (held ? !out.held : out.unreadable.empty() && !out.newest) &&
                !answered(session.options.declined_states, kDamaged, stamp_text(at)) &&
                !answered(answers, kDamaged, stamp_text(at))) {
                out.unreadable = file;
                out.held = held;
            }
            continue;  // whose game another one is nobody can say
        }
        if (out.newest) {
            continue;
        }
        const SavedState state = state_of(file, *save);
        const bool same = mine.known && state.game == mine.game;
        const bool nothing_new =
            same && !rescued &&
            (on_the_way(state, mine) ||
             // Written at the same TURN; without all orders on_the_way() cannot tell.
             (same_playing(state, mine) && state.progress == mine.progress && state.orders == mine.orders));
        // The save to be opened took its place, so it is older whatever the clock said (note_replaced).
        const bool replaced = same && is_kept_game(file) && answered_about(session, answers, replaced_mark(mine), file);
        if (!state.known || (!same && !automatic) || nothing_new || (same && surely_older(state, mine)) || replaced ||
            answered(session, answers, state)) {
            continue;
        }
        using Kind = NewerState::Kind;
        const Kind kind = rescued                          ? Kind::after_error
                          : !mine.known                    ? Kind::alone
                          : !same                          ? Kind::other_game
                          : state.progress > mine.progress ? Kind::further
                                                           : Kind::same_game;
        const auto chosen_save = mine.known ? std::optional{look_into_save(chosen)} : std::nullopt;
        out.newest =
            NewerState{.kind = kind,
                       .state = {.file = file,
                                 .progress = state.progress,
                                 .chosen = mine.progress,
                                 .chosen_file = chosen,
                                 .campaign = !state.game.campaign.empty(),
                                 .other_branch = same && other_branch(state, mine)},
                       .same = same,
                       .last = surely && std::ranges::all_of(later,
                                                             [&, its_time = at](const Later& other) {
                                                                 return other.file == state.file ||
                                                                        surely_older(other.at, its_time);
                                                             }),
                       .ruler = ruler_of(session, *save),
                       .chosen_ruler = chosen_save && *chosen_save ? ruler_of(session, **chosen_save) : std::string{}};
        offered = at;
    }
    return out;
}

std::optional<FurtherState> further_state(const Session& session, const fs::path& chosen, std::string_view answers) {
    const SavedState mine = look_at(chosen);
    if (!mine.known) {
        return std::nullopt;
    }
    std::vector<SavedState> further;
    for (const fs::path& file : files_in(chosen.parent_path())) {
        const std::string stem = content::to_upper_ascii(content::to_utf8(file.stem()));
        if (file == chosen || !same_format(file, chosen) ||
            !(is_kept_game(file) || stem.starts_with("AUTOSAVE") || stem == kClosedSaveName || stem == kErrorSaveName ||
              stem == "SAVE10")) {
            continue;
        }
        if (SavedState other = look_at(file); other.known && other.game == mine.game &&
                                              other.progress > mine.progress && !answered(session, answers, other)) {
            further.push_back(std::move(other));
        }
    }
    if (further.empty()) {
        return std::nullopt;
    }
    // The one written last, not the furthest: that may be a dead end he has given up.
    const SavedState& best = *std::ranges::max_element(
        further, {}, [](const SavedState& k) { return std::pair{k.written.time, k.progress}; });
    return FurtherState{.file = best.file,
                        .progress = best.progress,
                        .chosen = mine.progress,
                        .chosen_file = chosen,
                        .campaign = !mine.game.campaign.empty(),
                        .other_branch = other_branch(best, mine)};
}

// `remembered` with `answers`: one entry for each name, the newest last and its new times first, `most_times` at most.
static std::vector<std::string> joined(std::string_view remembered, std::string_view answers, std::size_t most_times) {
    std::vector<std::string> marks;
    for (const std::string_view mark : parts_of(remembered, ' ')) {
        if (parts_of(mark, ':').size() > 1) {  // a damaged one without a time says nothing
            marks.emplace_back(mark);
        }
    }
    for (const std::string_view mark : parts_of(answers, ' ')) {
        std::vector<std::string_view> parts = parts_of(mark, ':');
        std::string old;
        if (const auto at = std::ranges::find_if(
                marks, [&](const std::string& m) { return parts_of(m, ':').front() == parts.front(); });
            at != marks.end()) {
            old = std::move(*at);
            marks.erase(at);
        }
        for (const std::string_view part : parts_of(old, ':') | std::views::drop(1)) {
            if (std::ranges::find(parts, part) == parts.end()) {
                parts.push_back(part);
            }
        }
        std::string out{parts.front()};
        for (std::size_t i = 1; i < parts.size() && i <= most_times; ++i) {
            out += std::format(":{}", parts[i]);
        }
        marks.push_back(std::move(out));
    }
    return marks;
}

static std::string in_one_line(const std::vector<std::string>& marks) {
    std::string out;
    for (const std::string& mark : marks) {
        out += out.empty() ? "" : " ";
        out += mark;
    }
    return out;
}

// Whether an entry is about a game: its times carry a stardate behind a '-' (stamp_text). Runs and damaged files have
// the time alone, which may itself be negative.
static bool of_game(std::string_view mark) {
    return std::ranges::any_of(parts_of(mark, ':') | std::views::drop(1),
                               [](std::string_view time) { return time.find('-', 1) != std::string_view::npos; });
}

std::string add_answers(std::string_view answers, std::string_view more) {
    return in_one_line(joined(answers, more, std::numeric_limits<std::size_t>::max()));
}

std::string with_declined(std::string_view remembered, std::string_view answers) {
    constexpr std::size_t kMostTimes = 100;                 // of one game
    constexpr std::size_t kMostOthers = 2 * kMostRuns + 1;  // each run: itself and what it goes before; damaged files
    std::vector<std::string> marks = joined(remembered, answers, kMostTimes);
    // Games and runs have places of their own (#2305); of each the oldest entries go.
    std::size_t games = 0, others = 0;
    for (std::size_t i = marks.size(); i-- > 0;) {
        const bool game = of_game(marks[i]);
        if (++(game ? games : others) > (game ? kKeptGames : kMostOthers)) {
            marks.erase(marks.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
    // The settings file takes only so much: the longest entry gives up its oldest time.
    std::string out = in_one_line(marks);
    while (out.size() > kMostDeclinedText) {
        const auto longest = std::ranges::max_element(marks, {}, &std::string::size);
        if (const std::size_t last = longest->rfind(':'); last != longest->find(':')) {
            longest->erase(last);
        } else {
            marks.erase(longest);  // only a damaged one is that long with a single time
        }
        out = in_one_line(marks);
    }
    return out;
}

}  // namespace openmoo2::app
