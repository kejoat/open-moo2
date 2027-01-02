// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Start, events and end of a script. No Lua in here.
#include "openmoo2/scripting/script_host.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <exception>
#include <format>
#include <new>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::scripting {

namespace {

constexpr std::uint32_t kAllEvents = (1U << kEventCount) - 1U;
constexpr std::uint32_t kAllHappenings = [] {
    std::uint32_t out = 0;
    for (std::size_t i = 0; i < kEventCount; ++i) {
        out |= is_happening(static_cast<Event>(i)) ? 1U << i : 0U;
    }
    return out;
}();
constexpr std::size_t kMaxDetailBytes = 500;
constexpr std::size_t kMaxTracebackBytes = 2000;
constexpr std::array<std::string_view, 5> kFaultNames{"none", "error", "instructions", "memory", "machine"};
constexpr std::int64_t kMostSaved = 1'000'000'000;  // turns and counts in a save

// A whole number from 0 to kMostSaved.
std::optional<std::int64_t> saved_number(std::string_view s) {
    std::int64_t out = 0;
    const auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), out);
    const bool whole = !s.empty() && error == std::errc{} && end == s.data() + s.size();
    return whole && out >= 0 && out <= kMostSaved ? std::optional{out} : std::nullopt;
}

// What an exception that left the engine means. Called inside of a catch block.
EngineResult of_exception() {
    try {
        throw;
    } catch (const MachineFault& error) {
        return {.fault = Fault::machine, .message = error.what()};
    } catch (const std::bad_alloc&) {
        return {.fault = Fault::machine, .message = "this PC has no memory left"};
    } catch (const std::exception& error) {
        return {.fault = Fault::error, .message = std::format("the script cannot be run: {}", error.what())};
    }
}

}  // namespace

std::string_view to_string(Fault fault) noexcept {
    switch (fault) {
        case Fault::none:
            return "none";
        case Fault::error:
            return "error in the script";
        case Fault::instructions:
            return "too much work";
        case Fault::memory:
            return "too much memory";
        case Fault::machine:
            return "this PC cannot run it";
    }
    return "?";
}

// A date before the start of a game (a changed save) gives a turn below 0, which counts nothing.
std::string stop_words(const ScriptStop& stop) {
    return std::format("{} {} {}", kFaultNames[static_cast<std::size_t>(stop.fault) % kFaultNames.size()],
                       to_string(stop.event), std::max<std::int64_t>(stop.turn, 0));
}

std::optional<ScriptStop> read_stop(std::span<const std::string_view> words) {
    if (words.size() != 3) {
        return std::nullopt;
    }
    const auto fault = std::ranges::find(kFaultNames, words[0]);
    const auto turn = saved_number(words[2]);
    for (std::size_t i = 0; i < kEventCount; ++i) {
        const auto event = static_cast<Event>(i);
        // The moments of a window are none that a save knows.
        if (!has_event(Owner::window, event) && to_string(event) == words[1] && turn && fault != kFaultNames.end() &&
            fault != kFaultNames.begin()) {
            return ScriptStop{.fault = static_cast<Fault>(fault - kFaultNames.begin()), .event = event, .turn = *turn};
        }
    }
    return std::nullopt;
}

std::string state_words(const ScriptState& state) {
    return std::format("{} {} {} {}", std::max<std::int64_t>(state.turn, 0), state.instructions, state.messages,
                       state.commands);
}

std::optional<ScriptState> read_state(std::span<const std::string_view> words) {
    if (words.size() != 4) {
        return std::nullopt;
    }
    const auto turn = saved_number(words[0]), instructions = saved_number(words[1]);
    const auto messages = saved_number(words[2]), commands = saved_number(words[3]);
    if (!turn || !instructions || !messages || !commands) {
        return std::nullopt;
    }
    return ScriptState{.turn = *turn,
                       .instructions = static_cast<std::uint64_t>(*instructions),
                       .messages = static_cast<std::uint32_t>(*messages),
                       .commands = static_cast<std::uint32_t>(*commands)};
}

ScriptPlace place_of(std::string_view message) noexcept {
    // "lib/words.lua:", the name of a file that use() has read; empty = there is none at the start.
    constexpr std::string_view kLib = "lib/", kEnding = ".lua:";
    std::string_view lib;
    if (const std::size_t end = message.find(kEnding); message.starts_with(kLib) && end != std::string_view::npos &&
                                                       end > kLib.size() &&
                                                       is_id(message.substr(kLib.size(), end - kLib.size()))) {
        lib = message.substr(0, end + kEnding.size());
    }
    for (const std::string_view head :
         {std::string_view{"main.lua:"}, std::string_view{"window.lua:"}, std::string_view{"line "}, lib}) {
        if (head.empty() || !message.starts_with(head)) {
            continue;
        }
        const std::string_view rest = message.substr(head.size());
        std::uint32_t line = 0;
        const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), line);
        const auto used = static_cast<std::size_t>(end - rest.data());
        if (error == std::errc{} && rest.substr(used).starts_with(": ")) {
            return {.file = head.ends_with(':') ? message.substr(0, head.size() - 1) : std::string_view{},
                    .line = line,
                    .words = rest.substr(used + 2)};
        }
    }
    return {.words = message};
}

std::string describe(const ScriptStop& stop) {
    return std::format("script stopped in turn {} at {}: {}", stop.turn, to_string(stop.event), to_string(stop.fault));
}

ScriptHost::~ScriptHost() {
    if (gone_ != nullptr) {
        *gone_ = true;
    }
}

std::string check_script(const ScriptText& script) {
    if (std::string why = check_script_text(script.main); !why.empty()) {
        return why;
    }
    if (script.lib.size() > kMostLibFiles) {
        return std::format("the script has {} files in lib, at most {} are allowed", script.lib.size(), kMostLibFiles);
    }
    for (std::size_t i = 0; i < script.lib.size(); ++i) {
        const LibFile& file = script.lib[i];
        const std::span<const LibFile> before = script.lib.first(i);
        if (!is_id(file.name) || std::ranges::find(before, file.name, &LibFile::name) != before.end()) {
            return std::format("file {} in lib has a name that is not allowed, or that another one has", i + 1);
        }
        if (const std::string why = check_script_text(file.text); !why.empty()) {
            const ScriptPlace place = place_of(why);
            return place.line == 0 ? std::format("lib/{}.lua: {}", file.name, why)
                                   : std::format("lib/{}.lua:{}: {}", file.name, place.line, place.words);
        }
    }
    if (script.bytes() > kMaxScriptBytes) {
        return std::format("the script has {} bytes with its files, at most {} are allowed", script.bytes(),
                           kMaxScriptBytes);
    }
    return {};
}

std::string ScriptHost::start(GameMode mode, std::string text, ScriptEngine& engine, const Limits& limits,
                              std::vector<LibFile> lib) {
    if (gone_ != nullptr) {
        OPENMOO2_LOG_ERROR("scripting", "script not started: the last one is still busy; start it after notify()");
        return "another script is still busy";
    }
    events_ = 0;
    own_events_ = 0;
    engine_ = nullptr;
    text_.clear();
    lib_.clear();
    limits_ = {};
    state_ = {};
    detail_.clear();
    start_fault_ = Fault::none;
    printed_ = 0;
    happenings_ = {};
    if (mode == GameMode::classic) {
        return "Classic runs no scripts";
    }
    if (std::string why = check_script({text, lib}); !why.empty()) {
        OPENMOO2_LOG_ERROR("scripting", "script not started: {}", why);
        start_fault_ = Fault::error;
        return why;
    }
    EngineResult result;
    try {
        result = engine.load({text, lib}, limits);
    } catch (const std::exception&) {
        result = of_exception();
    }
    if (result.fault != Fault::none) {
        detail_ = clean_text(result.message, kMaxDetailBytes);
        start_fault_ = result.fault;
        OPENMOO2_LOG_ERROR("scripting", "script not started: {}: {}; {}", to_string(result.fault), detail_,
                           clean_text(result.traceback, kMaxTracebackBytes));
        return std::format("the script cannot be used: {}", to_string(result.fault));
    }
    engine_ = &engine;
    text_ = std::move(text);
    lib_ = std::move(lib);
    limits_ = limits;
    own_events_ = result.events & kAllEvents;
    events_ = own_events_;
    // Always and not only in a busy turn, so that its author meets the limit.
    if ((own_events_ & kAllHappenings) != 0) {
        limits_.instructions_per_turn -= std::min(limits_.instructions_per_turn, kHappeningsInstructions);
        limits_.commands_per_turn -= std::min(limits_.commands_per_turn, kHappeningsCommands);
    }
    OPENMOO2_LOG_INFO("scripting", "script started: {} bytes, events {:#x}, {} instructions",
                      ScriptText(text_, lib_).bytes(), events_, result.instructions);
    return {};
}

void ScriptHost::restore(ScriptState state) {
    if (gone_ != nullptr) {
        OPENMOO2_LOG_ERROR("scripting",
                           "state of a script not taken over: the script is busy; restore it after notify()");
        return;
    }
    state_ = state;
    state_.instructions = std::min(state_.instructions, limits_.instructions_per_turn);
    state_.messages = std::min(state_.messages, limits_.messages_per_turn);
    state_.commands = std::min(state_.commands, limits_.commands_per_turn);
    events_ = state_.stop ? 0 : own_events_;  // a stop that came after this state is taken back, too
    if (state_.stop) {
        if (state_.stop->fault == Fault::none || state_.stop->fault > Fault::machine) {
            state_.stop->fault = Fault::error;
        }
        if (static_cast<std::size_t>(state_.stop->event) >= kEventCount) {
            state_.stop->event = Event::turn_start;
        }
    }
}

bool ScriptHost::dispatch(const EventInfo& event, GameAccess& game) {
    if (gone_ != nullptr) {
        // A command of the script caused this moment. Answering it here could go round in circles for ever.
        OPENMOO2_LOG_WARN("scripting", "event {} in turn {} dropped: the script is still busy", to_string(event.event),
                          event.turn);
        return true;
    }
    if (event.turn != state_.turn) {
        state_ = {.turn = event.turn};  // a new turn: all counts from 0 (a stopped script never comes here)
        printed_ = 0;
        happenings_ = {};
    }
    const bool happening = is_happening(event.event);
    std::uint64_t& spent = happening ? happenings_.instructions : state_.instructions;
    std::uint32_t& commands = happening ? happenings_.commands : state_.commands;
    const std::uint64_t per_turn = happening ? kHappeningsInstructions : limits_.instructions_per_turn;
    const std::uint32_t commands_per_turn = happening ? kHappeningsCommands : limits_.commands_per_turn;
    const std::uint64_t per_event = happening ? kHappeningInstructions : limits_.instructions;
    const std::uint64_t used = std::min(spent + kEventCost, per_turn);
    Limits limits = limits_;
    limits.instructions = std::min(per_event, per_turn - used);
    limits.print_lines = std::min(limits.print_lines, limits_.print_lines_per_turn - printed_);
    if (happening && (happenings_.told >= kMostHappenings || per_turn - used < kLeastInstructions)) {
        OPENMOO2_LOG_INFO("scripting", "event {} in turn {} left out: {} are told, {} instructions used",
                          to_string(event.event), event.turn, happenings_.told, spent);
        return false;
    }
    if (per_turn - used < kLeastInstructions) {
        stop(Fault::instructions, event,
             std::format("more than {} instructions in one turn", limits_.instructions_per_turn), "");
        return true;
    }
    happenings_.told += happening ? 1U : 0U;

    // Busy until this function is left, on every way out: a turn that the player drops while an order is carried out
    // leaves by an exception of the program's own, which is no std::exception and goes on from here. When the host
    // itself went away in the meantime (`gone`), nothing of it may be touched: another one may stand in its place.
    struct Busy {
        Busy(bool*& place, bool& gone) : place_(place), gone_(gone) { place_ = &gone_; }
        Busy(const Busy&) = delete;
        Busy& operator=(const Busy&) = delete;
        ~Busy() {
            if (!gone_) {
                place_ = nullptr;
            }
        }

    private:
        bool*& place_;
        bool& gone_;
    };
    bool gone = false;
    const Busy busy(gone_, gone);
    ApiSession session(game, limits_.messages_per_turn - state_.messages, commands_per_turn - commands, limits_.owner,
                       limits_.version);
    EngineResult result;
    try {
        result = engine_->run({text_, lib_}, event, session, limits);
    } catch (const std::exception&) {
        result = of_exception();
    }
    if (gone) {
        return true;
    }
    // At most the limit, although the last look at the count comes a little late: restore() must change nothing.
    spent = used + std::min(result.instructions, per_turn - used);
    printed_ += std::min(result.printed, limits.print_lines);
    if (happening && result.fault == Fault::instructions && limits.instructions < per_event) {
        // It had less than every other of its kind may have: the turn was too full, not the script at fault.
        spent = per_turn;
        OPENMOO2_LOG_INFO("scripting", "event {} in turn {} left out: no room for the whole of it",
                          to_string(event.event), event.turn);
        return false;
    }
    if (result.fault != Fault::none) {
        stop(result.fault, event, result.message, result.traceback);
        return true;
    }
    state_.messages += static_cast<std::uint32_t>(session.messages());
    commands += static_cast<std::uint32_t>(session.commands().size());

    // Only now, after the script has ended well, its commands reach the game, in their order.
    OPENMOO2_LOG_DEBUG("scripting", "event {} in turn {}: {} commands, {} instructions", to_string(event.event),
                       event.turn, session.commands().size(), result.instructions);
    try {
        for (const Command& command : session.commands()) {
            const std::string why = game.apply(command);
            if (gone) {
                OPENMOO2_LOG_INFO("scripting",
                                  "the script went away with its order {}; what it ordered after it is dropped",
                                  info(command.function).name);
                return true;
            }
            if (!why.empty()) {
                OPENMOO2_LOG_WARN("scripting", "command {} in turn {} refused: {}", info(command.function).name,
                                  event.turn, clean_text(why, kMaxDetailBytes));
            }
        }
    } catch (const std::exception& error) {
        const bool no_memory = dynamic_cast<const std::bad_alloc*>(&error) != nullptr;
        if (gone) {
            OPENMOO2_LOG_ERROR("scripting", "a command of a script that went away with it could not be carried out: {}",
                               log::untrusted(error.what(), kMaxDetailBytes));
            return true;
        }
        stop(no_memory ? Fault::machine : Fault::error, event,
             std::format("a command could not be carried out: {}", error.what()), "");
    }
    return true;
}

void ScriptHost::stop(Fault fault, const EventInfo& event, std::string_view message, std::string_view traceback) {
    events_ = 0;
    state_.stop = ScriptStop{.fault = fault, .event = event.event, .turn = event.turn};
    detail_ = clean_text(message, kMaxDetailBytes);
    OPENMOO2_LOG_ERROR("scripting", "{}; the game goes on without it: {}; {}", describe(*state_.stop), detail_,
                       clean_text(traceback, kMaxTracebackBytes));
}

}  // namespace openmoo2::scripting
