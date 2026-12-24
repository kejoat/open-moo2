// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/replay_player.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "game_inputs.hpp"
#include "job_memory.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/moved_settings.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kKeepEvery = 25;  // turns between two kept games, for jumping back
constexpr std::size_t kMostKept = 200;  // a very long recording is played again from the last of them

// Who recorded a game: "1.0.0 build 3f2a91c04d", or the version alone before builds had numbers (#943).
struct Recorder {
    std::string_view version{};
    std::string_view build{};
};
Recorder recorder_of(std::string_view text) {
    constexpr std::string_view kBuild = " build ";
    const std::size_t at = text.find(kBuild);
    return at == std::string_view::npos
               ? Recorder{.version = text}
               : Recorder{.version = text.substr(0, at), .build = text.substr(at + kBuild.size())};
}

bool is_turn(const ReplayEntry& e) {
    return e.kind == ReplayEntry::Kind::turn || e.kind == ReplayEntry::Kind::taken;
}

}  // namespace

// Opens a player on the running game's recording: a shadow session of its own that the record is played into.
Expected<std::unique_ptr<ReplayPlayer>, std::string> ReplayPlayer::open(const Session& running) {
    const ReplayRecord* record = running.replay.record();
    if (record == nullptr) {
        return Unexpected<std::string>{running.language == Language::german ? "Dieses Spiel wurde nicht aufgezeichnet."
                                                                            : "This game has not been recorded."};
    }
    return open(running, ReplayRecord{*record});
}

Expected<std::unique_ptr<ReplayPlayer>, std::string> ReplayPlayer::open(const Session& running, ReplayRecord record) {
    const bool german = running.language == Language::german;
    const auto refuse = [german](const char* en, const char* de) { return Unexpected<std::string>{german ? de : en}; };
    if (!running.rules || !running.files) {
        return refuse("The game data are not loaded.", "Die Spieldaten sind nicht geladen.");
    }
    const std::string own = full_version();
    const Recorder by = recorder_of(record.version);
    if (by.version != recorder_of(own).version) {
        return Unexpected<std::string>{std::format(
            "{} {}{} {}.", german ? "Die Aufzeichnung stammt von Version" : "The recording was made by version",
            record.version, german ? "; dies ist Version" : "; this is version", own)};
    }
    if (record.rules_hash != running.rules->rules_hash) {
        return refuse("The recording was made with other rules and cannot be played again.",
                      "Die Aufzeichnung entstand mit anderen Regeln und kann nicht noch einmal abgespielt werden.");
    }
    std::unique_ptr<ReplayPlayer> p(new ReplayPlayer());
    Session& s = p->shadow_;
    s.files = std::make_unique<content::DataFiles>(running.files->dir());
    if (!s.files->error().empty()) {
        return Unexpected<std::string>{s.files->error()};
    }
    s.language = running.language;
    s.language_chosen = true;
    s.rules = running.rules;
    s.game_mode = save::SidecarMode::modern;
    s.sidecar = save::Sidecar{};
    s.sidecar->mode = save::SidecarMode::modern;
    s.sidecar->options = sim::read_saved_options(sim::rule_option_registry(), record.options);
    s.sidecar->rules_hash = record.rules_hash;
    s.save_name = running.save_name;
    // Another build of this version may play the same: the recording is tried, and a difference names both.
    if (!by.build.empty() && by.build != build_number()) {
        p->other_build_ =
            german ? std::format(" Aufgezeichnet hat es Build {}, dies ist Build {}.", by.build, build_number())
                   : std::format(" It was recorded by build {}, this is build {}.", by.build, build_number());
        OPENMOO2_LOG_INFO("app", "replay: recorded by build {}, this is build {}", log::untrusted(by.build),
                          build_number());
    }
    open_assets(s);
    (void)s.assets->set_natural_names(natural_names(running));
    if (record.language != static_cast<std::uint32_t>(s.assets->language())) {
        return refuse("The recording was made with game data of another language and cannot be played again.",
                      "Die Aufzeichnung entstand mit Spieldaten einer anderen Sprache und kann nicht noch einmal "
                      "abgespielt werden.");
    }
    p->record_ = std::move(record);
    for (std::size_t i = 0; i < p->record_.entries.size(); ++i) {
        if (is_turn(p->record_.entries[i])) {
            p->turn_ends_.push_back(i);
        }
    }
    Kept start;
    start.image.assign(p->record_.image_size, 0);
    start.prices = parse_invader_prices(p->record_.invader_prices);
    if (!apply_replay_patch(start.image, p->record_.start) || !p->load(start.image)) {
        return refuse("The recording is damaged and cannot be played again.",
                      "Die Aufzeichnung ist beschädigt und kann nicht noch einmal abgespielt werden.");
    }
    s.invader_prices = start.prices;
    p->kept_.emplace(0, std::move(start));
    return p;
}

// Puts a recorded image into the shadow session.
bool ReplayPlayer::load(const ReplayBytes& image) {
    const save::SaveLayout layout{
        .planet_slots = record_.planet_slots, .star_slots = record_.star_slots, .wide = record_.wide};
    auto parsed = save::parse_save(image, "replay", layout);
    if (!parsed) {
        OPENMOO2_LOG_WARN("app", "replay: {}", parsed.error().message);
        return false;
    }
    // As when a save is loaded (#689): the turns use these numbers as places in their tables.
    if (const auto broken = save::broken_link(*parsed)) {
        OPENMOO2_LOG_WARN("app", "replay: record {} of kind {} names {} of kind {}, there are {}", broken->record,
                          static_cast<int>(broken->kind), broken->number, static_cast<int>(broken->names),
                          broken->count);
        return false;
    }
    shadow_.save = std::make_shared<const save::SaveFile>(std::move(*parsed));
    if (auto state = save::to_game_state(*shadow_.save, "replay")) {
        shadow_.viewer = state->current_player;
    }
    ++shadow_.revision;
    return true;
}

bool ReplayPlayer::game_over() const noexcept {
    return !turn_ends_.empty() && record_.entries[turn_ends_.back()].over;
}

// Playing has come out differently: notes where and how.
bool ReplayPlayer::fail(const ReplayEntry& entry, std::uint32_t got) {
    const bool german = shadow_.language == Language::german;
    std::string what;
    if (got != entry.rng) {
        what = german ? std::format("Zufallsstand {} statt {}", got, entry.rng)
                      : std::format("random state {} instead of {}", got, entry.rng);
    } else {
        // The first bytes of the two checksums, enough to tell them apart in a report.
        const Sha256Digest now = replay_digest(replay_image(*shadow_.save));
        what = german ? std::format("Prüfwert {} statt {}", to_hex(now).substr(0, 8), to_hex(entry.after).substr(0, 8))
                      : std::format("checksum {} instead of {}", to_hex(now).substr(0, 8),
                                    to_hex(entry.after).substr(0, 8));
    }
    problem_ = std::format("{} {} ({} {}): {}.", german ? "Abweichung in Zug" : "Difference in turn", turn_ + 1,
                           german ? "Sternzeit" : "stardate", stardate_text(shadow_, entry.stardate), what) +
               other_build_;
    OPENMOO2_LOG_WARN("app", "replay: {}", problem_);
    return false;
}

// Plays the next entry and checks it against the record.
bool ReplayPlayer::step() {
    if (!problem_.empty() || at_end()) {
        return false;
    }
    const log::Mark mark{"[replay] "};  // the recorded game is played again: its lines are no new events
    const ReplayEntry& entry = record_.entries[next_];
    switch (entry.kind) {
        case ReplayEntry::Kind::order: {
            const std::string text(entry.data.begin(), entry.data.end());
            auto command = sim::parse_command(text);
            shadow_.data_notice.clear();
            const auto done = command ? issue_command(shadow_, *command) : sim::CommandResult{};
            if (!shadow_.data_notice.empty()) {
                problem_ = done.message;  // a file of the data is missing, the recording is not to blame (#541)
                return false;
            }
            if (!command || !done.ok() || shadow_.save->header.rng_seed != entry.rng) {
                return fail(entry, shadow_.save->header.rng_seed);
            }
            break;
        }
        case ReplayEntry::Kind::turn: {
            unpack_game_options(entry.options, shadow_.options);
            shadow_.news_drawn_as_shown = ((entry.options >> kPackedNewsDrawn) & 1U) == 0;
            // The entry says what the turn ran with, also in a game that took the setting over on the way (#940).
            set_ship_initiative(*shadow_.sidecar, shadow_.options.ship_initiative);
            shadow_.council_winner = entry.council_winner;
            if (const std::string error = end_turn(shadow_); !error.empty()) {
                OPENMOO2_LOG_WARN("app", "replay: {}", error);
                if (stops_the_game(shadow_, error)) {
                    problem_ = error;
                    return false;
                }
                return fail(entry, shadow_.save->header.rng_seed);
            }
            shadow_.pending_reports.clear();
            shadow_.pending_news.clear();
            shadow_.pending_effects.clear();
            shadow_.pending_invaders.reset();
            shadow_.game_end.reset();
            if (replay_digest(replay_image(*shadow_.save)) != entry.after) {
                return fail(entry, shadow_.save->header.rng_seed);
            }
            break;
        }
        case ReplayEntry::Kind::taken:
        case ReplayEntry::Kind::change: {
            ReplayBytes image = replay_image(*shadow_.save);
            if (!apply_replay_patch(image, entry.data) || !load(image)) {
                return fail(entry, shadow_.save->header.rng_seed);
            }
            if (entry.kind == ReplayEntry::Kind::taken) {
                shadow_.invader_prices = parse_invader_prices(entry.invader_prices);
                if (replay_digest(replay_image(*shadow_.save)) != entry.after) {
                    return fail(entry, shadow_.save->header.rng_seed);
                }
            }
            break;
        }
        case ReplayEntry::Kind::jobs: {
            const auto memory = jobs_from_text(std::string{entry.data.begin(), entry.data.end()});
            if (!memory) {
                return fail(entry, shadow_.save->header.rng_seed);
            }
            remember_jobs(shadow_, shadow_.save, *memory);
            break;
        }
    }
    ++next_;
    if (is_turn(entry)) {
        ++turn_;
        if (turn_ % kKeepEvery == 0 && kept_.size() < kMostKept && !kept_.contains(turn_)) {
            kept_.emplace(turn_,
                          Kept{next_, replay_image(*shadow_.save), shadow_.invader_prices,
                               own_jobs(shadow_) ? std::optional{shadow_.remembered_jobs.memory} : std::nullopt});
        }
    }
    return true;
}

// Plays up to and including the next turn.
bool ReplayPlayer::next_turn() {
    const std::size_t from = turn_;
    bool played = false;
    while (turn_ == from && step()) {
        played = true;
    }
    return played;
}

// Jumps to a turn, from the nearest kept game before it.
bool ReplayPlayer::go_to(std::size_t turn) {
    turn = std::min(turn, turns() - 1);
    auto from = kept_.upper_bound(turn);
    --from;  // turn 0 is always kept
    if (turn < turn_ || from->first > turn_) {
        if (!load(from->second.image)) {
            return false;
        }
        shadow_.invader_prices = from->second.prices;
        if (from->second.jobs) {
            remember_jobs(shadow_, shadow_.save, *from->second.jobs);
        }
        next_ = from->second.entry;
        turn_ = from->first;
        problem_.clear();
    }
    while (turn_ < turn) {
        if (!next_turn()) {
            return false;
        }
    }
    return true;
}

}  // namespace openmoo2::app
