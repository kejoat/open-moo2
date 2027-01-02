// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// State, memory, instruction count and protected calls of the closed room.
#include "room.hpp"

#include <lauxlib.h>
#include <openmoo2_lua.h>

#include <algorithm>
#include <array>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <format>
#include <limits>
#include <stdexcept>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::scripting {

namespace {

// Room above the limit once the end because of memory is certain, so that the error can travel up.
constexpr std::size_t kUnwindReserve = std::size_t{1024} * 1024;
constexpr std::size_t kMaxErrorText = 500;

// The room whose call runs on this thread (compare_bytes gets no lua_State to find it).
thread_local Room* running_room = nullptr;

// Error object as text, without metamethods and without memory of the state.
std::string error_text(lua_State* lua, int index) {
    if (lua_type(lua, index) == LUA_TSTRING) {
        std::size_t length = 0;
        const char* text = lua_tolstring(lua, index, &length);
        return clean_text(std::string_view(text, length), kMaxErrorText);
    }
    if (lua_isinteger(lua, index) != 0) {
        return std::format("{}", lua_tointeger(lua, index));
    }
    return std::format("(the error is a {})", lua_typename(lua, lua_type(lua, index)));
}

// Why fractions would be written, read or calculated differently here than on other PCs, null if they would not. An old
// C library rounds a middle up instead of to the even digit; any library or driver can change the decimal point or the
// way the processor rounds. Lua's own formats have signs that std::to_chars does not know, so the C library stays.
const char* number_fault() {
    const std::lconv* conventions = std::localeconv();
    if (conventions == nullptr || std::string_view(conventions->decimal_point) != ".") {
        return "the C library does not use '.' as decimal point";
    }
    // volatile: calculated now, not by the compiler
    const volatile double one = 1.0;
    const volatile double half_step = 0x1p-53;
    const volatile double smallest_normal = std::numeric_limits<double>::min();
    if (one + half_step > one || one + half_step * 1.5 <= one) {
        return "the processor does not round to the nearest fraction";
    }
    if (smallest_normal * 0.5 <= 0.0) {
        return "the processor drops very small fractions";
    }
    std::array<char, 64> text{};
    std::snprintf(text.data(), text.size(), "%.0f %.0f %.1f %.17g", one * 0.5, one * 1.5, one * 0.25, one + 0x1p-17);
    if (std::string_view(text.data()) != "0 2 0.2 1.0000076293945312") {
        return "the C library rounds fractions differently when it writes them";
    }
    // Exactly between two fractions, a little more, and a little less.
    if (std::strtod("1.00000000000000011102230246251565404236316680908203125", nullptr) > one ||
        std::strtod("1.00000000000000011102230246251565404236316680908203126", nullptr) <= one ||
        std::strtod("0x1.7ffffffffffffffp-1074", nullptr) != std::numeric_limits<double>::denorm_min()) {
        return "the C library rounds fractions differently when it reads them";
    }
    return nullptr;
}

int on_panic(lua_State* lua) {
    // Only possible when code of the program touches the state outside run() and protect().
    throw std::runtime_error("Lua error outside a protected call: " + error_text(lua, -1));
}

}  // namespace

int raise_exception(lua_State* lua, const char* what) {
    return luaL_error(lua, "%s", what);
}

Room& Room::of(lua_State* lua) noexcept {
    return **static_cast<Room**>(lua_getextraspace(lua));
}

// Lua's allocator with a limit.
void* Room::allocate(void* user, void* ptr, std::size_t old_size, std::size_t new_size) noexcept {
    Room& room = *static_cast<Room*>(user);
    const std::size_t old_bytes = ptr != nullptr ? old_size : 0;  // without a block old_size is the kind of object
    if (new_size == 0) {
        std::free(ptr);  // NOLINT(*-no-malloc,*-owning-memory): Lua's allocator works like realloc
        room.used_ -= old_bytes;
        return nullptr;
    }
    // Lua's second try for a refused request: the same one, right after it has collected all garbage. Lua does not try
    // again for its stack; an equal request that comes later belongs to a script that has caught the error.
    const bool retry = room.refusal_pending_ && ptr == room.refused_ptr_ && old_size == room.refused_old_ &&
                       new_size == room.refused_new_ && room.lua_ != nullptr &&
                       openmoo2_lua_full_collections(room.lua_) == room.refused_collections_ + 1;
    // Texts are limited in length, so that no single instruction or C function works on more than that.
    const bool new_string = ptr == nullptr && old_size == LUA_TSTRING;
    std::size_t length = 0;
    if (new_string) {
        room.last_string_bytes_ = new_size;
        length = new_size > room.string_header_ + 1 ? new_size - room.string_header_ - 1 : 0;
    }
    const bool too_long = new_string && length > room.limits_.string_length;
    if (too_long || new_size > old_bytes) {
        const bool ending = room.abort_ != Fault::none && !room.refusal_pending_;
        const std::size_t limit = room.limits_.memory + (ending ? kUnwindReserve : 0);
        const std::size_t grow = new_size > old_bytes ? new_size - old_bytes : 0;
        if (too_long || room.used_ > limit || grow > limit - room.used_) {
            if (too_long && room.abort_ == Fault::none) {
                room.refused_string_ = length;
            }
            room.refuse(ptr, old_size, new_size);
            return nullptr;
        }
    }
    void* block = std::realloc(ptr, new_size);  // NOLINT(*-no-malloc,*-owning-memory)
    if (block == nullptr) {
        // The PC has no memory. The script ends at once, without a second try: collecting garbage at another moment
        // than on other PCs would change what is made anew later, and with it the count of instructions.
        room.system_refused_ = true;
        room.end(Fault::memory);
        return nullptr;
    }
    room.used_ = room.used_ - old_bytes + new_size;
    // Filling a new block, or copying a table that grows, is work that the count does not see. Nothing may be raised
    // here: the next look at the count ends the script.
    if (new_size > old_bytes) {
        room.add_bytes_silently(new_size);
    }
    if (room.refusal_pending_) {
        // The second try worked: no fault. Any other success means that Lua has given up on the refused one.
        if (retry) {
            room.abort_ = Fault::none;
            room.refused_string_ = 0;
            room.refusal_pending_ = false;
        } else {
            room.end(Fault::memory);
        }
    }
    return block;
}

// Notes a request beyond the limit. After the first one Lua collects garbage and asks again.
void Room::refuse(void* ptr, std::size_t old_size, std::size_t new_size) noexcept {
    if (refusal_pending_) {
        end(Fault::memory);  // collecting garbage did not help, or Lua has given up on the first one
        return;
    }
    // A script that keeps its memory just below the limit would force a collection for every small object, so it costs
    // what it looks through. That alone can end the script.
    if (abort_ == Fault::none) {
        add_silently(used_ / kBytesPerInstruction);
    }
    if (abort_ == Fault::none) {
        abort_ = Fault::memory;
        refusal_pending_ = true;
        refused_ptr_ = ptr;
        refused_old_ = old_size;
        refused_new_ = new_size;
        refused_collections_ = lua_ != nullptr ? openmoo2_lua_full_collections(lua_) : 0;
    }
}

// The script is over for this reason, whatever it catches. The hook comes after every instruction from now on, and Lua
// does no more work for the script: it must not cost anything after its end (#947). Only marks the state and never
// leaves the running code, so it may be called at any place; the next instruction or step leaves (#1058). There is one
// thread per room, because coroutines are missing.
void Room::end(Fault fault) noexcept {
    abort_ = fault;
    refusal_pending_ = false;
    if (lua_ != nullptr) {
        lua_sethook(lua_, count_hook, LUA_MASKCOUNT, 1);
        openmoo2_lua_end(lua_);
    }
}

std::size_t Room::full_collections() const noexcept {
    return openmoo2_lua_full_collections(lua_);
}

void Room::add_silently(std::uint64_t amount) noexcept {
    if (tracing_) {
        return;  // the program's own work
    }
    executed_ += std::min(amount, std::numeric_limits<std::uint64_t>::max() - executed_);
    if (executed_ > limits_.instructions && abort_ == Fault::none && lua_ != nullptr) {
        end(Fault::instructions);
    }
}

// Keeps the rest below one instruction, so that no amount is free, however small the pieces are.
void Room::add_bytes_silently(std::uint64_t bytes) noexcept {
    spare_bytes_ += bytes;  // no overflow: texts and tables are limited by the memory of the room
    add_silently(spare_bytes_ / kBytesPerInstruction);
    spare_bytes_ %= kBytesPerInstruction;
}

// Leaves the code of a script that is over. A pcall that catches this runs one more instruction at most.
void Room::leave(lua_State* lua) {
    end(abort_);
    // No handler sees this error, so the place is noted here. Only when there is room on the stack: Lua has to be in
    // order wherever a step is charged, but its stack may be full.
    if (lua_checkstack(lua, LUA_MINSTACK) != 0) {
        note_place(lua, 0);
    }
    openmoo2_lua_leave(lua);
    std::abort();  // not reached
}

void Room::leave_with(lua_State* lua, std::exception_ptr thrown) {
    thrown_ = std::move(thrown);
    end(Fault::error);
    leave(lua);
}

void Room::raise_out_of_memory(lua_State* lua) {
    Room& room = of(lua);
    room.system_refused_ = true;
    room.end(Fault::memory);
    room.leave(lua);
}

void Room::count_hook(lua_State* lua, lua_Debug* /*debug*/) {
    Room& room = of(lua);
    if (room.abort_ == Fault::none) {
        room.add_silently(static_cast<std::uint64_t>(kHookInterval));
    }
    if (room.abort_ != Fault::none) {
        room.leave(lua);
    }
}

void Room::charge(lua_State* lua, std::uint64_t amount) {
    if (abort_ == Fault::none) {
        add_silently(amount);
    }
    if (abort_ != Fault::none) {
        leave(lua);
    }
}

// Steps of the pattern matcher and of loops over tables (port patches): without them one line with "a*a*a*..." would
// freeze the game.
void Room::match_steps(lua_State* lua, std::size_t steps) {
    void* user = nullptr;
    // Other states (tests) are left alone, and so are a state that is still being made and the search for names in
    // message_handler(). The room comes from the allocator: the state itself does not know it from the first moment.
    if (lua_getallocf(lua, &user) != allocate) {
        return;
    }
    Room& room = *static_cast<Room*>(user);
    if (room.lua_ != nullptr && !room.tracing_) {
        room.charge(lua, steps);
    }
}

// Work inside one instruction, as bytes (port patches): comparing, copying, searching.
void Room::compare_bytes(std::size_t bytes) {
    if (running_room != nullptr) {
        running_room->add_bytes_silently(bytes);
    }
}

// While it lives, steps are not charged: the program itself looks where the script was, at most 22 calls and the names
// of the library. An error of Lua ends it too: functions given to <close> run after that, and they are charged.
struct Room::Tracing {
    explicit Tracing(Room& room) : flag(room.tracing_) { flag = true; }
    Tracing(const Tracing&) = delete;
    Tracing& operator=(const Tracing&) = delete;
    ~Tracing() { flag = false; }
    bool& flag;
};

Room::CallPlace Room::place_of_call(lua_State* lua) noexcept {
    const Tracing looking(*this);
    lua_Debug where{};
    // Level 0 is the running function of the program; the first above it that has a line is the script's.
    for (int level = 1; lua_getstack(lua, level, &where) != 0; ++level) {
        if (lua_getinfo(lua, "Sl", &where) != 0 && where.currentline > 0) {
            std::string_view file(where.source, where.srclen);
            file.remove_prefix(file.starts_with('=') ? 1 : 0);  // the mark of a name, see compile()
            return {.line = static_cast<std::uint32_t>(where.currentline), .file = file};
        }
    }
    return {};
}

// Notes where the script was; the error itself stays as it is.
int Room::message_handler(lua_State* lua) {
    Room& room = of(lua);
    if (room.refusal_pending_) {
        room.end(Fault::memory);  // an error travels: a refusal that is still open is final
    }
    room.note_place(lua, 1);  // 0 is this function
    return 1;
}

// Only for the first error: thousands of variables that are closed after it can make one each.
void Room::note_place(lua_State* lua, int level) {
    if (std::exchange(traced_, true)) {
        return;
    }
    {
        const Tracing tracing(*this);
        luaL_traceback(lua, lua, nullptr, level);
    }
    std::size_t length = 0;
    const char* text = lua_tolstring(lua, -1, &length);
    try {
        traceback_.assign(text != nullptr ? text : "", length);
    } catch (const std::exception&) {
        traceback_.clear();
    }
    lua_pop(lua, 1);
}

int Room::run_block(lua_State* lua) {
    const auto* block = static_cast<const Block*>(lua_touserdata(lua, 1));
    lua_settop(lua, 0);
    (*block)(lua);
    return 0;
}

Room::Room(const Limits& limits, PrintSink print) : limits_(limits), print_(std::move(print)) {
    // Checked for every room, because a library may change these things at any time.
    if (const char* fault = number_fault(); fault != nullptr) {
        throw MachineFault(std::format("{}, scripts would calculate differently", fault));
    }
    // The library is not the script's work: it is put in with a count of its own, and the first blocks of the state
    // belong to it.
    limits_.instructions = 1'000'000;
    [[maybe_unused]] static const bool installed = [] {
        openmoo2_lua_set_step_function(match_steps);
        openmoo2_lua_set_compare_function(compare_bytes);
        return true;
    }();
    state_.reset(openmoo2_lua_newstate(allocate, this));
    lua_ = state_.get();
    if (lua_ == nullptr) {
        throw MachineFault(std::format("no Lua state within {} bytes", limits_.memory));
    }
    *static_cast<Room**>(lua_getextraspace(lua_)) = this;
    lua_atpanic(lua_, on_panic);

    const EngineResult setup = protect([this](lua_State* lua) {
        openmoo2_lua_disable_weak_tables(lua);
        // How long the head of a string object is in this build: 100 bytes are always a new object.
        const std::string probe(100, '-');
        lua_pushlstring(lua, probe.data(), probe.size());
        string_header_ = last_string_bytes_ - probe.size() - 1;
        lua_pop(lua, 1);
        open_room_library(lua);
    });
    if (setup.fault != Fault::none) {
        throw MachineFault(std::format("the room for scripts could not be made: {}", setup.message));
    }
    limits_.instructions = limits.instructions;
    executed_ = 0;
    spare_bytes_ = 0;
}

void Room::compile(lua_State* lua, const std::string& chunk_name, std::string_view text) {
    const std::string name = "=" + chunk_name;
    charge(lua, text.size() * kCompileCost);  // work that the count does not see
    if (luaL_loadbufferx(lua, text.data(), text.size(), name.c_str(), "t") != LUA_OK) {
        lua_error(lua);
    }
}

EngineResult Room::run(std::string_view chunk_name, std::string_view text) {
    const std::string name(chunk_name);
    return protect([&](lua_State* lua) {
        compile(lua, name, text);
        lua_call(lua, 0, 0);
    });
}

EngineResult Room::protect(const Block& block) {
    if (failed_) {
        return {.fault = Fault::error, .message = "the script has already ended"};
    }
    traceback_.clear();
    traced_ = false;
    lua_sethook(lua_, count_hook, LUA_MASKCOUNT, kHookInterval);
    lua_pushcfunction(lua_, message_handler);
    lua_pushcfunction(lua_, guarded<run_block>);
    lua_pushlightuserdata(lua_, const_cast<Block*>(&block));  // NOLINT(*-const-cast): read back as const
    Room* const outer = std::exchange(running_room, this);
    const int status = lua_pcall(lua_, 1, 0, 1);
    running_room = outer;
    if (thrown_ != nullptr) {
        failed_ = true;
        lua_settop(lua_, 0);
        std::rethrow_exception(std::exchange(thrown_, nullptr));
    }

    EngineResult result{.instructions = executed_, .printed = printed_};
    if (abort_ == Fault::instructions || (status == LUA_OK && executed_ > limits_.instructions)) {
        // The second case: silent charges after the last look at the count.
        result.fault = Fault::instructions;
        result.message = std::format("more than {} instructions in one event", limits_.instructions);
    } else if (abort_ == Fault::memory || status == LUA_ERRMEM) {
        result.fault = Fault::memory;
        if (system_refused_) {
            result.fault = Fault::machine;
            result.message = "this PC has no memory left";
        } else if (refused_string_ != 0) {
            result.message =
                std::format("a text of {} bytes, at most {} are allowed", refused_string_, limits_.string_length);
        } else {
            result.message = std::format("more than {} bytes of memory", limits_.memory);
        }
    } else if (status != LUA_OK) {
        result.fault = Fault::error;
        result.message = error_text(lua_, -1);
    }
    if (result.fault != Fault::none) {
        failed_ = true;
        result.traceback = traceback_;
    }
    lua_settop(lua_, 0);
    return result;
}

void Room::print(std::string_view line) {
    if (printed_ >= limits_.print_lines) {
        return;
    }
    ++printed_;
    const std::string text = clean_text(line, kMaxPrintBytes);
    if (print_) {
        print_(text);
    } else {
        OPENMOO2_LOG_INFO("scripting", "print: {}", text);
    }
}

}  // namespace openmoo2::scripting
