// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The closed room: one Lua state with the allowed library, counted instructions and counted memory (adapted from
// OpenA4's sandbox). A room lives for one event and then goes away with everything in it. The first fault ends it.
// Internal to this layer: nobody outside sees Lua.
#include <lauxlib.h>
#include <lua.h>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <string_view>

#include "openmoo2/scripting/script_host.hpp"

namespace openmoo2::scripting {

// Instructions between two looks at the count; limits are kept to this step.
inline constexpr int kHookInterval = 1000;
// Bytes that cost one instruction when C code copies, compares or reads them.
inline constexpr std::uint64_t kBytesPerInstruction = 16;
// Instructions that compiling one byte of a script costs.
inline constexpr std::uint64_t kCompileCost = 4;
// Longest line a script may print into the log; Limits says how many.
inline constexpr std::size_t kMaxPrintBytes = 200;

class Room {
public:
    using Block = std::function<void(lua_State* lua)>;
    using PrintSink = std::function<void(std::string_view line)>;

    // Makes the state and puts the library in. Throws std::runtime_error if that fails, for example because a library
    // has switched the decimal point of the C library to another character.
    explicit Room(const Limits& limits, PrintSink print = {});
    Room(const Room&) = delete;
    Room& operator=(const Room&) = delete;
    ~Room() = default;

    // Compiles the text (never compiled code) and runs it. Instructions add up over all calls of a room.
    EngineResult run(std::string_view chunk_name, std::string_view text);
    // Runs code of the program inside the room, protected and counted like a script. `block` may raise Lua errors and
    // throw std::exceptions; both become a fault. Throws what leave_with() was given.
    EngineResult protect(const Block& block);

    [[nodiscard]] std::size_t memory_used() const noexcept { return used_; }
    // Full collections of garbage so far, for the tests: each takes some milliseconds when the memory is full.
    [[nodiscard]] std::size_t full_collections() const noexcept;

    // For the functions of the library and the engine, which only have the lua_State.
    [[nodiscard]] static Room& of(lua_State* lua) noexcept;
    // Adds work that Lua's own count does not see; raises the end of the script when the limit is reached.
    void charge(lua_State* lua, std::uint64_t amount);
    void charge_bytes(lua_State* lua, std::uint64_t bytes) { charge(lua, bytes / kBytesPerInstruction); }
    [[nodiscard]] const Limits& limits() const noexcept { return limits_; }
    // Whether the script is being ended because of a limit.
    [[nodiscard]] bool aborting() const noexcept { return abort_ != Fault::none; }
    // Ends the script because the program itself got no memory (std::bad_alloc in a function of the library).
    [[noreturn]] static void raise_out_of_memory(lua_State* lua);
    // Ends the script because the game threw an exception that is not the script's business: no pcall keeps it, and
    // protect() throws it again when Lua is in order.
    [[noreturn]] void leave_with(lua_State* lua, std::exception_ptr thrown);
    // Writes one printed line, or drops it when there were too many.
    void print(std::string_view line);
    // For a function that runs a further text of the script: compiles it as run() does, with the same charge, and
    // leaves it on the stack. A mistake in it is raised.
    void compile(lua_State* lua, const std::string& chunk_name, std::string_view text);
    // The line of the script that calls the running function, 0 = none, and its file, which is valid while the script
    // stands there. The program's own look: nothing is charged, for the count stands in saves (#3022).
    struct CallPlace {
        std::uint32_t line = 0;
        std::string_view file{};  // the chunk_name
    };
    [[nodiscard]] CallPlace place_of_call(lua_State* lua) noexcept;

private:
    static void* allocate(void* user, void* ptr, std::size_t old_size, std::size_t new_size) noexcept;
    static void count_hook(lua_State* lua, lua_Debug* debug);
    static int message_handler(lua_State* lua);
    static int run_block(lua_State* lua);
    static void match_steps(lua_State* lua, std::size_t steps);
    static void compare_bytes(std::size_t bytes);
    [[noreturn]] void leave(lua_State* lua);
    void note_place(lua_State* lua, int level);
    void end(Fault fault) noexcept;
    void refuse(void* ptr, std::size_t old_size, std::size_t new_size) noexcept;
    void add_silently(std::uint64_t amount) noexcept;
    void add_bytes_silently(std::uint64_t bytes) noexcept;

    Limits limits_;
    PrintSink print_;
    std::uint32_t printed_ = 0;

    std::uint64_t executed_ = 0;
    std::uint64_t spare_bytes_ = 0;  // charged bytes that do not make a whole instruction yet
    Fault abort_ = Fault::none;
    bool failed_ = false;
    bool traced_ = false;  // note_place() has noted the place of the first error or of the end
    struct Tracing;
    bool tracing_ = false;  // the program itself looks where the script was: not the script's work
    std::string traceback_;
    std::exception_ptr thrown_;  // see leave_with()

    // Memory. Lua collects its garbage after a refusal and asks again; only the second refusal is final.
    std::size_t used_ = 0;
    bool refusal_pending_ = false;
    void* refused_ptr_ = nullptr;
    std::size_t refused_old_ = 0;
    std::size_t refused_new_ = 0;
    std::size_t refused_collections_ = 0;  // full collections until then; the second try comes right after the next one
    bool system_refused_ = false;          // not the limit: the PC itself has no memory
    std::size_t refused_string_ = 0;       // length of a text refused because it is too long
    std::size_t string_header_ = 0;        // bytes of a string object besides its text, measured at the start
    std::size_t last_string_bytes_ = 0;

    // Closes the state also when the constructor throws (#712). Behind the members above, because closing counts
    // memory.
    struct Close {
        void operator()(lua_State* lua) const noexcept { lua_close(lua); }
    };
    std::unique_ptr<lua_State, Close> state_;
    lua_State* lua_ = nullptr;  // the same without ownership
};

// Turns std::exceptions of a C function into Lua errors. Lua is compiled as C++, its own errors are exceptions of
// another type and pass through. The message is copied first, so that no C++ object is alive when Lua raises. No memory
// is not an error that a script may catch: it would go on differently than on another PC.
int raise_exception(lua_State* lua, const char* what);
template <int (*Function)(lua_State*)>
int guarded(lua_State* lua) {
    char message[256];  // NOLINT(*-avoid-c-arrays)
    bool out_of_memory = false;
    try {
        return Function(lua);
    } catch (const std::bad_alloc&) {
        out_of_memory = true;
    } catch (const std::exception& error) {
        const std::string_view what = error.what();
        const std::size_t length = what.copy(message, sizeof(message) - 1);
        message[length] = '\0';
    }
    if (out_of_memory) {
        Room::raise_out_of_memory(lua);
    }
    return raise_exception(lua, message);
}

// Puts the allowed part of Lua's library into the state (room_library.cpp). Called once, protected.
void open_room_library(lua_State* lua);

}  // namespace openmoo2::scripting
