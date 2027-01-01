// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// For tests of the question about the scripts of mods in games of several computers (#2766, #2801).
#include <memory>
#include <string>
#include <vector>

#include "../mods/mod_support.hpp"
#include "openmoo2/mods/script.hpp"
#include "two_tables.hpp"

namespace two_tables {

// data_with_boxes() with the box of a question, YES and NO.
inline fs::path data_with_question(const std::string& name) {
    fs::path dir = data_with_boxes(name);
    const auto part = test::square_picture(1, 3);
    const auto spot = test::RleFrame(0).run(0, {3}).done();
    const auto button = test::make_picture(1, 1, {spot, spot});
    test::write_galaxy_file(dir / "CONFIRM.LBX", test::make_lbx({part, button, button}));
    return dir;
}

// The script of one mod, which nobody has allowed.
inline std::shared_ptr<const mods::GameScripts> unknown_scripts() {
    test::ModFiles files = test::mod_files("test.script", "");
    std::erase_if(files, [](const auto& item) { return item.first == "rules/numbers.json"; });
    files.emplace_back("script/main.lua", "on('turn_end', function() end)");
    const mods::ReadMod mod = test::read_mod(files);
    REQUIRE(mod.mod);
    return std::make_shared<const mods::GameScripts>(mods::scripts_of(std::vector{mod.mod}));
}

}  // namespace two_tables
