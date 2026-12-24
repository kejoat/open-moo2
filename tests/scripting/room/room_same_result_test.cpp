// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The same script gives the same lines and the same number of instructions on every system: compared with a recorded
// file. When it differs, what came out is in determinism.actual beside the test program.
#include <catch2/catch_test_macros.hpp>
#include <clocale>
#include <fstream>
#include <iterator>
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
        std::ofstream("determinism.actual", std::ios::binary) << actual;
    }
    CHECK(actual == expected);
    CHECK(run_reference() == actual);
}

TEST_CASE("script room: another language of the system changes nothing", "[scripting][room][determinism]") {
    const std::string before = run_reference();
    // Whatever of these the system has; order and classes of letters must stay the same.
    for (const char* name : {"de_DE.UTF-8", "German_Germany.1252", "tr_TR.UTF-8"}) {
        if (std::setlocale(LC_COLLATE, name) != nullptr && std::setlocale(LC_CTYPE, name) != nullptr) {
            CHECK(run_reference() == before);
        }
        std::setlocale(LC_ALL, "C");
        // A comma as decimal point is noticed, not calculated with.
        if (std::setlocale(LC_NUMERIC, name) != nullptr) {
            CHECK_THROWS(Room(Limits{}));
        }
        std::setlocale(LC_ALL, "C");
    }
}
