// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Lua side of the functions for scripts: `on`, `game`, `act`, and one room per event. Every check of a value is in
// campaign_api.cpp; this file only turns Lua values into plain ones and back.
#include "openmoo2/scripting/lua_engine.hpp"

#include <lauxlib.h>
#include <lua.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <functional>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/run_on_stack.hpp"
#include "room.hpp"

namespace openmoo2::scripting {

namespace {

// The name that a message of Lua begins with.
constexpr std::string_view chunk_name(Owner owner) noexcept {
    return owner == Owner::window ? "window.lua" : "main.lua";
}
constexpr std::uint64_t kUseCost = 40;   // looking for a file; reading it costs what compiling it does
constexpr std::uint64_t kPartCost = 40;  // a part only keeps a value, and a table has thousands of them
constexpr int kMaxArguments = 8;
constexpr std::size_t kMaxArgumentBytes = 256;  // longer texts are refused before they are copied

constexpr std::array<int, kEventCount> no_handlers() {
    std::array<int, kEventCount> out{};
    out.fill(LUA_NOREF);
    return out;
}

// How far use() is with a file of the script.
struct UsedFile {
    enum class State : std::uint8_t { unread, running, done, failed };
    State state = State::unread;
    int result = LUA_NOREF;  // what the file has returned
};

// What the functions of one room share. It outlives the room.
struct Script {
    ApiSession* session = nullptr;  // only while an event runs
    bool loading = true;            // the text itself runs; only then on() is allowed
    Owner owner = Owner::campaign;
    int version = 1;  // of the list of functions
    std::array<int, kEventCount> handlers = no_handlers();
    std::span<const LibFile> lib{};
    std::array<UsedFile, kMostLibFiles> files{};  // of `lib`, in its order
    std::size_t innermost = kMostLibFiles;        // the file whose text runs now, kMostLibFiles = none
    std::uint32_t used = 0;
    std::string wrong_use{};  // see EngineResult
};

Script& script_of(lua_State* lua) {
    return *static_cast<Script*>(lua_touserdata(lua, lua_upvalueindex(1)));
}

// The text on top of the stack, which is taken off: a key in the table of answers.
std::string take_key(lua_State* lua, int index) {
    std::size_t length = 0;
    const char* text = lua_type(lua, -1) == LUA_TSTRING ? lua_tolstring(lua, -1, &length) : nullptr;
    if (text == nullptr || length > kMaxArgumentBytes) {
        luaL_error(lua, "argument %d: an answer is a %s and no key of a text", index,
                   text == nullptr ? luaL_typename(lua, -1) : "text that is too long");
    }
    std::string out(text, length);
    lua_pop(lua, 1);
    return out;
}

// { "key", "key", closed = "key" }. Only these places are looked at, and no function of the script runs for it. One
// answer more than there may be is read, too, so that the check finds it; a hole is an error, or an answer would be
// missing without a word.
Answers read_answers(lua_State* lua, int index) {
    Answers out;
    bool hole = false;
    for (std::size_t i = 1; i <= kMostAnswers + 1; ++i) {
        if (lua_rawgeti(lua, index, static_cast<lua_Integer>(i)) == LUA_TNIL) {
            lua_pop(lua, 1);
            hole = true;
        } else if (hole) {
            luaL_error(lua, "argument %d: there is an answer %d but none before it", index, static_cast<int>(i));
        } else {
            out.keys.push_back(take_key(lua, index));
        }
    }
    lua_pushstring(lua, "closed");
    if (lua_rawget(lua, index) == LUA_TNIL) {
        luaL_error(lua, "argument %d: closed = \"...\" is missing, the answer that counts when the box is closed",
                   index);
    }
    out.closed = take_key(lua, index);
    return out;
}

// The argument as a plain value; raises an error for anything else. A table is one only where answers belong.
Value read_value(lua_State* lua, int index, bool answers) {
    switch (lua_type(lua, index)) {
        case LUA_TNIL:
            return std::monostate{};
        case LUA_TBOOLEAN:
            return lua_toboolean(lua, index) != 0;
        case LUA_TNUMBER:
            if (lua_isinteger(lua, index) == 0) {
                luaL_error(lua, "argument %d is not a whole number (use // to divide, or math.tointeger)", index);
            }
            return static_cast<std::int64_t>(lua_tointeger(lua, index));
        case LUA_TSTRING: {
            std::size_t length = 0;
            const char* text = lua_tolstring(lua, index, &length);
            if (length > kMaxArgumentBytes) {
                luaL_error(lua, "argument %d is a text of more than %d bytes", index,
                           static_cast<int>(kMaxArgumentBytes));
            }
            return std::string(text, length);
        }
        case LUA_TTABLE:
            if (answers) {
                return read_answers(lua, index);
            }
            [[fallthrough]];
        default:
            luaL_error(lua, "argument %d is a %s", index, luaL_typename(lua, index));
            return std::monostate{};  // not reached
    }
}

void push_value(lua_State* lua, const Value& value) {
    if (const auto* flag = std::get_if<bool>(&value)) {
        lua_pushboolean(lua, *flag ? 1 : 0);
    } else if (const auto* number = std::get_if<std::int64_t>(&value)) {
        lua_pushinteger(lua, *number);
    } else if (const auto* text = std::get_if<std::string>(&value)) {
        lua_pushlstring(lua, text->data(), text->size());
    } else {
        lua_pushnil(lua);
    }
}

// Asks the game. What it throws is no error of the script, which must neither catch it nor read its words: the program
// may be leaving the turn. No memory ends the script in guarded().
Expected<Value, std::string> ask_game(lua_State* lua, ApiSession& session, Function function,
                                      std::span<const Value> args) {
    std::exception_ptr thrown;
    try {
        return session.call(function, args);
    } catch (const std::bad_alloc&) {
        throw;
    } catch (...) {
        thrown = std::current_exception();
    }
    Room::of(lua).leave_with(lua, std::move(thrown));
}

// Every function of `game` and `act`; upvalue 2 is its number in the list.
int call_function(lua_State* lua) {
    Script& script = script_of(lua);
    const auto function = static_cast<Function>(lua_tointeger(lua, lua_upvalueindex(2)));
    Room::of(lua).charge(lua, info(function).part ? kPartCost : info(function).price);
    if (script.session == nullptr) {
        return luaL_error(lua, "%s can be used only while an event runs, inside a function given to on()",
                          std::string(info(function).name).c_str());
    }
    const int count = lua_gettop(lua);
    if (count > kMaxArguments) {
        return luaL_error(lua, "too many arguments: %d", count);
    }
    const std::span<const Param> params = info(function).params;
    std::vector<Value> args;
    for (int i = 1; i <= count; ++i) {
        const auto place = static_cast<std::size_t>(i - 1);
        args.push_back(read_value(lua, i, place < params.size() && params[place].kind == Kind::answers));
    }
    const Room::CallPlace place = Room::of(lua).place_of_call(lua);
    script.session->at_line(place.line, place.file);
    const Expected<Value, std::string> answer = ask_game(lua, *script.session, function, args);
    if (!answer) {
        return luaL_error(lua, "%s", answer.error().c_str());
    }
    push_value(lua, *answer);
    if (script.session->refused().empty()) {
        return 1;
    }
    lua_pushlstring(lua, script.session->refused().data(), script.session->refused().size());
    return 2;
}

// on(event, function): only while the text itself runs, once per event.
int call_on(lua_State* lua) {
    Script& script = script_of(lua);
    const std::string_view name = luaL_checkstring(lua, 1);
    luaL_checktype(lua, 2, LUA_TFUNCTION);
    if (!script.loading) {
        return luaL_error(lua, "on() cannot be used while an event runs");
    }
    for (std::size_t i = 0; i < kEventCount; ++i) {
        const auto event = static_cast<Event>(i);
        if (name == to_string(event) && has_event(script.owner, event, script.version)) {
            if (script.handlers.at(i) != LUA_NOREF) {
                return luaL_error(lua, "on(): '%s' has a function already", lua_tostring(lua, 1));
            }
            lua_settop(lua, 2);
            script.handlers.at(i) = luaL_ref(lua, LUA_REGISTRYINDEX);
            return 0;
        }
    }
    return luaL_error(lua, "on(): there is no event with this name");
}

// A use() that can never work: an error of the script, kept for the author with its place.
int refuse_use(lua_State* lua, Script& script, const std::string& why) {
    if (script.wrong_use.empty()) {
        const Room::CallPlace place = Room::of(lua).place_of_call(lua);
        script.wrong_use = place.line == 0 ? why : std::format("{}:{}: {}", place.file, place.line, why);
    }
    return luaL_error(lua, "%s", why.c_str());
}

// Marks a file as running; without done() it has failed, whatever way its text was left.
class RunningFile {
public:
    RunningFile(Script& script, std::size_t place)
        : script_(script), file_(script.files.at(place)), around_(std::exchange(script.innermost, place)) {
        file_.state = UsedFile::State::running;
        script.used |= 1U << place;
    }
    RunningFile(const RunningFile&) = delete;
    RunningFile& operator=(const RunningFile&) = delete;
    ~RunningFile() {
        script_.innermost = around_;
        if (file_.state == UsedFile::State::running) {
            file_.state = UsedFile::State::failed;
        }
    }
    void done(int result) noexcept {
        file_.result = result;
        file_.state = UsedFile::State::done;
    }

private:
    Script& script_;
    UsedFile& file_;
    std::size_t around_;  // the file that has asked for it
};

// use("NAME"): what the file script/lib/NAME.lua returns. Its text runs once in a room, at the first call; everybody
// gets the same value.
int call_use(lua_State* lua) {
    Script& script = script_of(lua);
    Room& room = Room::of(lua);
    room.charge(lua, kUseCost);
    std::size_t length = 0;
    const char* text = lua_type(lua, 1) == LUA_TSTRING ? lua_tolstring(lua, 1, &length) : nullptr;
    const std::string_view name = text == nullptr ? std::string_view{} : std::string_view(text, length);
    if (!is_id(name)) {
        return refuse_use(
            lua, script,
            "use(): the name of a file must be a text of small letters, digits and _, without script/lib/ "
            "and .lua");
    }
    const auto at = std::ranges::find(script.lib, name, &LibFile::name);
    if (at == script.lib.end()) {
        return refuse_use(lua, script, std::format("use(): there is no file script/lib/{}.lua", name));
    }
    const auto place = static_cast<std::size_t>(at - script.lib.begin());
    const UsedFile& file = script.files.at(place);
    switch (file.state) {
        case UsedFile::State::done:
            lua_rawgeti(lua, LUA_REGISTRYINDEX, file.result);
            return 1;
        case UsedFile::State::failed:
            return luaL_error(lua, "use(): script/lib/%s.lua has ended with a mistake before", at->name.c_str());
        case UsedFile::State::running:
            return refuse_use(lua, script,
                              script.innermost == place
                                  ? std::format("use(): script/lib/{}.lua needs itself", name)
                                  : std::format("use(): script/lib/{}.lua and script/lib/{}.lua need each other", name,
                                                script.lib[script.innermost].name));
        case UsedFile::State::unread:
            break;
    }
    lua_settop(lua, 1);
    RunningFile running(script, place);
    room.compile(lua, std::format("lib/{}.lua", name), at->text);
    lua_call(lua, 0, 1);
    lua_pushvalue(lua, -1);
    running.done(luaL_ref(lua, LUA_REGISTRYINDEX));
    return 1;
}

int read_only(lua_State* lua) {
    return luaL_error(lua, "game and act are read-only");  // as it always was: a script can read these words
}
int read_only_window(lua_State* lua) {
    return luaL_error(lua, "game, page and act are read-only");
}

// Makes `game`, `act` or `page`: an empty table that shows the functions through a hidden, locked metatable.
void push_functions(lua_State* lua, Script& script, std::string_view table) {
    lua_newtable(lua);
    lua_newtable(lua);  // the metatable
    lua_newtable(lua);  // the functions
    for (const FunctionInfo& row : functions()) {
        if (table_of(row) == table && row.is_for(script.owner, script.version)) {
            lua_pushlightuserdata(lua, &script);
            lua_pushinteger(lua, static_cast<lua_Integer>(row.function));
            lua_pushcclosure(lua, guarded<call_function>, 2);
            lua_setfield(lua, -2, std::string(row.name).c_str());
        }
    }
    lua_setfield(lua, -2, "__index");
    lua_pushcfunction(lua, script.owner == Owner::window ? read_only_window : read_only);
    lua_setfield(lua, -2, "__newindex");
    lua_pushboolean(lua, 0);
    lua_setfield(lua, -2, "__metatable");
    lua_setmetatable(lua, -2);
}

void install(lua_State* lua, Script& script) {
    push_functions(lua, script, "game");
    lua_setglobal(lua, "game");
    push_functions(lua, script, "act");
    lua_setglobal(lua, "act");
    if (script.owner == Owner::window) {  // the others have no parts: then there is not even the name
        push_functions(lua, script, "page");
        lua_setglobal(lua, "page");
    }
    lua_pushlightuserdata(lua, &script);
    lua_pushcclosure(lua, guarded<call_on>, 1);
    lua_setglobal(lua, "on");
    if (has_use(script.owner, script.version)) {
        lua_pushlightuserdata(lua, &script);
        lua_pushcclosure(lua, guarded<call_use>, 1);
        lua_setglobal(lua, "use");
    }
    lua_pushinteger(lua, script.version);
    lua_setglobal(lua, "API_VERSION");
}

// The table a function gets: only the fields that belong to the event.
void push_event(lua_State* lua, const EventInfo& event) {
    const auto text = [lua](const char* name, const std::string& value) {
        if (!value.empty()) {
            lua_pushlstring(lua, value.data(), value.size());
            lua_setfield(lua, -2, name);
        }
    };
    lua_newtable(lua);
    lua_pushinteger(lua, event.turn);
    lua_setfield(lua, -2, "turn");
    if (event.event == Event::battle_start || event.event == Event::battle_round) {
        text("place", event.place);
        text("attacker", event.attacker);
        text("defender", event.defender);
    }
    if (event.event == Event::battle_round) {
        lua_pushinteger(lua, event.round);
        lua_setfield(lua, -2, "round");
    }
    if (event.event == Event::goal_reached) {
        text("goal", event.goal);
    }
    const auto number = [lua](const char* name, std::int64_t value) {
        lua_pushinteger(lua, value);
        lua_setfield(lua, -2, name);
    };
    if (event.event == Event::panel) {
        text("screen", event.screen);
        if (event.colony > 0) {
            number("colony", event.colony);
        }
    }
    if (event.event == Event::answered) {
        number("who", event.who);
        text("question", event.question);
        text("answer", event.answer);
    }
    if (event.event == Event::turn_end && event.left_out >= 0) {
        number("left_out", event.left_out);
    }
    if (event.event == Event::colony_founded || event.event == Event::colony_lost) {
        number("who", event.who);
        number("star", event.star);
        number("planet", event.planet);
        lua_pushboolean(lua, event.outpost ? 1 : 0);
        lua_setfield(lua, -2, "outpost");
    }
    if (event.event == Event::technology_known) {
        number("who", event.who);
        number("technology", event.technology);
    }
    if (event.event == Event::battle_fought) {
        number("star", event.star);
        number("attacker", event.attacks);
        number("defender", event.defends);
        number("winner", event.winner);
    }
    if (event.event == Event::press) {
        text("button", event.button);
        number("number", event.number);
    }
}

// The deepest script needs 228 KB (656 KB in a debug build); a question of the game comes on top. Threads of the
// system have as little as 512 KB when nobody says a size.
constexpr std::size_t kScriptStack = std::size_t{2} * 1024 * 1024;

// Runs `work` on a stack of a stated size and throws what it threw.
EngineResult on_own_stack(const std::function<EngineResult()>& work) {
    EngineResult result;
    if (const std::string why = run_on_stack(kScriptStack, [&] { result = work(); }); !why.empty()) {
        throw MachineFault(why);
    }
    return result;
}

class LuaEngine final : public ScriptEngine {
public:
    EngineResult load(const ScriptText& text, const Limits& limits) override {
        return on_own_stack([&] { return load_here(text, limits); });
    }
    EngineResult run(const ScriptText& text, const EventInfo& event, ApiSession& session,
                     const Limits& limits) override {
        return on_own_stack([&] { return run_here(text, event, session, limits); });
    }

private:
    static EngineResult load_here(const ScriptText& text, const Limits& limits) {
        Script script = script_for(text, limits);
        Room room(limits);
        EngineResult result = prepare(room, script, text.main);
        result.events = events_of(script);
        return with_notes(std::move(result), script);
    }

    static EngineResult run_here(const ScriptText& text, const EventInfo& event, ApiSession& session,
                                 const Limits& limits) {
        Script script = script_for(text, limits);
        Room room(limits);
        EngineResult result = prepare(room, script, text.main);
        const int handler = script.handlers.at(static_cast<std::size_t>(event.event));
        if (result.fault != Fault::none || handler == LUA_NOREF) {
            return with_notes(std::move(result), script);
        }
        script.loading = false;
        script.session = &session;
        result = room.protect([&](lua_State* lua) {
            lua_rawgeti(lua, LUA_REGISTRYINDEX, handler);
            push_event(lua, event);
            lua_call(lua, 1, 0);
        });
        result.events = events_of(script);
        return with_notes(std::move(result), script);
    }

    static Script script_for(const ScriptText& text, const Limits& limits) {
        // check_script() allows no more; whoever calls without it gets the first ones.
        return {.owner = limits.owner,
                .version = limits.api_version(),
                .lib = text.lib.first(std::min(text.lib.size(), kMostLibFiles))};
    }
    // The result with what use() has noted.
    static EngineResult with_notes(EngineResult result, Script& script) {
        result.used = script.used;
        result.wrong_use = std::move(script.wrong_use);
        return result;
    }

    // One bit for each moment that the text has named a function for.
    static std::uint32_t events_of(const Script& script) {
        std::uint32_t out = 0;
        for (std::size_t i = 0; i < kEventCount; ++i) {
            out |= script.handlers.at(i) != LUA_NOREF ? 1U << i : 0U;
        }
        return out;
    }

    // Puts the functions in and runs the text, which names its functions with on().
    static EngineResult prepare(Room& room, Script& script, std::string_view text) {
        EngineResult result = room.protect([&script](lua_State* lua) { install(lua, script); });
        return result.fault == Fault::none ? room.run(chunk_name(script.owner), text) : result;
    }
};

}  // namespace

std::unique_ptr<ScriptEngine> make_lua_engine() {
    return std::make_unique<LuaEngine>();
}

}  // namespace openmoo2::scripting
