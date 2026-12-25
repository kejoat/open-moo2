// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Keeping what stands in the way of a save (kept_games.hpp, docs/design/kept-games.md).
#include "openmoo2/app/kept_games.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <format>
#include <span>
#include <system_error>
#include <thread>
#include <tuple>
#include <utility>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/seats.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;
namespace {

constexpr std::string_view kOriginalSuffix = ".GAM";
constexpr std::uint16_t kFirstStardate = 35000;
constexpr int kMostNumbers = 99;  // more than two for each game: a file that is held may stay for a while
constexpr int kMostBackups = 10;  // of one file that is no save

// The run of the campaign a save belongs to.
std::optional<campaign::Run> run_of(const save::Sidecar* sidecar) {
    if (sidecar == nullptr || sidecar->campaign_run.empty()) {
        return std::nullopt;
    }
    auto run = campaign::parse_run(sidecar->campaign_run);
    return run ? std::optional{std::move(*run)} : std::nullopt;
}

GameIdentity identity_of(const save::SaveFile& save, const campaign::Run* run) {
    GameIdentity out;
    if (run != nullptr) {
        out.campaign = std::format("{} {}", run->campaign, run->seed);
        return out;
    }
    for (std::size_t i = 0; i < std::min<std::size_t>(save.star_count, save.stars.size()); ++i) {
        out.stars.emplace_back(save.stars[i].x, save.stars[i].y);
    }
    for (std::size_t i = 0; i < std::min<std::size_t>(save.player_count, save.players.size()); ++i) {
        out.empires.emplace_back(save.players[i].leader, save.players[i].race);
    }
    return out;
}

GameProgress progress_of(const save::SaveFile& save, const campaign::Run* run) {
    GameProgress out{.stardate = save.header.stardate_x10};
    if (run != nullptr) {
        out.maps = static_cast<std::int64_t>(run->results.size());
        out.attempt = run->attempts;
    }
    return out;
}

// The automatic save the original writes as soon as a new game is made (#990): no name, the first date.
bool nobody_played(const save::SaveFile& save) {
    return save.header.description.empty() && save.header.stardate_x10 == kFirstStardate;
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

// The ruler of the person whose game it is, UTF-8.
std::string ruler_of(const Session& session, const save::SaveFile& save) {
    const auto seats = save::living_seats(save);
    const std::size_t empire = seats.empty() ? 0 : seats.front().empire;
    return empire < save.players.size() ? data_name(session, save.players[empire].leader) : std::string{};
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

// Writes a file under a name that is free. It cannot take its place while a virus scanner looks at what has just been
// written, so that is tried again for a moment.
std::optional<FileProblem> write_new_file(const fs::path& file, std::span<const std::uint8_t> bytes) {
    constexpr std::chrono::milliseconds kPause{50};
    const auto until = std::chrono::steady_clock::now() + kPatience;
    auto problem = openmoo2::replace_file(file, bytes);
    while (problem == FileProblem::replace && std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(kPause);
        problem = openmoo2::replace_file(file, bytes);
    }
    return problem;
}

// The number of a kept game; 0 = the name of something else. In any letter case.
int kept_number(const fs::path& file) {
    const std::string name = content::to_upper_ascii(content::to_utf8(file.stem()));
    const std::string ending = content::to_upper_ascii(content::to_utf8(file.extension()));
    int number = 0;
    if (!name.starts_with(kKeptName) || (ending != content::to_upper_ascii(save::kRemakeSuffix) && ending != ".GAM")) {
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

// A save and what it holds.
struct Kept {
    fs::path file;
    fs::file_time_type stamp{};   // of the file
    fs::file_time_type played{};  // the same, but never later than now: a clock that was wrong once
    bool known = false;           // it could be read, and somebody is still in the game
    bool broken = false;          // it is no save any more, or a game that is over
    GameIdentity game{};
    GameProgress progress{};
};
fs::file_time_type not_later_than_now(fs::file_time_type stamp) {
    return std::min(stamp, fs::file_time_type::clock::now());
}
Kept look_at(const fs::path& file) {
    std::error_code ec;
    Kept out{.file = file, .stamp = fs::last_write_time(file, ec)};
    out.played = not_later_than_now(out.stamp);
    const log::Quiet quiet;  // a look at it is no loading
    const auto save = save::load_save_with_sidecar(file);
    if (save && is_save(*save)) {
        const save::Sidecar* sidecar = save->sidecar ? &*save->sidecar : nullptr;
        out.known = !nobody_left(save->save);
        out.broken = !out.known;
        out.game = game_identity(save->save, sidecar);
        out.progress = game_progress(save->save, sidecar);
    } else {  // not one that only cannot be read now, or only by this program
        using Code = save::SaveErrorCode;
        out.broken = save || (save.error().code != Code::held && save.error().code != Code::io &&
                              save.error().code != Code::newer_program);
    }
    return out;
}
std::vector<Kept> kept_games(const fs::path& dir) {
    std::vector<Kept> out;
    for (const fs::path& file : files_in(dir)) {
        if (kept_number(file) != 0) {
            out.push_back(look_at(file));
        }
    }
    return out;
}

// Which states of one game stay: all but those that a later one has caught up with, written later and at least as far.
// So a dead end stays, the way he plays now, and what he left last; a look at some old saves takes none of them away.
// Above kStatesOfGame the least far goes, never the latest.
std::vector<const Kept*> states_that_stay(std::vector<const Kept*> states) {
    // The latest first; of the same time the less far first, so that neither has caught up with the other.
    std::ranges::sort(states, [](const Kept* a, const Kept* b) {
        return a->played != b->played ? a->played > b->played : a->progress < b->progress;
    });
    std::vector<const Kept*> out;  // each further than the one before it
    for (const Kept* k : states) {
        if (out.empty() || k->progress > out.back()->progress) {
            out.push_back(k);
        }
    }
    if (out.size() > kStatesOfGame) {
        out.erase(out.begin() + 1, out.begin() + static_cast<std::ptrdiff_t>(out.size() - kStatesOfGame + 1));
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
        if (name.starts_with(kKeptName)) {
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
        if (const auto problem = write_new_file(sidecar, bytes_of(*content.sidecar))) {
            return give_up(file_problem_text(*problem, content.sidecar->size()));
        }
        written.push_back(sidecar);
    }
    if (const auto problem = write_new_file(to, content.save)) {
        return give_up(file_problem_text(*problem, content.save.size()));
    }
    written.insert(written.begin(), to);  // the save goes first, so no other end leaves one without its sidecar
    if (!holds(to, content, kPatience)) {
        return give_up("the copy is not complete");
    }
    if (const auto stamp = fs::last_write_time(from, ec); !ec) {  // the list shows when it was played
        fs::last_write_time(to, not_later_than_now(stamp), ec);
    }
    return {};
}

// Takes a kept game away; false when it had to stay.
bool remove_kept(const fs::path& file) {
    std::error_code ec;
    if (fs::remove(file, ec); ec) {
        OPENMOO2_LOG_INFO("app", "{} is not needed any more and cannot be removed now: {}", log::path_str(file),
                          ec.message());
        return false;
    }
    fs::remove(save::sidecar_path(file), ec);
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
    std::vector<Kept> files{};
};
// The kept games but that of `coming`. A file that is held just now counts for none and never goes.
std::vector<KeptGame> by_game(const std::vector<Kept>& all, const Kept& coming) {
    std::vector<KeptGame> out;
    for (const Kept& k : all) {
        if (k.broken) {
            out.push_back({.broken = true, .played = k.played, .files = {k}});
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
        const Kept save = look_at(file);
        for (KeptGame& g : games) {
            if (save.known && !g.broken && save.game == g.game) {
                g.played = std::max(g.played, save.played);
            }
        }
    }
}

// "3520.0" without the units of the data, for the log.
std::string date_text(std::uint16_t stardate_x10) {
    return std::format("{}.{}", stardate_x10 / 10, stardate_x10 % 10);
}

}  // namespace

GameIdentity game_identity(const save::SaveFile& save, const save::Sidecar* sidecar) {
    const auto run = run_of(sidecar);
    return identity_of(save, run ? &*run : nullptr);
}

GameProgress game_progress(const save::SaveFile& save, const save::Sidecar* sidecar) {
    const auto run = run_of(sidecar);
    return progress_of(save, run ? &*run : nullptr);
}

GameIdentity game_of(const Session& session, const save::SaveFile& written) {
    return identity_of(written, session.campaign ? &session.campaign->run : nullptr);
}

GameProgress running_progress(const Session& session, const save::SaveFile& written) {
    return progress_of(written, session.campaign ? &session.campaign->run : nullptr);
}

bool is_kept_game(const fs::path& file) {
    return kept_number(file) != 0;
}

Keeping::Keeping(const Session& session, SaveWriter who, const save::SaveFile& game)
    : session_(session),
      who_(who),
      classic_(session.game_mode == save::SidecarMode::classic),
      running_(game_of(session, game)),
      now_(running_progress(session, game)) {}

bool Keeping::make_way(const fs::path& file) {
    OwnFiles& own = *session_.own_files;
    own.in_the_way = {};
    std::error_code ec;
    const fs::file_type there = fs::status(file, ec).type();
    if (!session_.save || there == fs::file_type::not_found || there == fs::file_type::directory) {
        return true;  // over a folder nothing is written anyway
    }
    // Byte for byte what the session wrote or loaded: nothing to take apart (#580). Anything else, and any doubt,
    // takes the whole check.
    if (const auto known = own.files.find(file); known != own.files.end() && known->second.game == running_ &&
                                                 (classic_ || known->second.progress <= now_) &&
                                                 holds(file, known->second.content)) {
        OPENMOO2_LOG_DEBUG("app", "{} holds what this game left there: nothing to check", log::path_str(file));
        own.waited_for.erase(file);
        return true;
    }
    ++own.full_checks;
    OPENMOO2_LOG_DEBUG("app", "{} is read to see whose game it holds", log::path_str(file));
    // A saving that did not end: its right sidecar comes to its place (#992).
    const bool settled = save::settle_sidecar(file).in_place;
    std::optional<save::SaveContent> content;
    const auto old = [&] {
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
        if (keep_unknown_file(file) || who_ == SaveWriter::confirmed) {
            return true;
        }
        own.in_the_way = {.why = InTheWay::Why::no_copy, .file = file};
        return classic_ && who_ == SaveWriter::player;
    }
    const save::Sidecar* sidecar = old->sidecar ? &*old->sidecar : nullptr;
    const GameIdentity game = game_identity(old->save, sidecar);
    const GameProgress progress = game_progress(old->save, sidecar);
    if (game == running_) {
        // Written after the state this game was loaded from: another way of the same game, however far it is.
        const bool other_way = own.loaded_at && fs::last_write_time(file, ec) >= *own.loaded_at;
        if (classic_ || (progress <= now_ && !other_way)) {
            return true;
        }
    } else if (nobody_played(old->save)) {
        return true;
    }
    if (nobody_left(old->save)) {
        return true;
    }
    own.in_the_way = {.why = InTheWay::Why::no_copy,
                      .file = file,
                      .same_game = game == running_,
                      .ruler = ruler_of(session_, old->save),
                      .stardate = progress.stardate};
    if (keep(file, *content, game, progress)) {
        own.in_the_way = {};
        return true;
    }
    OPENMOO2_LOG_WARN("app", "{} holds {} of stardate {} that is not kept", log::path_str(file),
                      game == running_ ? "another state of this game" : "another game", date_text(progress.stardate));
    // The player has said yes, or he writes over it as in the original.
    return who_ == SaveWriter::confirmed || (classic_ && who_ == SaveWriter::player);
}

// The state in `file` and the kept ones of its game: see states_that_stay.
bool Keeping::keep(const fs::path& file, const save::SaveContent& content, const GameIdentity& game,
                   const GameProgress& progress) {
    OwnFiles& own = *session_.own_files;
    const fs::path dir = file.parent_path();
    const std::vector<Kept> all = kept_games(dir);
    std::error_code ec;
    const fs::file_time_type stamp = fs::last_write_time(file, ec);
    const Kept coming{.file = file,
                      .stamp = stamp,
                      .played = not_later_than_now(stamp),
                      .known = true,
                      .game = game,
                      .progress = progress};
    std::vector<const Kept*> states;
    bool there = false;  // this very state is kept: a saving did not end, or did not work
    for (const Kept& k : all) {
        if (k.known && k.game == game && same_format(k.file, file)) {
            states.push_back(&k);
            there = there || (k.progress == progress && k.stamp >= stamp && holds(k.file, content));
        }
    }
    if (!there) {
        states.push_back(&coming);
    }
    const std::vector<const Kept*> stay = states_that_stay(states);
    const auto stays = [&stay](const Kept* k) { return std::ranges::find(stay, k) != stay.end(); };
    // Only when this has worked: else the state that comes may be written over without a copy of it.
    std::vector<Kept> goes;
    for (const Kept* k : states) {
        if (k != &coming && !stays(k)) {
            goes.push_back(*k);
        }
    }
    const auto kept = [&] {
        superseded_.reserve(superseded_.size() + goes.size());
        for (const Kept& k : goes) {
            superseded_.emplace_back(k.file, k.stamp);
        }
        return true;
    };
    if (there) {
        return kept();
    }
    if (!stays(&coming)) {
        if (who_ == SaveWriter::player && !(game == running_)) {  // it has a name somebody gave it
            own.in_the_way.why = InTheWay::Why::further_kept;
            own.in_the_way.kept_stardate = stay.back()->progress.stardate;
            return false;
        }
        OPENMOO2_LOG_INFO("app", "{}: a later kept state of its game has got as far, not kept", log::path_str(file));
        return kept();
    }
    const fs::path place = free_place(dir, file.extension());
    if (const std::string why = place.empty() ? "no free number" : copy_to(content, file, place); !why.empty()) {
        OPENMOO2_LOG_WARN("app", "{} cannot be kept as {}: {}", log::path_str(file), log::path_str(place), why);
        return false;
    }
    OPENMOO2_LOG_INFO("app", "{} holds {} of stardate {}: kept as {}", log::path_str(file),
                      game == running_ ? "another state of this game" : "another game", date_text(progress.stardate),
                      log::path_str(place));
    // One game more than there are places for.
    std::vector<KeptGame> games = by_game(all, coming);
    if (games.size() + 1 > kKeptGames) {
        const std::size_t too_many = games.size() + 1 - kKeptGames;
        std::erase_if(games, [&](const KeptGame& g) { return !g.broken && g.game == running_; });
        look_when_played(dir, games);
        std::ranges::sort(games, {}, [](const KeptGame& g) {
            return std::tuple{!g.broken, !young(g.furthest), g.played, g.furthest};
        });
        for (std::size_t i = 0; i < std::min(too_many, games.size()); ++i) {
            goes.insert(goes.end(), games[i].files.begin(), games[i].files.end());
        }
    }
    return kept();
}

void Keeping::written() {
    for (const auto& [file, stamp] : std::exchange(superseded_, {})) {
        std::error_code ec;
        if (fs::last_write_time(file, ec) != stamp || ec) {
            continue;  // another program has used the number for something else meanwhile
        }
        if (remove_kept(file)) {
            session_.own_files->files.erase(file);  // another state may get this number
        }
    }
}

bool keep_unknown_file(const fs::path& file) {
    std::error_code ec;
    const auto content = read_file_bytes(file, save::kRemakeMaxFileSize);
    const auto sidecar = read_file_text(save::sidecar_path(file), save::kMaxSidecarFile);
    if (!content || (!sidecar && sidecar.error().why != ReadError::Why::missing)) {
        OPENMOO2_LOG_WARN("app", "{} is no save, and it cannot be read to be kept", log::path_str(file));
        return false;
    }
    const auto backup = [](const fs::path& of, int n) {
        fs::path out = of;
        out += n == 1 ? std::string{kBackupSuffix} : std::format("{}-{}", kBackupSuffix, n);
        return out;
    };
    const auto backup_of = [&](int n) { return std::pair{backup(file, n), backup(save::sidecar_path(file), n)}; };
    const auto keep_as = [&](const fs::path& place, const fs::path& beside) {
        if (!sidecar) {
            fs::remove(beside, ec);
        }
        auto problem = sidecar ? write_new_file(beside, bytes_of(*sidecar)) : std::nullopt;
        if (!problem) {
            problem = write_new_file(place, *content);
        }
        if (problem) {
            fs::remove(beside, ec);
            OPENMOO2_LOG_WARN("app", "{} is no save, and it cannot be kept: {}", log::path_str(file),
                              file_problem_text(*problem, content->size()));
            return false;
        }
        fs::last_write_time(place, fs::last_write_time(file, ec), ec);
        OPENMOO2_LOG_INFO("app", "{} is no save: kept as {}", log::path_str(file), log::path_str(place));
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
            return keep_as(place, beside);
        }
    }
    // All names are taken: the oldest makes room, never the first one, which may be another game of an older version.
    int oldest = 0;
    for (int n = 2; n <= kMostBackups; ++n) {
        const fs::path place = backup_of(n).first;
        if (fs::is_regular_file(place, ec) &&
            (oldest == 0 || fs::last_write_time(place, ec) < fs::last_write_time(backup_of(oldest).first, ec))) {
            oldest = n;
        }
    }
    if (oldest == 0) {
        OPENMOO2_LOG_WARN("app", "{} is no save, and there is no free name for a copy", log::path_str(file));
        return false;
    }
    const auto [place, beside] = backup_of(oldest);
    OPENMOO2_LOG_WARN("app", "{} copies of files that were no save are the most: {} makes room", kMostBackups,
                      log::path_str(place));
    return keep_as(place, beside);
}

std::vector<fs::path> kept_files(const fs::path& dir) {
    std::vector<std::pair<fs::file_time_type, fs::path>> kept;
    std::vector<std::pair<fs::file_time_type, fs::path>> backups;
    for (const fs::path& file : files_in(dir)) {
        std::error_code ec;
        if (is_kept_game(file)) {
            kept.emplace_back(fs::last_write_time(file, ec), file);
        } else if (file.extension() == kBackupSuffix && file.stem().extension() != save::kSidecarSuffix) {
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

// "<game>:<time>"; the game as the start of a hash, so no name stands in the settings, the time in the units of the
// file system.
std::string declined_mark(const GameIdentity& game, fs::file_time_type stamp) {
    Sha256 sha;
    for (const auto& [x, y] : game.stars) {
        sha.update(std::format("{} {}\n", x, y));
    }
    for (const auto& [ruler, race] : game.empires) {
        sha.update(std::format("{}\n{}\n", ruler, race));
    }
    sha.update(game.campaign);
    constexpr std::size_t kLetters = 16;
    return std::format("{}:{}", to_hex(sha.finish()).substr(0, kLetters),
                       static_cast<std::int64_t>(stamp.time_since_epoch().count()));
}

std::vector<std::string_view> marks_in(std::string_view text) {
    std::vector<std::string_view> out;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find(' '), text.size());
        if (end > 0) {
            out.push_back(text.substr(0, end));
        }
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return out;
}

std::string_view game_of_mark(std::string_view mark) {
    return mark.substr(0, mark.find(':'));
}

// The time in a mark; nothing when it is none.
std::optional<std::int64_t> time_of_mark(std::string_view mark) {
    const std::size_t colon = mark.find(':');
    if (colon == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view digits = mark.substr(colon + 1);
    std::int64_t out = 0;
    const auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), out);
    return ec == std::errc{} && end == digits.data() + digits.size() ? std::optional{out} : std::nullopt;
}

}  // namespace

std::optional<FurtherState> further_state(const Session& session, const fs::path& chosen) {
    const Kept mine = look_at(chosen);
    if (!mine.known) {
        return std::nullopt;
    }
    std::vector<Kept> further;
    for (const fs::path& file : files_in(chosen.parent_path())) {
        const std::string stem = content::to_upper_ascii(content::to_utf8(file.stem()));
        if (file == chosen || !same_format(file, chosen) ||
            !(is_kept_game(file) || stem.starts_with("AUTOSAVE") || stem == kClosedSaveName || stem == "SAVE10")) {
            continue;
        }
        if (Kept other = look_at(file); other.known && other.game == mine.game && other.progress > mine.progress) {
            further.push_back(std::move(other));
        }
    }
    if (further.empty()) {
        return std::nullopt;
    }
    // The one written last, not the furthest: that may be a dead end he has given up.
    const Kept& best =
        *std::ranges::max_element(further, {}, [](const Kept& k) { return std::pair{k.played, k.progress}; });
    const std::string mark = declined_mark(best.game, best.stamp);
    for (const std::string_view m : marks_in(session.options.declined_states)) {
        if (const auto declined = time_of_mark(m);
            declined && game_of_mark(m) == game_of_mark(mark) && *declined >= best.stamp.time_since_epoch().count()) {
            OPENMOO2_LOG_DEBUG("app", "continue: the further state {} was declined before", log::path_str(best.file));
            return std::nullopt;
        }
    }
    return FurtherState{.file = best.file,
                        .progress = best.progress,
                        .chosen = mine.progress,
                        .campaign = !mine.game.campaign.empty(),
                        .mark = mark};
}

std::string with_declined(std::string_view remembered, std::string_view mark) {
    std::vector<std::string_view> marks = marks_in(remembered);
    std::erase_if(marks, [&](std::string_view m) { return game_of_mark(m) == game_of_mark(mark); });
    marks.push_back(mark);
    std::string out;
    for (std::size_t i = marks.size() - std::min(marks.size(), kKeptGames); i < marks.size(); ++i) {
        out += out.empty() ? "" : " ";
        out += marks[i];
    }
    return out;
}

}  // namespace openmoo2::app
