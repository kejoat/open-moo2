// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Scripts of the greatest allowed length that make the compiler of Lua work as much as possible: it looks for names,
// labels and jumps one after the other. Built by code, because they are long.
#pragma once

#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/scripting/script_host.hpp"

namespace openmoo2::scripting::test {

// Goes before an attack to make it a script that answers an event; the attacks leave room for it.
inline constexpr std::string_view kEmptyHandler = "on('turn_end', function() end) ";

// Repeats part(i) between the two texts until the script is as long as allowed.
template <class Part>
std::string filled(std::string head, const std::string& tail, const Part& part) {
    for (int i = 0;; ++i) {
        const std::string next = part(i);
        if (kEmptyHandler.size() + head.size() + next.size() + tail.size() > kMaxScriptBytes) {
            return head + tail;
        }
        head += next;
    }
}

inline std::vector<std::pair<std::string, std::string>> compile_attacks() {
    std::string locals;
    for (int level = 0; level < 60; ++level) {
        locals += "local function f() local a0";
        for (int i = 1; i < 190; ++i) {
            locals += std::format(",a{}", i);
        }
        locals += "\n";
        if (locals.size() > kMaxScriptBytes / 2) {
            break;
        }
    }
    std::string ends;
    for (std::size_t at = locals.find("function"); at != std::string::npos; at = locals.find("function", at + 1)) {
        ends += " end";
    }
    std::string names = "global f";
    for (int i = 0; names.size() < kMaxScriptBytes / 2; ++i) {
        names += std::format(",g{}", i);
    }
    names += " ";
    std::string blocks;
    std::string block_ends;
    for (int i = 0; i < 80; ++i) {
        blocks += "do ";
        block_ends += " end";
    }
    return {
        {"labels", filled("", "", [](int i) { return std::format("::l{}::", i); })},
        {"jumps to the end", filled("", "::z::", [](int) { return std::string("goto z "); })},
        {"jumps out of 80 blocks", filled(blocks, block_ends + "::z::", [](int) { return std::string("goto z "); })},
        {"names through many functions", filled(locals, ends, [](int) { return std::string("x=x;"); })},
        {"declared names", filled("global z", " z=z", [](int i) { return std::format(",g{}", i); })},
        {"constants", filled("local t={", "}", [](int i) { return std::format("{}.5,", i); })},
        {"functions", filled("", "", [](int) { return std::string("f=function()end;"); })},
        {"brackets", filled("", "", [](int) { return std::string("{"); })},
        {"long list of or", filled("x=a", "", [](int) { return std::string(" or a"); })},
        {"long condition", filled("if a", " then x=1 end", [](int) { return std::string(" or a"); })},
        {"long list of conditions", filled("if a then", " end", [](int) { return std::string(" elseif a then"); })},
        {"declared names in the way", filled(names, "", [](int) { return std::string("f();"); })},
        {"joined texts", filled("local a='' local x=a", "", [](int) { return std::string("..a"); })},
    };
}

}  // namespace openmoo2::scripting::test
