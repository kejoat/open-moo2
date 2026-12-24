// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Scripts that make single instructions of Lua do much work. Each one repeats a small piece ROUNDS times; the piece has
// to cost at least `least` instructions, or the limit of instructions means nothing. Found by the review (#636) and by
// trying every function and operator with values that are hard for it. The numbers are prices, not times, so the tests
// give the same result on every PC; room_measure_test.cpp measures the times of the same list.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace openmoo2::scripting::test {

struct HiddenWork {
    std::string_view name;
    std::string_view script;
    double least = 0;  // instructions for one round
};

// The script with a number of rounds; {FILL} becomes a long piece of a function that does nothing.
inline std::string with_rounds(const HiddenWork& work, std::uint64_t rounds) {
    std::string script(work.script);
    const auto replace = [&script](std::string_view mark, const std::string& text) {
        for (std::size_t at = script.find(mark); at != std::string::npos; at = script.find(mark, at + text.size())) {
            script.replace(at, mark.size(), text);
        }
    };
    replace("ROUNDS", std::to_string(rounds));
    if (script.find("{FILL}") != std::string::npos) {
        std::string fill;
        for (int i = 0; i < 6000; ++i) {
            fill += "g=h ";
        }
        replace("{FILL}", fill);
    }
    return script;
}

// #657 and #659: elements and keys that are looked for through long chains.
inline constexpr auto kHiddenInTables = std::to_array<HiddenWork>({
    {"key through 99 tables with 63 keys in one place", R"lua(
        local t = {}
        for d = 1, 99 do
            local next = {} for k = 1, 63 do next[k * 63 + 63 * 64] = 1 end
            t = setmetatable(next, {__index = t})
        end
        for i = 1, ROUNDS do local a = t[63000] end)lua",
     5000},
    {"the same for writing", R"lua(
        local t = {}
        for d = 1, 99 do
            local next = {} for k = 1, 63 do next[k * 63 + 63 * 64] = 1 end
            t = setmetatable(next, {__newindex = t})
        end
        for i = 1, ROUNDS do t[63000] = nil end)lua",
     5000},
    {"table.unpack through 99 tables", R"lua(
        local t = {} for d = 1, 99 do t = setmetatable({}, {__index = t}) end
        for i = 1, ROUNDS do table.unpack(t, 1, 100) end)lua",
     9000},
    {"table.move through 99 tables", R"lua(
        local t = {} for d = 1, 99 do t = setmetatable({}, {__index = t}) end
        for i = 1, ROUNDS do table.move(t, 1, 100, 1, {}) end)lua",
     9000},
    // The keys that Lua asks for one after the other when it looks for the end of a list in a table without order.
    {"length of a table made for it", R"lua(
        local t, j, r = table.create(0, 100), 2, 0x4D4F4F32
        t[1] = 1
        while j < 1 << 61 do t[j] = 1 j = 2 * j + (r & 1) r = r >> 1 end
        for i = 1, ROUNDS do local n = #t end)lua",
     100},
    {"next over places that are empty", R"lua(
        local t = {} for i = 1, 4096 do t[i] = i end for i = 1, 4095 do t[i] = nil end
        for i = 1, ROUNDS do next(t) end)lua",
     4000},
});

// #658: everything that an error costs.
inline constexpr auto kHiddenInErrors = std::to_array<HiddenWork>({
    {"an error", "for i = 1, ROUNDS do pcall(error) end", 200},
    {"an error with a handler", "for i = 1, ROUNDS do xpcall(error, function() end) end", 200},
    {"a wrong argument while _G is full", R"lua(
        local rep, pcall = string.rep, pcall
        string.rep = nil
        for i = 1, 32768 do _G[i] = true end
        for i = 1, ROUNDS do pcall(rep) end)lua",
     150},
    {"an error inside of 5000 calls", R"lua(
        local function deep(n)
            if n > 0 then return deep(n - 1) + 0 end
            for i = 1, ROUNDS do pcall(error) end
            return 0
        end
        deep(5000))lua",
     1300},
    {"an error that names the caller of the caller", R"lua(
        local function deep(n)
            if n > 0 then return deep(n - 1) + 0 end
            for i = 1, ROUNDS do pcall(error, 'x', 4000) end
            return 0
        end
        deep(5000))lua",
     2300},
    {"the name of a value at the end of a long function", R"lua(
        local function long() if z then {FILL} end return (z and h)() end
        for i = 1, ROUNDS do pcall(long) end)lua",
     1500},
});

}  // namespace openmoo2::scripting::test
