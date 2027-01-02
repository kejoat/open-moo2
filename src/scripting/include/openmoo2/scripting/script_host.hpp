// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Runs the script of a campaign or a mod at the moments it asked for (#159, docs/design/scripting.md). The host decides
// what is started and when it is over: Classic starts no script, an event that ends with a fault changes nothing and
// stops the script for the rest of the map, and the game goes on. What executes the text (Lua) is behind ScriptEngine.
//
//   ScriptHost host;                                  // no script: notify() is one bit test
//   std::string why = host.start(mode, text, engine);  // "" = running
//   host.notify({.event = Event::turn_end, .turn = 12}, campaign);
//   if (host.state().stop) { ... tell the player once ... }
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/config_file.hpp"
#include "openmoo2/scripting/campaign_api.hpp"

namespace openmoo2::scripting {

// Limits in instructions and bytes, never in time: the same script ends at the same place on every PC.
struct Limits {
    std::uint64_t instructions = 2'000'000;              // per event, compiling the text included
    std::uint64_t instructions_per_turn = 10'000'000;    // all events of a turn together
    std::size_t memory = std::size_t{16} * 1024 * 1024;  // per event, bytes
    std::size_t string_length = std::size_t{64} * 1024;  // longest text a script can build, bytes
    // All events of a turn together. A battle can have a hundred rounds, and every message is a box to click away.
    std::uint32_t messages_per_turn = 8;
    std::uint32_t commands_per_turn = 256;
    std::uint32_t print_lines = 32;  // into the log, per event
    std::uint32_t print_lines_per_turn = 128;
    Owner owner = Owner::campaign;  // which functions and moments there are
    std::optional<int> version{};   // of the list of functions; empty = the newest
    [[nodiscard]] int api_version() const noexcept { return version.value_or(newest_version(owner)); }
};
// Those of one mod. At most eight of them are in a game (mods/script.hpp), so all together do no more work in a turn
// than one campaign may, and the share of a mod does not hang on how many others there are.
inline constexpr Limits kModLimits{.instructions = 500'000,
                                   .instructions_per_turn = 1'250'000,
                                   .messages_per_turn = 2,
                                   .commands_per_turn = 128,
                                   .owner = Owner::mod};
// What happens in a turn (is_happening) has a part of a mod's share of its own, which a mod gives up that listens to
// it: how much happens never decides how much turn_start, turn_end and answered can still calculate and order. Only the
// messages of a turn are shared, whoever comes first. Such a moment that finds no room in its part any more is left
// out, and that is no fault of the script.
inline constexpr std::uint64_t kHappeningInstructions = 400'000;        // one of them, compiling included
inline constexpr std::uint64_t kHappeningsInstructions = 500'000;       // all of a turn, with kEventCost for each
inline constexpr std::uint32_t kMostHappenings = 16;                    // in a turn
inline constexpr std::uint32_t kHappeningsCommands = 64;                // all of a turn
inline constexpr std::size_t kMaxScriptBytes = std::size_t{64} * 1024;  // with all the files it may use
inline constexpr std::size_t kMostLibFiles = 16;
// What an event costs of the turn's instructions on top of the script's own: making the room anew each time.
inline constexpr std::uint64_t kEventCost = 20'000;
// With fewer instructions left the turn counts as used up: no script could do anything with them.
inline constexpr std::uint64_t kLeastInstructions = 5'000;

// `machine`: not the script but this PC is the reason (no memory left, a C library that calculates differently). On
// another PC the same script would go on, so whoever plays must not go on without it.
enum class Fault : std::uint8_t { none, error, instructions, memory, machine };
[[nodiscard]] std::string_view to_string(Fault fault) noexcept;

// What an engine throws when the PC cannot run scripts, now or at all.
struct MachineFault : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// A file of a mod's script besides the one that runs: script/lib/NAME.lua, which use("NAME") reads (#2953).
struct LibFile {
    std::string name{};  // is_id()
    std::string text{};
};
// What an engine runs: the text of main.lua or window.lua, and the files that it may use. It owns nothing.
struct ScriptText {
    template <class Text>
        requires std::convertible_to<const Text&, std::string_view>
    ScriptText(const Text& text, std::span<const LibFile> files = {})  // NOLINT(*-explicit-*): most are one text
        : main(text), lib(files) {}
    std::string_view main{};
    std::span<const LibFile> lib{};
    [[nodiscard]] std::size_t bytes() const noexcept {
        std::size_t out = main.size();
        for (const LibFile& file : lib) {
            out += file.text.size();
        }
        return out;
    }
};

struct EngineResult {
    Fault fault = Fault::none;
    std::string message{};           // "main.lua:3: ...", empty if there is no fault; the script chooses the words
    std::string traceback{};         // where in the script, for the log
    std::uint64_t instructions = 0;  // used
    std::uint32_t printed = 0;       // lines of print
    std::uint32_t events = 0;        // one bit per Event the script listens to
    std::uint32_t used = 0;          // one bit per file of ScriptText::lib that use() has run
    // The first use() that can never work, with its place as in `message`: no such file, or two that need each other.
    // Also when the script has caught it. For authors.
    std::string wrong_use{};
};

// Executes script texts. Every call starts from nothing: no value of the script lives on to the next event, so a
// loaded game goes on exactly like one that was never saved. Lasting values are the campaign's flags and counters.
class ScriptEngine {
public:
    ScriptEngine() = default;
    ScriptEngine(const ScriptEngine&) = delete;
    ScriptEngine& operator=(const ScriptEngine&) = delete;
    virtual ~ScriptEngine() = default;

    // Runs the text once without questions and commands and says which events it listens to.
    [[nodiscard]] virtual EngineResult load(const ScriptText& text, const Limits& limits) = 0;
    // Runs the text and then its function for this event; the calls go to `session`. Throws what the game threw while
    // it answered one of them.
    [[nodiscard]] virtual EngineResult run(const ScriptText& text, const EventInfo& event, ApiSession& session,
                                           const Limits& limits) = 0;
};

// Why and when a script was stopped, for the box to the player and for the save. No words of the script: it could write
// a false warning into the box (#710). They are in the log and in ScriptHost::detail().
struct ScriptStop {
    Fault fault = Fault::error;
    Event event = Event::turn_start;
    std::int64_t turn = 0;
    bool operator==(const ScriptStop&) const = default;
};
// "<fault> <event> <turn>" for a line of a save, and back; nothing = this program cannot have written it.
[[nodiscard]] std::string stop_words(const ScriptStop& stop);
[[nodiscard]] std::optional<ScriptStop> read_stop(std::span<const std::string_view> words);
// The stop as one sentence with fixed words, for the log and as the model of the box.
[[nodiscard]] std::string describe(const ScriptStop& stop);

// What a save has to keep of a script (its lasting values are flags and counters of the campaign).
struct ScriptState {
    std::optional<ScriptStop> stop{};
    std::int64_t turn = 0;  // the turn that the counts below belong to
    std::uint64_t instructions = 0;
    std::uint32_t messages = 0;
    std::uint32_t commands = 0;
    bool operator==(const ScriptState&) const = default;
};
// "<turn> <instructions> <messages> <commands>", without the stop, for a line of a save, and back.
[[nodiscard]] std::string state_words(const ScriptState& state);
[[nodiscard]] std::optional<ScriptState> read_state(std::span<const std::string_view> words);
// "main.lua:3: words" or "lib/words.lua:3: words" of Lua, or "line 3: words" of check_script_text(), as the file, the
// line and the words; no file = the one that was looked at, 0 = no line in it.
struct ScriptPlace {
    std::string_view file{};  // "main.lua", "lib/words.lua"
    std::uint32_t line = 0;
    std::string_view words{};
};
[[nodiscard]] ScriptPlace place_of(std::string_view message) noexcept;

// Why a text cannot be a script at all: too long, compiled code, broken UTF-8, or a person who reads it would see
// another one than Lua: characters that turn the writing, control characters but tab and the line ends 0x0A and
// 0x0D 0x0A, characters that nobody sees (but the joiners that languages and emoji need, behind a character that is no
// ASCII), brackets that look like the start or the end of a comment, letters from right to left with code behind them,
// piles of accents, and something behind wide gaps in a line. Letters of every language pass in comments. Empty if it
// can.
[[nodiscard]] std::string check_script_text(std::string_view text);
// The same for a script with its files, and that these are not too many, have names that use() can say, each once, and
// are not too long together.
[[nodiscard]] std::string check_script(const ScriptText& script);

// Words of a script for the log or an author's tool: always valid UTF-8, one line, nothing invisible and nothing that
// turns the direction of writing; everything else is shown as its number. Cut after `max_bytes`.
[[nodiscard]] std::string clean_text(std::string_view text, std::size_t max_bytes);

class ScriptHost {
public:
    ScriptHost() = default;
    // Neither copied nor moved, because notify() may be running in it. What a game keeps, copies and saves is state().
    ScriptHost(const ScriptHost&) = delete;
    ScriptHost& operator=(const ScriptHost&) = delete;
    // May go away while notify() runs, when an order leads to the next map: the orders behind that one are dropped.
    ~ScriptHost();

    // Loads the script. Returns "" when it runs, else a sentence why not, in fixed words; then there is no script.
    // `engine` must live as long as the host. In Classic nothing is looked at, the engine is never called. Refused
    // while notify() runs: a campaign that changes the map because of a command starts the next script after notify().
    // `lib`: the files that the text may use.
    [[nodiscard]] std::string start(GameMode mode, std::string text, ScriptEngine& engine, const Limits& limits = {},
                                    std::vector<LibFile> lib = {});
    // Goes on from a save, or from an earlier moment of the same game when a turn is taken back; call it after
    // start(). A script that is stopped in `state` stays stopped, any other one listens to its events again. Values
    // that a game cannot have written are brought into their limits. Does nothing while notify() runs, as start().
    void restore(ScriptState state);

    [[nodiscard]] bool wants(Event event) const noexcept {
        return ((events_ >> static_cast<unsigned>(event)) & 1U) != 0;
    }
    // Tells the script about a moment. Without a script (or when it does not listen) this is one bit test.
    void notify(const EventInfo& event, GameAccess& game) {
        if (wants(event.event)) {
            (void)dispatch(event, game);
        }
    }
    // The same for something that happens, which has a part of its own of the turn's work. False = there was no room
    // for it any more: nothing of it counts, also when the script had begun with it.
    [[nodiscard]] bool tell_happening(const EventInfo& event, GameAccess& game) {
        return !wants(event.event) || dispatch(event, game);
    }

    [[nodiscard]] const ScriptState& state() const noexcept { return state_; }
    // After a start() that failed: whose fault it was.
    [[nodiscard]] Fault start_fault() const noexcept { return start_fault_; }
    // Whether the events of this turn have used more than half of its instructions. Whoever tells about many moments
    // (the battles of a turn) stops there, so that an honest script always has enough left for the end of the turn.
    [[nodiscard]] bool half_used(std::int64_t turn) const noexcept {
        return state_.turn == turn && state_.instructions > limits_.instructions_per_turn / 2;
    }
    // What went wrong last, in the words of the script or of Lua (clean_text). For authors, never for the player's box
    // and not in the save.
    [[nodiscard]] const std::string& detail() const noexcept { return detail_; }

private:
    // False = something that happens, left out.
    [[nodiscard]] bool dispatch(const EventInfo& event, GameAccess& game);
    void stop(Fault fault, const EventInfo& event, std::string_view message, std::string_view traceback);

    std::uint32_t events_ = 0;      // one bit per event the script listens to; 0 = no script, or stopped
    std::uint32_t own_events_ = 0;  // the same, also while the script is stopped
    bool* gone_ = nullptr;          // set while notify() runs, which reads there whether this host still exists
    ScriptEngine* engine_ = nullptr;
    std::string text_;
    std::vector<LibFile> lib_;
    Limits limits_;
    ScriptState state_;
    std::string detail_;
    Fault start_fault_ = Fault::none;
    std::uint32_t printed_ = 0;  // lines in this turn; only the log depends on it, so it is not in the save
    // What the happenings of the turn have used. All of them are told at one go, so no save lies between two.
    struct Happenings {
        std::uint32_t told = 0;
        std::uint64_t instructions = 0;
        std::uint32_t commands = 0;
    };
    Happenings happenings_{};
};

}  // namespace openmoo2::scripting
