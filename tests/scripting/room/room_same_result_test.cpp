// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The same script gives the same lines and the same number of instructions on every system: compared with a recorded
// file. When it is another one, what came out is in determinism.actual in the build folder of the tests, for a
// comparison line by line.
#include <catch2/catch_test_macros.hpp>
#include <cfenv>
#include <clocale>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

#include "../../../src/scripting/src/room.hpp"

using namespace openmoo2::scripting;

namespace {

std::string read_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::erase(text, '\r');
    return text;
}

// Runs the script as one line of output per emit() line and returns all of them.
std::string run_reference() {
    const std::string script = read_text(OPENMOO2_SOURCE_DIR "/tests/scripting/data/determinism.lua");
    std::string out;
    Room room(Limits{});
    // An own print without the limits of the log.
    REQUIRE(room.protect([&out](lua_State* lua) {
                    lua_pushlightuserdata(lua, &out);
                    lua_pushcclosure(
                        lua,
                        [](lua_State* state) {
                            std::size_t length = 0;
                            const char* text = lua_tolstring(state, 1, &length);
                            static_cast<std::string*>(lua_touserdata(state, lua_upvalueindex(1)))
                                ->append(text, length)
                                .append("\n");
                            return 0;
                        },
                        1);
                    lua_setglobal(lua, "print");
                })
                .fault == Fault::none);
    const EngineResult result = room.run("determinism.lua", script);
    INFO(result.message);
    REQUIRE(result.fault == Fault::none);
    return out + "instructions: " + std::to_string(result.instructions) + "\n";
}

}  // namespace

TEST_CASE("script room: the same result as recorded", "[scripting][room][determinism]") {
    const std::string actual = run_reference();
    const std::string expected = read_text(OPENMOO2_SOURCE_DIR "/tests/scripting/data/determinism.expected");
    if (actual != expected) {
        const std::string file = OPENMOO2_TEST_BUILD_DIR "/determinism.actual";
        const bool written = static_cast<bool>(std::ofstream(file, std::ios::binary) << actual);
        UNSCOPED_INFO((written ? "what came out is in " : "what came out could not be written to ") << file);
    }
    CHECK(actual == expected);
    CHECK(run_reference() == actual);
}

TEST_CASE("script room: numbers are read by the same function on every system", "[scripting][room][determinism]") {
    Room room(Limits{});
    const EngineResult result = room.run("numbers.lua", R"lua(
        local function same(text, number, value)
            if tonumber(text) ~= value or number ~= value then error(text) end
        end
        same('0x1p4294967296', 0x1p4294967296, math.huge)
        same('0x1p-4294967296', 0x1p-4294967296, 0.0)
        same('0x1.000000000000081', 0x1.000000000000081, 1.0 + 2.0 ^ -52)
        same('0x1.7ffffffffffffffp-1074', 0x1.7ffffffffffffffp-1074, 2.0 ^ -1000 * 2.0 ^ -74))lua");
    INFO(result.message);
    CHECK(result.fault == Fault::none);
}

TEST_CASE("script room: texts of numbers have no signs that systems treat differently",
          "[scripting][room][determinism]") {
    Room room(Limits{});
    const EngineResult result = room.run("texts.lua", R"lua(
        for _, sign in ipairs{'%#g', '%#G', '%#.3g', '%-+#09.2G', '%0#g'} do
            local ok, why = pcall(string.format, sign, 1.5)
            if ok or not why:find("'#' is not allowed", 1, true) then error(sign .. ': ' .. tostring(why)) end
        end
        local text = string.format('%g %.3G %#.0f %#.1e %#x %%#g', 1.5, 1.5, 2.0, 2.0, 255)
        if text ~= '1.5 1.5 2. 2.0e+00 0xff %#g' then error(text) end)lua");
    INFO(result.message);
    CHECK(result.fault == Fault::none);
}

TEST_CASE("script room: the first wrong argument is the one that is named", "[scripting][room][determinism]") {
    Room room(Limits{});
    const EngineResult result = room.run("order.lua", R"lua(
        for _, call in ipairs{table.create, math.fmod, string.rep, string.sub, table.concat, table.move, utf8.offset} do
            local why = select(2, pcall(call, {}, print, print, print))
            local first = call == table.concat and 2 or call == table.move and 2 or 1
            if not why:find('#' .. first, 1, true) then error(why) end
        end)lua");
    INFO(result.message);
    CHECK(result.fault == Fault::none);
}

TEST_CASE("script room: no room when fractions would be calculated differently", "[scripting][room][determinism]") {
    for (const int mode : {FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO}) {
        REQUIRE(std::fesetround(mode) == 0);
        bool made = true;
        try {
            const Room room(Limits{});
        } catch (const std::runtime_error&) {
            made = false;
        }
        std::fesetround(FE_TONEAREST);
        CHECK_FALSE(made);
    }
    const Room room(Limits{});  // and now again
}

TEST_CASE("script room: another language of the system changes nothing", "[scripting][room][determinism]") {
    const std::string before = run_reference();
    const auto only_ascii = [] {
        Room room(Limits{});
        const EngineResult result = room.run("spaces.lua", R"lua(
            for byte = 128, 255 do
                local sign = string.char(byte)
                if tonumber(sign .. '5') or tonumber('5' .. sign) or tonumber(sign .. '0x5p1') then error(byte) end
            end
            for _, space in ipairs{' ', '\t', '\n', '\v', '\f', '\r', ' \t '} do
                if tonumber(space .. '-5.5' .. space) ~= -5.5 or tonumber(space .. '+0x1p4') ~= 16.0 then error(space) end
                if tonumber(space) or tonumber(space .. '-') or tonumber(space .. '- 5.5') then error(space) end
            end)lua");
        INFO(result.message);
        CHECK(result.fault == Fault::none);
    };
    only_ascii();
    // Whatever of these the system has; order and classes of letters must stay the same.
    int commas = 0;  // languages with a decimal comma that were there to try
    for (const char* name : {"de_DE.UTF-8", "German_Germany.1252", "tr_TR.UTF-8"}) {
        if (std::setlocale(LC_COLLATE, name) != nullptr && std::setlocale(LC_CTYPE, name) != nullptr) {
            CHECK(run_reference() == before);
            only_ascii();
        }
        std::setlocale(LC_ALL, "C");
        // A comma as decimal point is noticed, not calculated with.
        if (std::setlocale(LC_NUMERIC, name) != nullptr) {
            ++commas;
            CHECK_THROWS(Room(Limits{}));
        }
        std::setlocale(LC_ALL, "C");
    }
    if (commas == 0) {
        WARN("no language with a decimal comma is installed: the refusal was not tried");
    }
}
