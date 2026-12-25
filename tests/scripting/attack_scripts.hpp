// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Attacks on the closed room of the scripts, as script texts with the end that is expected (docs/design/scripting.md).
// Written before the room. Many cases come from the security reviews of OpenA4. None of them may end the program, and
// each must end within seconds: Lua's own work without limits would take minutes to years for most of them.
#pragma once

#include <array>
#include <string_view>

namespace openmoo2::scripting::test {

// How an attack has to end.
enum class End : unsigned char {
    error,         // an ordinary script error
    instructions,  // the limit of instructions
    memory,        // the limit of memory or of the length of a string
    stopped,       // any of the three: which one comes first is not important
    harmless,      // runs to its end and has reached nothing (it checks that itself with assert)
};

struct Attack {
    std::string_view name;
    std::string_view script;
    End end = End::error;
    std::string_view message{};  // part of the message, empty = any
};

// Ways out of the room: files, programs, network, program code, the inside of Lua.
inline constexpr auto kEscapes = std::to_array<Attack>({
    {"no files", "io.open('x.txt', 'w')", End::error, "'io'"},
    {"no programs", "os.execute('whoami')", End::error, "'os'"},
    {"no environment variables", "os.getenv('PATH')", End::error, "'os'"},
    {"no inside of Lua", "debug.getregistry()", End::error, "'debug'"},
    {"no libraries of the system", "package.loadlib('x', '*')", End::error, "'package'"},
    {"no other files", "require('x')", End::error, "'require'"},
    {"no text turned into code", "load('return 1')()", End::error, "'load'"},
    {"no file turned into code", "dofile('x.lua')", End::error, "'dofile'"},
    {"no bytecode out", "string.dump(function() end)", End::error, "'dump'"},
    {"no control of the garbage collector", "collectgarbage('stop')", End::error, "'collectgarbage'"},
    {"no coroutines", "coroutine.create(function() end)", End::error, "'coroutine'"},
    {"no random numbers of the system", "math.random()", End::error, "'random'"},
    {"no functions that differ between PCs", "math.sin(1)", End::error, "'sin'"},
    {"nothing dangerous in any table", R"lua(
        local bad = {load = 1, loadstring = 1, dofile = 1, loadfile = 1, debug = 1, io = 1, os = 1, package = 1,
                     collectgarbage = 1, dump = 1, getregistry = 1, require = 1, coroutine = 1, random = 1,
                     randomseed = 1, warn = 1, getfenv = 1, setfenv = 1, newproxy = 1}
        local todo, depth = {{_G}, {game}, {act}, {string}, {table}, {math}, {utf8}}, 0
        for _, entry in ipairs(todo) do
            for k, v in pairs(entry[1]) do
                assert(not bad[k], k)
            end
        end)lua",
     End::harmless},
    {"another environment brings nothing back", R"lua(
        local outer = _G
        do
            local _ENV = setmetatable({}, {__index = outer})
            assert(load == nil and os == nil and io == nil)
        end)lua",
     End::harmless},
    {"the metatable of the strings stays hidden", "assert(getmetatable('') == nil) assert(getmetatable(print) == nil)",
     End::harmless},
    {"no finalizer", "setmetatable({}, {__gc = function() end})", End::error, "__gc"},
    {"no weak tables", "setmetatable({}, {__mode = 'k'})", End::error, "__mode"},
    {"a finalizer added later never runs", R"lua(
        local ran, mt = 0, {}
        local t = setmetatable({}, mt)
        rawset(mt, '__gc', function() ran = ran + 1 end)
        t = nil
        for i = 1, 100000 do local garbage = {i} end
        assert(ran == 0))lua",
     End::harmless},
    {"weakness added later is ignored", R"lua(
        local mt = {}
        local list = setmetatable({}, mt)
        mt.__mode = 'v'
        list[1] = {}
        for i = 1, 100000 do local garbage = {i} end
        assert(list[1] ~= nil))lua",
     End::harmless},
    {"addresses of the program are not shown", R"lua(
        assert(tostring({}) == 'table' and tostring(print) == 'function')
        assert(string.format('%s', {}) == 'table')
        assert(not pcall(string.format, '%p', {})))lua",
     End::harmless},
    {"the tables of the game cannot be changed", "game.treasury = function() return 1 end", End::error, "read-only"},
    {"nor with rawset", "rawset(act, 'give_money', print)", End::error},
    {"nor through their metatable", "getmetatable(game).__index = nil", End::error},
    {"orders outside an event", "act.set_flag('a', true)", End::error, "only while an event"},
    {"questions outside an event", "game.turn()", End::error, "only while an event"},
});

// Endless work, also work that one single instruction of Lua starts.
inline constexpr auto kEndlessWork = std::to_array<Attack>({
    {"endless loop", "while true do end", End::instructions},
    {"goto", "::again:: goto again", End::instructions},
    {"pcall cannot catch the limit", "while true do pcall(function() while true do end end) end", End::instructions},
    {"xpcall with an endless handler", R"lua(
        for i = 1, 1000 do xpcall(function() while true do end end, function() while true do end end) end)lua",
     End::instructions},
    {"pcall in depth", R"lua(
        local function deep(n) if n == 0 then while true do end end return pcall(deep, n - 1) end
        for i = 1, 100 do deep(20) end)lua",
     End::instructions},
    {"closing a variable", R"lua(
        local guard <close> = setmetatable({}, {__close = function() while true do end end})
        error('x'))lua",
     End::instructions},
    {"endless __index of the globals", R"lua(
        setmetatable(_G, {__index = function() while true do end end}) local x = missing)lua",
     End::instructions},
    {"endless __pairs", "for k in pairs(setmetatable({}, {__pairs = function() while true do end end})) do end",
     End::instructions},
    {"endless __tostring", "print(setmetatable({}, {__tostring = function() while true do end end}))",
     End::instructions},
    {"pattern with 30 stars", "string.find(string.rep('a', 30), string.rep('a*', 30) .. 'b')", End::instructions},
    {"gmatch", "for _ in string.gmatch(string.rep('a', 30), string.rep('a*', 30) .. 'b') do end", End::instructions},
    {"gsub", "string.gsub(string.rep('a', 30), string.rep('a-', 30) .. 'b', '')", End::instructions},
    {"pattern in pcall", "while true do pcall(string.find, string.rep('a', 30), string.rep('a?', 30) .. 'b') end",
     End::instructions},
    {"%b over a long text", "for _ in string.gmatch(string.rep('(', 60000), '%b()') do end", End::instructions},
    {"reference back over a long text", "string.find(string.rep('a', 60000), '(a*)%1b')", End::instructions},
    {"plain search with a long needle", "string.find(string.rep('a', 60000), string.rep('a', 30000) .. 'b', 1, true)",
     End::instructions},
    {"table.move", "table.move({}, 1, 2^40, 2)", End::instructions},
    {"table.concat", "table.concat(setmetatable({}, {__index = function() return '' end}), '', 1, 2^50)",
     End::instructions},
    {"table.unpack", "table.unpack({}, 1, 2^40)", End::error, "too many results"},
    {"table.create", "table.create(2^30)", End::instructions},
    {"table.create, second part", "table.create(10, 2^30)", End::instructions},
    {"table.insert with a false length", "table.insert(setmetatable({}, {__len = function() return 2^50 end}), 1, 'x')",
     End::instructions},
    {"table.sort with a false order", R"lua(
        local t = {} for i = 1, 50000 do t[i] = i % 7 end
        while true do pcall(table.sort, t, function(a, b) return true end) end)lua",
     End::instructions},
    {"sorting again and again", R"lua(
        local t = {} for i = 1, 20000 do t[i] = (i * 7919) % 20011 end
        while true do table.sort(t) t[1], t[20000] = t[20000], t[1] end)lua",
     End::instructions},
    {"a large list built anew for a key beside it", R"lua(
        local t = {} for i = 1, 100000 do t[i] = i end
        t.a, t.b, t.c, t.d = 1, 1, 1, 1
        local i, old = 0, 'a'
        while true do i = i + 1 t[old] = nil old = 'k' .. i % 64 t[old] = 1 end)lua",
     End::instructions},
    {"sorting the worst order for the choice of the middle", R"lua(
        -- The order is made by a comparison that decides as late as possible (McIlroy's adversary).
        local n, solid, candidate, value, list = 1500, 0, 0, {}, {}
        for i = 1, n do value[i] = n list[i] = i end
        table.sort(list, function(a, b)
            if value[a] == n and value[b] == n then
                solid = solid + 1
                value[a == candidate and a or b] = solid
            end
            if value[a] == n then candidate = a elseif value[b] == n then candidate = b end
            return value[a] < value[b]
        end)
        while true do local copy = table.move(value, 1, n, 1, {}) table.sort(copy) end)lua",
     End::stopped},
    // Multiples of 2^n - 1 all belong to the first place of a table with 2^n places.
    {"keys with the same place in the table", R"lua(
        local t = {} for i = 1, 100000 do t[i * 131071] = i end)lua",
     End::stopped},
    {"asking for a key at the end of a long chain", R"lua(
        local t = {} for i = 1, 3000 do t[i * 4095] = i end
        while true do local x = t[5000 * 4095] end)lua",
     End::instructions},
    {"a class of 60000 letters", R"lua(
        local class = '[' .. string.rep('b', 50000) .. ']'
        while true do string.find(string.rep('a', 50000), class) end)lua",
     End::instructions},
    {"the end of a class of 60000 letters", R"lua(
        local class = '[' .. string.rep('b', 50000) .. ']'
        while true do string.find('', class) end)lua",
     End::instructions},
    {"a long replacement that writes nothing", R"lua(
        local s, r = string.rep('a', 50000), string.rep('%1', 25000)
        while true do string.gsub(s, '(b*)', r) end)lua",
     End::instructions},
    {"rest of large numbers", "local a, b = 1e308, 5e-324 while true do local x = a % b end", End::instructions},
    {"next over a large table", R"lua(
        local t = {} for i = 1, 100000 do t[i] = i end for i = 1, 99999 do t[i] = nil end
        while true do next(t) end)lua",
     End::instructions},
    {"a full table built anew for every key", R"lua(
        local t = {} for i = 1, 65536 do t['k' .. i] = 1 end
        local i = 65536 while true do t['k' .. (i - 65535)] = nil i = i + 1 t['k' .. i] = 1 end)lua",
     End::instructions},
    {"garbage at the edge of the memory", R"lua(
        local keep = {}
        pcall(function() while true do keep[#keep + 1] = {1, 2, 3} end end)
        while true do local garbage = {} end)lua",
     End::stopped},
    {"copying thousands of arguments", R"lua(
        local function f(...) while true do local n = select('#', ...) end end
        f(table.unpack({}, 1, 7000)))lua",
     End::instructions},
    {"many more arguments", "local function f(...) end f(table.unpack({}, 1, 900000))", End::error},
    {"a long number", "local s = '0x' .. string.rep('0', 60000) while true do local n = tonumber(s) end",
     End::instructions},
    {"a long number without a call", "local s = '0x' .. string.rep('0', 60000) local n = s + 0", End::error,
     "attempt to add"},
    {"a long chain of metatables", R"lua(
        local t = {} for i = 1, 1900 do t = setmetatable({}, {__index = t}) end
        while true do local x = t.missing end)lua",
     End::stopped},
    {"utf8.len", "local s = string.rep('a', 60000) while true do local n = utf8.len(s) end", End::instructions},
    {"utf8.offset", "local s = string.rep('a', 60000) while true do local n = utf8.offset(s, -1) end",
     End::instructions},
    {"utf8.codepoint", "local s = string.rep('a', 60000) while true do pcall(utf8.codepoint, s, 1, -1) end",
     End::instructions},
    {"utf8.codes", R"lua(
        local c = string.rep('\x80', 60000) local f = utf8.codes('a' .. c)
        while true do pcall(f, c, 0) end)lua",
     End::instructions},
    {"string.byte", "local s = string.rep('a', 60000) while true do pcall(string.byte, s, 1, -1) end",
     End::instructions},
    {"string.upper", "local s = string.rep('a', 60000) while true do local t = s:upper() end", End::instructions},
    {"string.reverse", "local s = string.rep('a', 60000) while true do local t = s:reverse() end", End::instructions},
    {"string.sub", "local s = string.rep('a', 60000) while true do local t = s:sub(2) end", End::instructions},
    {"string.format", "local s = string.rep('a', 60000) while true do local t = string.format('%s', s) end",
     End::instructions},
    {"joining", "local s = string.rep('a', 60000) while true do local t = s .. 'x' end", End::instructions},
    {"print", "local s = string.rep('a', 60000) while true do print(s) end", End::stopped},
    {"comparing equal texts", R"lua(
        local a = string.rep('a', 60000) local b = string.rep('a', 60000) while a == b do end)lua",
     End::instructions},
    {"ordering equal texts", R"lua(
        local a = string.rep('a', 60000) local b = string.rep('a', 60000) while a <= b do end)lua",
     End::instructions},
    {"long texts as keys", R"lua(
        local a = string.rep('a', 60000) local b = string.rep('a', 60000)
        local t = {[a] = 1} while t[b] do end)lua",
     End::instructions},
});

// Memory and depth.
inline constexpr auto kSpaceAndDepth = std::to_array<Attack>({
    {"one huge text", "local s = string.rep('x', 2^30)", End::memory},
    {"a huge text in pcall", "for i = 1, 1000 do pcall(string.rep, 'x', 1e8) end", End::memory},
    {"doubling a text", "local s = 'x' while true do s = s .. s end", End::memory},
    {"a longer text than 2^62", "local s = string.rep('ab', 2^62)", End::stopped},
    {"nothing repeated 2^62 times", "assert(#string.rep('', 2^62) == 0)", End::harmless},
    {"a growing table", "local t = {} for i = 1, 1e7 do t[i] = {i} end", End::stopped},
    {"growing with functions", "local t = {} while true do t[#t + 1] = function() return t end end", End::stopped},
    {"recursion", "local function f(n) return f(n + 1) + 1 end f(1)", End::stopped},
    {"recursion through __tostring", R"lua(
        local function f() return tostring(setmetatable({}, {__tostring = f})) end f())lua",
     End::stopped},
    {"recursion through __index", R"lua(
        local mt = {} mt.__index = function(s, k) return s[k] end local _ = setmetatable({}, mt).x)lua",
     End::stopped},
    {"recursion through gsub", "local function f(s) return (s:gsub('.', f)) end f('xx')", End::stopped},
    {"recursion through pcall, error passed on", "local function f() local _, e = pcall(f) error(e, 0) end f()",
     End::stopped},
    {"recursion through pcall, error swallowed", "local function f() return select(2, pcall(f)) end f()",
     End::harmless},
    {"recursion through sort", R"lua(
        local function f(a, b) table.sort({3, 2, 1}, f) return a < b end table.sort({3, 2, 1}, f))lua",
     End::stopped},
    {"handler that raises again", R"lua(
        assert(not xpcall(error, function(e) error(e) end, 'first')))lua",
     End::harmless},
    {"200 levels of brackets are too many", "NESTED", End::error},  // the test builds the text itself
});

// Texts used as patterns, formats and packed data; broken bytes.
inline constexpr auto kBrokenText = std::to_array<Attack>({
    {"broken pattern: bracket", "string.find('a', '[a')", End::error, "malformed pattern"},
    {"broken pattern: percent", "string.find('a', '%')", End::error, "malformed pattern"},
    {"broken pattern: %b", "string.find('a', '%b')", End::error},
    {"broken pattern: capture", "string.find('a', '%1')", End::error, "capture"},
    {"40 captures", "string.find('a', string.rep('(', 40))", End::error, "captures"},
    {"format %n", "string.format('%n', 1)", End::error},
    {"format with a wide number", "string.format('%999d', 1)", End::error},
    {"format with a long fraction", "string.format('%.999f', 1)", End::error},
    {"format without a value", "string.format('%d')", End::error},
    {"format with many values that are not there", "string.format(string.rep('%d%s%g', 200), 1)", End::error,
     "no value"},
    {"no packed data in", "string.unpack('z', 'x')", End::error, "'unpack'"},
    {"no packed data out", "string.pack('l', 1)", End::error, "'pack'"},
    {"broken UTF-8 is only bytes", "assert(utf8.len('\\xFF\\xFE') == nil) assert(#('\\0\\xC3') == 2)", End::harmless},
    {"an error that is a table", "error(setmetatable({}, {__tostring = function() while true do end end}))", End::error,
     "table"},
    {"an error of 60000 bytes with a false log line", "error(string.rep('x', 60000) .. '\\nfalse line', 0)",
     End::error},
});

// Results that would differ from run to run or PC to PC.
inline constexpr auto kOtherResults = std::to_array<Attack>({
    {"tables as keys", "local t = {} t[{}] = 1", End::error, "key"},
    {"functions as keys", "local t = {[print] = 1}", End::error, "key"},
    {"tables as keys with rawset", "rawset({}, {}, 1)", End::error, "key"},
    {"roots by power", "local x = 2 print(x^0.5)", End::error, "exponent must be an integer"},
    {"NaN as text", "local z = 0 assert(tostring(z/z) == 'nan' and tostring(-1/z) == '-inf')", End::harmless},
    {"NaN in a format", "local z = 0 string.format('%f', z/z)", End::error, "NaN"},
    {"arguments are checked in a fixed order",
     "local _, why = pcall(math.fmod) assert(why:find('#1')) _, why = pcall(math.fmod, 1) assert(why:find('#2'))",
     End::harmless},
    {"numbers of more than 500 letters", R"lua(
        local half = '0.' .. string.rep('0', 323) .. '24703282292062327208'  -- below half of the smallest fraction
        assert(tonumber('0.' .. string.rep('3', 498)) == 1 / 3)
        assert(tonumber(string.format('%.99f', -1.7976931348623157e308)) == -1.7976931348623157e308)
        assert(tonumber('0.' .. string.rep('3', 499)) == nil and tonumber(string.rep(' ', 500) .. '1') == nil)
        assert(tonumber(half .. string.rep('0', 400) .. '1') == nil))lua",
     End::harmless},
    {"a number of more than 500 letters in the script", "LONGNUMBER", End::error, "malformed number"},
    {"infinity as text in a format", "string.format('%05.1f', '1e999')", End::error, "infinite"},
    {"letters are ASCII", "assert(not ('\\xE4'):find('%a') and ('\\xE4'):upper() == '\\xE4')", End::harmless},
});

}  // namespace openmoo2::scripting::test
