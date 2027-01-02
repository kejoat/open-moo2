// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/replay_player.hpp"

#include <algorithm>
#include <exception>
#include <format>
#include <optional>
#include <string_view>
#include <utility>

#include "game_inputs.hpp"
#include "job_memory.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/moved_settings.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/turn_calculation.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kKeepEvery = 25;  // turns between two kept games, for jumping back
constexpr std::size_t kMostKept = 200;  // a very long recording is played again from the last of them
constexpr int kSlice = 20;              // what one play_on() may cost: a turn end kTurnCost, any other entry 1
constexpr int kTurnCost = 20;

bool is_turn(const ReplayEntry& e) {
    return e.kind == ReplayEntry::Kind::turn || e.kind == ReplayEntry::Kind::taken;
}

// Names of the reasons for the log.
constexpr std::string_view kReasons[] = {"", "other rule tables", "another version", "data in another language"};

}  // namespace

// ---- opening --------------------------------------------------------------------------------------------------------

// Opens a player on the running game's recording: a shadow session of its own that the record is played into.
Expected<std::unique_ptr<ReplayPlayer>, std::string> ReplayPlayer::open(const Session& running) {
    const ReplayRecord* record = running.replay.record();
    if (record == nullptr) {
        return Unexpected<std::string>{running.language == Language::german ? "Dieses Spiel wurde nicht aufgezeichnet."
                                                                            : "This game has not been recorded."};
    }
    return open(running, ReplayRecord{*record});
}

// Can this program calculate what that one recorded? The data are those of the session `own`.
ReplayPlayer::Foreign ReplayPlayer::foreign(const ReplayProgram& by, std::string_view rules_hash,
                                            std::uint32_t language, const Session& own) {
    // Without a number for its turns only the version tells programs apart.
    if (by.turns == 0 && by.version != read_replay_program(this_replay_program()).version) {
        return Foreign::version;
    }
    if (rules_hash != rules_identity(own).rules_hash) {
        return Foreign::rules;
    }
    return language != static_cast<std::uint32_t>(own.assets->language()) ? Foreign::language : Foreign::no;
}

Expected<std::unique_ptr<ReplayPlayer>, std::string> ReplayPlayer::open(const Session& running, ReplayRecord record) {
    const bool german = running.language == Language::german;
    const auto refuse = [german](const char* en, const char* de) { return Unexpected<std::string>{german ? de : en}; };
    if (!running.rules || !running.files) {
        return refuse("The game data are not loaded.", "Die Spieldaten sind nicht geladen.");
    }
    std::unique_ptr<ReplayPlayer> p(new ReplayPlayer());
    Session& s = p->shadow_;
    if (running.save) {
        p->before_orders_ = save::before_orders_lines(*running.save);
    }
    s.data_language = running.files->language();
    s.files = open_data_files(s, running.files->dir());
    if (!s.files->error().empty()) {
        OPENMOO2_LOG_WARN("app", "replay: {}", s.files->error());
        const std::string folder = content::to_utf8(running.files->dir());
        return Unexpected<std::string>{
            german ? std::format("Die Wiederholung geht nicht: Der Ordner mit den Spieldaten lässt sich nicht öffnen: "
                                 "{}. Deinem Spiel schadet das nicht. Prüfe, ob er da ist, und öffne die Wiederholung "
                                 "noch einmal.",
                                 folder)
                   : std::format("The replay cannot start: the folder of the game data cannot be opened: {}. Your game "
                                 "itself is not harmed. Check that it is there, then open the replay again.",
                                 folder)};
    }
    s.language = running.language;
    s.language_chosen = true;
    s.rules = running.rules;
    s.game_mode = save::SidecarMode::modern;
    // The numbers of the game's mods stand in its save beside the recording (#158).
    s.sidecar = save::Sidecar{};
    s.sidecar->rule_changes = active_rule_changes(running);
    s.first_of_april = false;  // a turn that had the message is taken as it was (#941)
    s.save_name = running.save_name;
    s.replay_date_shift = date_shift(running);
    open_assets(s);
    (void)s.assets->set_natural_names(natural_names(running));  // only shown, no turn reads them
    if (running.assets) {
        s.assets->set_own_names(running.assets->own_names());        // the same (#2490)
        s.assets->set_own_pictures(running.assets->own_pictures());  // and these (#2945)
    }

    // What this program cannot calculate at the beginning is left out: the recording then begins where another program
    // went on with the game. In the middle it is a stop like any other (play).
    const std::string recorder = record.version;
    Foreign why = foreign(read_replay_program(record.version), record.rules_hash, record.language, s);
    Foreign left_out = Foreign::no;
    std::uint32_t begins = 0;
    std::vector<std::string> options = record.options;  // the rules at that place (#1094)
    ReplayTables tables = record.tables;                // and the tables (#1789)
    for (std::size_t i = 0; i < record.entries.size() && why != Foreign::no; ++i) {
        const auto part = record.entries[i].kind == ReplayEntry::Kind::program
                              ? parse_replay_part(record.entries[i].data)
                              : std::nullopt;
        if (!part) {
            continue;
        }
        if (part->options) {
            options = *part->options;
        }
        tables = part->tables.value_or(tables);
        const Foreign now = foreign(read_replay_program(part->version), part->rules_hash, part->language, s);
        if (now != Foreign::no || part->start.empty()) {
            why = now != Foreign::no ? now : why;
            continue;
        }
        left_out = std::exchange(why, Foreign::no);
        begins = record.entries[i].stardate;
        record.version = part->version;
        record.rules_hash = part->rules_hash;
        record.language = part->language;
        record.invader_prices = part->invader_prices;
        record.start = part->start;
        record.options = options;
        record.tables = tables;
        record.entries.erase(record.entries.begin(), record.entries.begin() + static_cast<std::ptrdiff_t>(i) + 1);
    }
    switch (why) {
        case Foreign::no:
            break;
        case Foreign::version:
            return Unexpected<std::string>{std::format(
                "{} {} {} {}{}", german ? "Die Aufzeichnung stammt von Version" : "The recording was made by version",
                recorder, german ? "und kann mit dieser (Version" : "and cannot be played again with this one (version",
                full_version(), german ? ") nicht noch einmal abgespielt werden." : ").")};
        case Foreign::rules:
            return refuse("The recording was made with other rules and cannot be played again.",
                          "Die Aufzeichnung entstand mit anderen Regeln und kann nicht noch einmal abgespielt werden.");
        case Foreign::language:
            return refuse("The recording was made with game data of another language and cannot be played again.",
                          "Die Aufzeichnung entstand mit Spieldaten einer anderen Sprache und kann nicht noch einmal "
                          "abgespielt werden.");
    }

    s.sidecar->mode = save::SidecarMode::modern;
    s.sidecar->options = sim::read_saved_options(sim::rule_option_registry(), record.options);
    s.sidecar->rules_hash = record.rules_hash;
    p->record_ = std::move(record);
    p->find_parts();
    auto start = p->start_of(p->parts_.front());
    if (!start || !p->take(*start)) {
        return refuse("The recording is damaged and cannot be played again.",
                      "Die Aufzeichnung ist beschädigt und kann nicht noch einmal abgespielt werden.");
    }
    p->kept_.emplace(0, std::move(*start));

    // What the player should know before he watches.
    if (left_out != Foreign::no) {
        const std::string from = stardate_text(s, begins);
        const std::string_view en =
            left_out == Foreign::rules ? "with other rule tables than the program has now and cannot be played again."
            : left_out == Foreign::version
                ? "with another version of the program and cannot be played again with this one."
                : "with game data in another language and cannot be played again with these.";
        const std::string_view de =
            left_out == Foreign::rules
                ? "mit anderen Regeltabellen gespielt, als das Programm jetzt hat, und lassen sich "
                  "nicht noch einmal abspielen."
            : left_out == Foreign::version
                ? "mit einer anderen Version des Programms gespielt und lassen sich mit dieser "
                  "nicht noch einmal abspielen."
                : "mit Spieldaten in einer anderen Sprache gespielt und lassen sich mit diesen "
                  "nicht noch einmal abspielen.";
        p->notice_ =
            german ? std::format("Die Wiederholung beginnt bei Sternzeit {}. Die Spielzüge davor wurden {}", from, de)
                   : std::format("The replay begins at stardate {}. The turns before it were played {}", from, en);
    }
    const bool otherwise = std::ranges::any_of(p->turn_ends_, [&p](std::size_t at) {
        const Part& part = p->part_of(at);
        return p->record_.entries[at].kind == ReplayEntry::Kind::turn && part.foreign == Foreign::no &&
               part.by.turns != sim::kTurnCalculation;
    });
    if (otherwise) {
        p->notice_ += p->notice_.empty() ? "" : " ";
        p->notice_ +=
            german ? "Eine andere Version des Programms hat dieses Spiel aufgezeichnet und vielleicht manche "
                     "Spielzüge anders berechnet. Dann bleibt die Wiederholung dort stehen. Deinem Spiel schadet "
                     "das nicht."
                   : "Another version of the program recorded this game and may have calculated some turns "
                     "differently. Then the replay stops there. Your game itself is not harmed.";
    }
    return p;
}

// ---- the parts ------------------------------------------------------------------------------------------------------

// Goes through the recording once: the entries that end a turn, and the parts of the programs that recorded it. Their
// games are made when somebody goes there.
void ReplayPlayer::find_parts() {
    turn_ends_.clear();
    parts_.assign(1, Part{.has_start = true, .by = read_replay_program(record_.version)});
    parts_.front().language = record_.language;
    parts_.front().foreign = foreign(parts_.front().by, record_.rules_hash, record_.language, shadow_);
    const auto rules_in = [](const std::vector<std::string>& options) {
        return sim::read_saved_options(sim::rule_option_registry(), options);
    };
    parts_.front().options = rules_in(record_.options);
    parts_.front().tables = record_.tables;
    bool ordered = false;  // in the turn that runs
    for (std::size_t i = 0; i < record_.entries.size(); ++i) {
        const ReplayEntry& entry = record_.entries[i];
        if (is_turn(entry)) {
            turn_ends_.push_back(i);
            ordered = false;
        }
        ordered = ordered || entry.kind == ReplayEntry::Kind::order || entry.kind == ReplayEntry::Kind::hidden;
        if (entry.kind != ReplayEntry::Kind::program) {
            continue;
        }
        if (const auto part = parse_replay_part(entry.data)) {
            const ReplayProgram by = read_replay_program(part->version);
            std::vector<std::string> options = part->options ? rules_in(*part->options) : parts_.back().options;
            parts_.push_back({.entry = i + 1,
                              .turn = turn_ends_.size(),
                              .begins_turn = !ordered,
                              .has_start = !part->start.empty(),
                              .stardate = entry.stardate,
                              .by = by,
                              .language = part->language,
                              .foreign = foreign(by, part->rules_hash, part->language, shadow_),
                              .options = std::move(options),
                              .tables = part->tables.value_or(parts_.back().tables)});
        }
    }
}

// The part an entry belongs to. The entry that names a program still belongs to the part before it.
const ReplayPlayer::Part& ReplayPlayer::part_of(std::size_t entry) const {
    const auto after = std::ranges::upper_bound(parts_, entry, {}, &Part::entry);
    return *std::prev(after);
}

// The next place from which the game can be watched again, when there is something to see behind it.
const ReplayPlayer::Part* ReplayPlayer::next_start() const {
    const auto part = std::ranges::find_if(parts_, [this](const Part& p) {
        return p.entry > next_ && p.has_start && p.foreign == Foreign::no && (p.turn > turn_ || p.turn + 1 < turns());
    });
    return part == parts_.end() ? nullptr : &*part;
}

std::optional<std::size_t> ReplayPlayer::goes_on_at() const {
    const Part* next = problem_.empty() ? nullptr : next_start();
    return next != nullptr ? std::optional{next->turn} : std::nullopt;
}

// The game a part begins with; nothing when its patch does not fit.
std::optional<ReplayPlayer::Kept> ReplayPlayer::start_of(const Part& part) const {
    Kept out{.entry = part.entry, .image = ReplayBytes(part.tables.image_size, 0)};
    if (part.entry < record_.entries.size()) {
        out.hidden = hidden_lines(record_.entries[part.entry]);  // it begins inside a turn (#1993)
    }
    if (part.entry == 0) {
        out.prices = parse_invader_prices(record_.invader_prices);
        return apply_replay_patch(out.image, record_.start) ? std::optional{std::move(out)} : std::nullopt;
    }
    const auto stored = parse_replay_part(record_.entries[part.entry - 1].data);
    if (!stored || !apply_replay_patch(out.image, stored->start)) {
        return std::nullopt;
    }
    out.prices = parse_invader_prices(stored->invader_prices);
    return out;
}

// ---- the shadow session
// ----------------------------------------------------------------------------------------------

// Puts a recorded image into the shadow session.
bool ReplayPlayer::load(const ReplayBytes& image, const ReplayTables& tables, std::vector<std::string> hidden) {
    auto parsed = save::parse_save(image, "replay", tables.layout());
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
    const auto state = save::to_game_state(*parsed, "replay");
    if (!state) {
        OPENMOO2_LOG_WARN("app", "replay: {}", state.error().message);
        return false;
    }
    shadow_.viewer = state->current_player;
    // Only the lines of this very turn are taken, of two about one thing the first. In a picture from before an order
    // its ship is still on the map, so the line has nothing to do there: no warning about it (#2220).
    hidden.insert(hidden.end(), before_orders_.begin(), before_orders_.end());
    save::read_before_orders(*parsed, hidden, false);
    shadow_.save = std::make_shared<const save::SaveFile>(std::move(*parsed));
    ++shadow_.revision;
    return true;
}

// Goes on from a kept game.
bool ReplayPlayer::take(const Kept& kept) {
    if (!load(kept.image, part_of(kept.entry).tables, kept.hidden)) {
        return false;
    }
    shadow_.invader_prices = kept.prices;
    shadow_.sidecar->options = part_of(kept.entry).options;
    if (kept.jobs) {
        remember_jobs(shadow_, shadow_.save, *kept.jobs);
    }
    next_ = kept.entry;
    return true;
}

bool ReplayPlayer::game_over() const noexcept {
    return !turn_ends_.empty() && record_.entries[turn_ends_.back()].over;
}

// ---- stops
// ------------------------------------------------------------------------------------------------------------

// The turn that is played, for a sentence.
std::string ReplayPlayer::where(std::uint32_t stardate) const {
    const std::string date = stardate_text(shadow_, stardate);
    return shadow_.language == Language::german ? std::format("Spielzug {}, Sternzeit {}", turn_ + 1, date)
                                                : std::format("turn {}, stardate {}", turn_ + 1, date);
}

// The replay ends here, with a sentence for the player and with the place from which it goes on.
bool ReplayPlayer::stop(std::string sentence) {
    const bool german = shadow_.language == Language::german;
    problem_ = std::move(sentence);
    if (const Part* next = next_start()) {
        const std::string from = stardate_text(shadow_, next->stardate);
        problem_ += german ? std::format(" Mit +1 geht es bei Sternzeit {} weiter.", from)
                           : std::format(" +1 goes on at stardate {}.", from);
    } else {
        problem_ += german ? " Weiter lässt es sich nicht ansehen. Deinem Spiel schadet das nicht."
                           : " It cannot be watched any further. Your game itself is not harmed.";
    }
    return false;
}

// Playing has come out differently: notes where and how.
bool ReplayPlayer::fail(const ReplayEntry& entry, std::uint32_t got, const Sha256Digest& expected) {
    const bool german = shadow_.language == Language::german;
    const Part& part = part_of(next_);
    // The first bytes of the two checksums, enough to tell them apart in a report.
    const bool random = got != entry.rng;
    const std::string now =
        random ? std::to_string(got) : to_hex(replay_digest(replay_image(*shadow_.save))).substr(0, 8);
    const std::string recorded = random ? std::to_string(entry.rng) : to_hex(expected).substr(0, 8);
    OPENMOO2_LOG_WARN(
        "app",
        "replay: difference in turn {}, stardate {}: {} {} instead of {}; recorded by version {} build {} "
        "turns {}, this is {}",
        turn_ + 1, stardate_text(shadow_, entry.stardate), random ? "random state" : "checksum", now, recorded,
        log::untrusted(part.by.version), part.by.build.empty() ? "unknown" : log::untrusted(part.by.build),
        part.by.turns, this_replay_program());
    if (part.by.turns != sim::kTurnCalculation) {
        // Nothing is wrong: this program calculates otherwise. The player hears that, and how far he can watch.
        return stop(german
                        ? std::format("Ab hier ({}) rechnet diese Version des Programms anders als die, die das "
                                      "Spiel aufgezeichnet hat.",
                                      where(entry.stardate))
                        : std::format("From here on ({}) this version of the program calculates differently than the "
                                      "one that recorded the game.",
                                      where(entry.stardate)));
    }
    std::string text = german ? std::format("Abweichung in {}: {} {} statt {}.", where(entry.stardate),
                                            random ? "Zufallsstand" : "Prüfwert", now, recorded)
                              : std::format("Difference in {}: {} {} instead of {}.", where(entry.stardate),
                                            random ? "random state" : "checksum", now, recorded);
    if (!part.by.build.empty() && part.by.build != build_number()) {
        text += german
                    ? std::format(" Aufgezeichnet hat es Build {}, dies ist Build {}.", part.by.build, build_number())
                    : std::format(" It was recorded by build {}, this is build {}.", part.by.build, build_number());
    }
    return stop(std::move(text));
}

// ---- playing
// ----------------------------------------------------------------------------------------------------------

// Plays the next entry and checks it against the record.
bool ReplayPlayer::step() {
    if (!problem_.empty() || at_end()) {
        return false;
    }
    const log::Mark mark{"[replay] "};  // the recorded game is played again: its lines are no new events
    const ReplayEntry& entry = record_.entries[next_];
    try {
        if (!play(entry)) {
            return false;
        }
    } catch (const std::exception& e) {
        // As the turn of a running game has it (turn_run.cpp): the program goes on.
        OPENMOO2_LOG_ERROR("app", "replay: turn {}: {}", turn_ + 1, e.what());
        return stop(
            shadow_.language == Language::german
                ? std::format(
                      "Dieser Spielzug lässt sich nicht noch einmal abspielen ({}). Näheres steht in der Logdatei.",
                      where(entry.stardate))
                : std::format("This turn cannot be played again ({}). The log file has the details.",
                              where(entry.stardate)));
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

// One entry; false = a stop, which is noted.
bool ReplayPlayer::play(const ReplayEntry& entry) {
    const Part& part = part_of(next_);
    const bool german = shadow_.language == Language::german;
    if (part.foreign != Foreign::no &&
        (entry.kind == ReplayEntry::Kind::order || entry.kind == ReplayEntry::Kind::turn)) {
        OPENMOO2_LOG_INFO("app", "replay: turn {} was recorded with {}", turn_ + 1,
                          kReasons[static_cast<std::size_t>(part.foreign)]);
        const std::string at = where(entry.stardate);
        switch (part.foreign) {
            case Foreign::rules:
                return stop(german
                                ? std::format("Ab hier ({}) wurde mit anderen Regeltabellen gespielt, als das Programm "
                                              "jetzt hat. Diese Spielzüge lassen sich nicht noch einmal abspielen.",
                                              at)
                                : std::format("From here on ({}) the game was played with other rule tables than the "
                                              "program has now. These turns cannot be played again.",
                                              at));
            case Foreign::language:
                return stop(german ? std::format("Ab hier ({}) wurde mit Spieldaten in einer anderen Sprache gespielt. "
                                                 "Diese Spielzüge lassen sich nicht noch einmal abspielen.",
                                                 at)
                                   : std::format("From here on ({}) the game was played with game data in another "
                                                 "language. These turns cannot be played again.",
                                                 at));
            case Foreign::version:
            case Foreign::no:
                return stop(german ? std::format("Ab hier ({}) wurde mit einer anderen Version des Programms gespielt. "
                                                 "Diese Spielzüge lassen sich mit dieser nicht noch einmal abspielen.",
                                                 at)
                                   : std::format("From here on ({}) the game was played with another version of the "
                                                 "program. These turns cannot be played again with this one.",
                                                 at));
        }
    }
    switch (entry.kind) {
        case ReplayEntry::Kind::order: {
            const std::string text(entry.data.begin(), entry.data.end());
            auto command = sim::parse_command(text);
            if (command && std::holds_alternative<sim::AnswerMod>(command->order)) {
                // No script runs in a recording: what came of the answer stands in the turn behind it.
                if (shadow_.save->header.rng_seed != entry.rng) {
                    return fail(entry, shadow_.save->header.rng_seed, entry.after);
                }
                break;
            }
            shadow_.data_notice.clear();
            const auto done = command ? issue_command(shadow_, *command) : sim::CommandResult{};
            if (!shadow_.data_notice.empty()) {
                // A file of the data is missing, the recording is not to blame (#541).
                problem_ = replay_stop_text(shadow_, done.message);
                return false;
            }
            if (!command || !done.ok() || shadow_.save->header.rng_seed != entry.rng) {
                return fail(entry, shadow_.save->header.rng_seed, entry.after);
            }
            break;
        }
        case ReplayEntry::Kind::turn: {
            unpack_game_options(entry.options, shadow_.options);
            shadow_.news_drawn_as_shown = ((entry.options >> kPackedNewsDrawn) & 1U) == 0;
            // The entry says what the turn ran with, also in a game that took the setting over on the way (#940).
            set_ship_initiative(*shadow_.sidecar, shadow_.options.ship_initiative);
            shadow_.council_winner = entry.council_winner;
            // The turn draws for the player who sat there, not for the empire that is looked at (#1120).
            if (const auto block = save::read_galaxy_block(*shadow_.save, "replay")) {
                shadow_.viewer = block->current_player;
            }
            if (const std::string error = end_turn(shadow_); !error.empty()) {
                OPENMOO2_LOG_WARN("app", "replay: {}", error);
                if (stops_the_game(shadow_, error)) {
                    problem_ = replay_stop_text(shadow_, error);
                    return false;
                }
                return fail(entry, shadow_.save->header.rng_seed, entry.after);
            }
            shadow_.pending_reports.clear();
            shadow_.pending_news.clear();
            shadow_.pending_effects.clear();
            shadow_.pending_invaders.reset();
            shadow_.game_end.reset();
            if (replay_digest(replay_image(*shadow_.save)) != entry.after) {
                return fail(entry, shadow_.save->header.rng_seed, entry.after);
            }
            break;
        }
        case ReplayEntry::Kind::taken:
        case ReplayEntry::Kind::change: {
            ReplayBytes image = replay_image(*shadow_.save);
            // A change is made inside a turn: what the orders before it hide stays hidden (#1993, #2099).
            auto hidden = entry.kind == ReplayEntry::Kind::change ? save::before_orders_lines(*shadow_.save)
                                                                  : std::vector<std::string>{};
            if (!apply_replay_patch(image, entry.data) || !load(image, part.tables, std::move(hidden))) {
                return fail(entry, shadow_.save->header.rng_seed, entry.after);
            }
            if (entry.kind == ReplayEntry::Kind::taken) {
                shadow_.invader_prices = parse_invader_prices(entry.invader_prices);
                if (replay_digest(replay_image(*shadow_.save)) != entry.after) {
                    return fail(entry, shadow_.save->header.rng_seed, entry.after);
                }
            }
            break;
        }
        case ReplayEntry::Kind::jobs: {
            const auto memory = jobs_from_text(std::string{entry.data.begin(), entry.data.end()});
            if (!memory) {
                return fail(entry, shadow_.save->header.rng_seed, entry.after);
            }
            remember_jobs(shadow_, shadow_.save, *memory);
            break;
        }
        case ReplayEntry::Kind::hidden: {
            const auto before = shadow_.save;
            auto game = std::make_shared<save::SaveFile>(*before);
            save::read_before_orders(*game, hidden_lines(entry), false);  // as in load()
            shadow_.save = std::move(game);
            keep_jobs(shadow_, before);
            ++shadow_.revision;
            break;
        }
        case ReplayEntry::Kind::program: {
            const Part& next = part_of(next_ + 1);
            if (!next.has_start) {
                break;  // only a name
            }
            // The same game once more, as the program that went on had it. What came out differently since the last end
            // of a turn shows here.
            const auto start = start_of(next);
            if (!start) {
                return fail(entry, shadow_.save->header.rng_seed, entry.after);
            }
            save::SaveFile now = *shadow_.save;
            if (next.tables != part.tables) {  // the same game in longer tables (#1789)
                (void)save::give_planets_room(now);
            }
            bool same = start->image == replay_image(now);
            if (!same && save::mend_links(now, false) != 0) {  // put right when it was loaded (#1386)
                same = start->image == replay_image(now);
            }
            // Its names were turned over (#2149). Classic leaves them as they are, so they may be of an earlier part's
            // language. Only the very same image counts.
            for (std::uint32_t from = 0; !same && from < kDataLanguages && next.language < kDataLanguages; ++from) {
                save::SaveFile turned = now;
                turn_names(turned, static_cast<DataLanguage>(from), static_cast<DataLanguage>(next.language));
                same = start->image == replay_image(turned);
            }
            if (!same) {
                if (part.by.turns == sim::kTurnCalculation) {
                    return fail(entry, shadow_.save->header.rng_seed, replay_digest(start->image));
                }
                OPENMOO2_LOG_INFO(
                    "app", "replay: the orders of turn {} came out differently before the program changed", turn_ + 1);
            }
            const std::size_t here = next_;
            if (!take(*start)) {
                return fail(entry, shadow_.save->header.rng_seed, entry.after);
            }
            next_ = here;  // step() goes on
            break;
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

// Goes to where the way to a turn begins: the nearest kept game before it, or after a stop the place where another
// program went on with the game.
void ReplayPlayer::aim(std::size_t turn) {
    turn = std::min(turn, turns() - 1);
    target_ = turn;
    if (turn == turn_) {
        return;
    }
    if (turn > turn_ && !problem_.empty()) {
        const Part* next = next_start();
        auto start = next != nullptr ? start_of(*next) : std::nullopt;
        if (!start || !take(*start)) {
            target_ = turn_;
            return;
        }
        turn_ = next->turn;
        target_ = std::max(turn, turn_);
        problem_.clear();
        if (kept_.size() + used_.size() < kMostKept) {
            (next->begins_turn ? kept_ : used_).insert_or_assign(turn_, std::move(*start));
        }
        return;
    }
    const auto kept = std::prev(kept_.upper_bound(turn));  // turn 0 is always kept
    const Kept* from = &kept->second;
    std::size_t at = kept->first;
    // A start in the middle of a turn does not show that turn as it began, only those behind it.
    if (const auto used = used_.lower_bound(turn);
        used != used_.begin() && std::prev(used)->second.entry > from->entry) {
        from = &std::prev(used)->second;
        at = std::prev(used)->first;
    }
    if (turn < turn_ || at > turn_) {
        if (!take(*from)) {
            target_ = turn_;
            return;
        }
        turn_ = at;
        problem_.clear();
    }
}

bool ReplayPlayer::play_on() {
    for (int left = kSlice; left > 0 && turn_ < target_;) {
        left -= !at_end() && is_turn(record_.entries[next_]) ? kTurnCost : 1;
        if (!step()) {
            return false;
        }
    }
    return turn_ < target_;
}

// Jumps to a turn, in one go.
bool ReplayPlayer::go_to(std::size_t turn) {
    aim(turn);
    while (play_on()) {
    }
    return turn_ >= std::min(turn, turns() - 1);
}

}  // namespace openmoo2::app
