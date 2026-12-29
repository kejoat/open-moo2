// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a game keeps so that it can be watched again (#300, docs/design/replay.md): the game it started from (or the
// save it was loaded from), then every order and every turn end. It is part of the Remake's save (section `rply`) and
// holds nothing the rules read.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/invaders.hpp"

namespace openmoo2::app {

struct Session;

// The raw bytes of a recorded game.
using ReplayBytes = std::vector<std::uint8_t>;

// The bytes of `to` that differ from `from` (same size): pairs of "so many stay" and "these follow".
[[nodiscard]] ReplayBytes replay_patch(std::span<const std::uint8_t> from, std::span<const std::uint8_t> to);
// False when the patch does not fit the image (a damaged recording).
[[nodiscard]] bool apply_replay_patch(ReplayBytes& image, std::span<const std::uint8_t> patch);

// One step of a recording.
struct ReplayEntry {
    enum class Kind : std::uint8_t {
        order,    // the text of a command
        turn,     // a turn end that is computed again, with the checksum of the game after it
        taken,    // a turn in which the player decided something (battles, the council): taken as it was
        change,   // what the program changed by itself (marks of the screens)
        jobs,     // the job values the next order or turn begins with (#1028), where a player would have others
        program,  // another program goes on from here (#1102)
        hidden,   // what the orders of the running turn hide from the others by now (#1993)
    };
    Kind kind = Kind::order;
    std::uint32_t stardate = 0;  // x 10, before the step
    std::uint32_t rng = 0;       // the generator after the step
    // order: the text. turn: nothing. taken, change: the patch. jobs: the values as text (job_memory.hpp). program: a
    // ReplayPart. hidden: the lines of save::before_orders_lines.
    ReplayBytes data{};
    // turn, taken
    std::uint16_t options = 0;  // the switches of the original's settings, one bit each
    std::int32_t council_winner = -1;
    bool over = false;             // the game ended with this turn
    std::string invader_prices{};  // taken: the invaders' tables after it
    Sha256Digest after{};          // turn: the game after it
};

// Which program recorded: "0.1.0 build 3f2a91c04d turns 1". Before #943 only the version, before #1102 no turns.
struct ReplayProgram {
    std::string version{};
    std::string build{};      // empty = not known
    std::uint32_t turns = 0;  // sim::kTurnCalculation, 0 = from before that number
};
[[nodiscard]] ReplayProgram read_replay_program(std::string_view text);
[[nodiscard]] std::string this_replay_program();  // of the running program

// The tables of a recorded game and the bytes of its image.
struct ReplayTables {
    std::uint32_t planet_slots = 0;
    std::uint32_t star_slots = 0;
    bool wide = false;  // a game for 13 empires (save::SaveLayout)
    std::uint32_t colony_slots = save::kColonySlots;
    std::uint32_t ship_slots = save::kShipSlots;
    std::uint32_t image_size = 0;
    [[nodiscard]] save::SaveLayout layout() const noexcept;
    friend bool operator==(const ReplayTables&, const ReplayTables&) = default;
};

// Where another program went on with a recorded game (#1102). One that calculates turns differently, with other rule
// tables or with game data in another language writes the whole game down once more, so that the recording can be
// watched from there on. Another build that calculates alike only leaves its name: `start` is empty.
struct ReplayPart {
    std::string version{};
    std::string rules_hash{};
    std::uint32_t language = 0;  // of the game data
    std::string invader_prices{};
    ReplayBytes start{};  // a patch from an empty image
    // The rules of the game changed here (#1094): those it has from here on, as ReplayRecord::options. Nothing = they
    // are the same as before. A program that does not know this field takes such a recording for damaged.
    std::optional<std::vector<std::string>> options{};
    // The game got longer tables here (save::give_planets_room, #1789): those it has from here on; `start` is the game
    // in them, and `options` are written as well. Nothing = the same as before. The same holds for a program that does
    // not know this field.
    std::optional<ReplayTables> tables{};
};
[[nodiscard]] ReplayBytes encode_replay_part(const ReplayPart& part);
[[nodiscard]] std::optional<ReplayPart> parse_replay_part(std::span<const std::uint8_t> data);
// The lines of an entry `hidden`; none of any other entry. An image of a game does not hold them, so such an entry
// stands behind a beginning, a part or a change that comes in the middle of a turn. A program that does not know the
// kind takes the recording for damaged; so it is written only where somebody hides something.
[[nodiscard]] std::vector<std::string> hidden_lines(const ReplayEntry& entry);

// A recorded game: where it starts and what happened.
struct ReplayRecord {
    std::string version{};  // of the program that began it (ReplayProgram)
    std::string rules_hash{};
    std::uint32_t language = 0;  // of the game data: a turn takes names from them
    std::vector<std::string> options{};
    ReplayTables tables{};  // at the beginning; a part may bring others (ReplayPart::tables)
    ReplayBytes start{};    // a patch from an empty image
    std::string invader_prices{};
    std::vector<ReplayEntry> entries{};
};
// The tables the recorded game has at its end.
[[nodiscard]] ReplayTables last_tables(const ReplayRecord& record);

// The most a recording may have, before it is packed: more is refused when it is read, so more is not written.
inline constexpr std::size_t kMostReplayBytes = std::size_t{128} << 20U;  // half of the largest Remake save
inline constexpr std::size_t kMostReplayEntries = 1'000'000;

// A part of a recording as its bytes in a file, packed (core/pack.hpp). In a long game with a battle in most turns the
// old ones have many megabytes and never change again: each is packed once and then only copied into every save
// (#1954).
struct ReplayPack {
    std::size_t entries =
        0;                 // the part ends behind so many entries of the record; 0 = it is the beginning, without them
    std::size_t size = 0;  // not packed
    ReplayBytes bytes{};
};
using ReplayPacks = std::vector<std::shared_ptr<const ReplayPack>>;  // the beginning, then one behind the other

// The recording as bytes of a file, and back.
[[nodiscard]] ReplayBytes encode_replay(const ReplayRecord& record, const Sha256Digest& end);
struct ReadReplay {
    ReplayRecord record;
    Sha256Digest end{};   // the game the recording was saved with
    ReplayPacks packs{};  // its parts that were packed already
};
[[nodiscard]] Expected<ReadReplay, std::string> parse_replay(std::span<const std::uint8_t> bytes);

// The bytes of a save as they stand in memory; empty when it cannot be written.
[[nodiscard]] ReplayBytes replay_image(const save::SaveFile& game);
[[nodiscard]] Sha256Digest replay_digest(std::span<const std::uint8_t> image);

// The invaders' tables as one text (save::is_invader_prices), as sidecar and recording keep them.
[[nodiscard]] std::string format_invader_prices(const sim::InvaderPrices& prices);
[[nodiscard]] std::optional<sim::InvaderPrices> parse_invader_prices(const std::string& text);

// The recorder of the running game (Session::replay). Off (comfort `replays`, always in Classic), it begins no
// recording; one that the save brought goes on unseen, because with a gap nobody could ever watch it again (#989).
class ReplayRecorder {
public:
    // Where the recording stands, for taking an order back (#302).
    struct Mark {
        std::size_t entries = 0;
        std::shared_ptr<const save::SaveFile> anchor{};
        // The last entry is an order of a screen (screen_order): the place before it, which counts once another has
        // taken its place.
        std::size_t before = 0;
        std::shared_ptr<const save::SaveFile> anchor_before{};
        std::shared_ptr<const bool> replaced{};
    };

    void reset() noexcept;
    // Continues the recording of a loaded save, when it belongs to it; otherwise, switched on, a new one starts from
    // this game.
    void load(const Session& session, std::span<const std::uint8_t> bytes);
    // Before an order or a turn: the recording catches up with the game (switched on, starting one when there is none).
    void catch_up(const Session& session);
    // Before ordered() and turned(), only without fix.economy.job_memory: the job values the step began with and those
    // it left (sim::JobMemory, #718). `fresh`: the session had none of its own, they are those of a load.
    void jobs(const Session& session, const sim::JobMemory& before, bool fresh, const sim::JobMemory& after);
    // Before jobs() and ordered(), for an order a screen gives by itself of which only the last counts (#2137): it
    // takes the place of the one before when nothing was recorded since.
    void screen_order(const sim::Command& command);
    // In a map of a campaign with marks the order itself is not kept: catch_up() takes what it left.
    void ordered(const Session& session, const sim::Command& command);
    // After a turn end. `entry` holds what the turn was given; `before` is the game it started from.
    void turned(const Session& session, ReplayEntry entry, const save::SaveFile& before);
    // The rules of the running game have changed (#1094; call catch_up() before that): the recording begins anew with
    // the game as it is now, and the part before it stays.
    void rules_changed(const Session& session);
    // For the save `written`, which differs from the running game in its name and slot: the recording ends with the
    // game as the file holds it. `until`: only what was recorded up to there (as after back_to). Empty when nothing is
    // recorded, and when it is more than anybody would read again (fits).
    [[nodiscard]] ReplayBytes encode(const Session& session, const save::SaveFile& written,
                                     const Mark* until = nullptr) const;
    // Whether the recording still goes into a save, by the same limits as encode() and the reader.
    [[nodiscard]] bool fits() const noexcept;
    // True once for a recording that no longer does, whatever made it too large: the player is told then.
    [[nodiscard]] bool outgrown() noexcept;

    [[nodiscard]] Mark mark() const;
    void back_to(const Mark& mark);

    // The recorded game has ended: it can be watched from the main menu too.
    [[nodiscard]] bool finished() const noexcept {
        return record_ && std::ranges::any_of(record_->entries, [](const ReplayEntry& e) { return e.over; });
    }
    [[nodiscard]] bool recording() const noexcept { return record_.has_value(); }
    [[nodiscard]] const ReplayRecord* record() const noexcept { return record_ ? &*record_ : nullptr; }

private:
    void start(const Session& session);
    // Notes that this program goes on with a recording of another one.
    void take_over(const Session& session);
    // Writes the whole game down once more into `here`.
    void begin_anew(const Session& session, ReplayPart& here);
    void add_part(const Session& session, const ReplayPart& here);
    // The game `anchor` in the longer tables `session.save` has by now, and the part that says so; nothing when the two
    // games differ in another way.
    struct Longer {
        std::shared_ptr<const save::SaveFile> game{};
        ReplayEntry part{};
        std::optional<ReplayEntry> hidden{};  // behind the part
    };
    [[nodiscard]] std::optional<Longer> lengthen(const Session& session, const save::SaveFile& anchor,
                                                 std::size_t image_size) const;
    // Packs the entries that are not packed yet as soon as there are many bytes of them.
    void pack_old();

    std::optional<ReplayRecord> record_{};
    std::shared_ptr<const save::SaveFile> anchor_{};  // the game after the last entry
    ReplayPacks packs_{};                             // of the beginning of the record; empty = it is short
    mutable bool left_out_ = false;                   // encode() has left it out of a save
    bool told_ = false;                               // outgrown() has said so
    // The job values somebody has who plays the recording up to here: those of a load after an image of the game, else
    // what the last step left. Not known (nothing) when the recording came out of a save or was taken back.
    bool player_fresh_ = false;
    std::optional<sim::JobMemory> player_jobs_{};
    // After a load without fix.invaders.tables_in_save the game goes on with the invaders' tables in the program's
    // memory, which nobody has who plays the recording: the next turn is kept as it was, with its tables (#1121).
    bool own_tables_ = false;
    // The last order of a screen (screen_order): what was recorded before it, and how much there was with it.
    struct ScreenOrder {
        sim::PlayerId player = 0;
        std::size_t before = 0, after = 0;
        std::shared_ptr<const save::SaveFile> anchor_before{};
        std::shared_ptr<bool> replaced{};  // shared with the marks behind it
        bool fresh = false;
        std::optional<sim::JobMemory> jobs{};
    };
    // Where a mark goes back to by now.
    [[nodiscard]] static Mark place_of(const Mark& mark);
    std::optional<ScreenOrder> screen_order_{};
};

}  // namespace openmoo2::app
