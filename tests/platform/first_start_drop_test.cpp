// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A campaign dropped on the window of the import page of the first start is not lost (#2829). Needs events of SDL.
#include <SDL3/SDL.h>

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>

#include "../../src/app/src/campaign_drop.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/first_start.hpp"
#include "openmoo2/content/paths.hpp"

using namespace openmoo2;

TEST_CASE("first start: a campaign dropped on the import page waits for the game (#2829)",
          "[platform][app][campaign]") {
    const auto root = test::unique_root("first-start-drop");
    app::Options options;
    options.headless = true;
    options.import_screen = true;
    options.frames = 3;
    options.data_dir = content::to_utf8(root / "data");
    options.import_sources = {content::to_utf8(root / "nothing")};  // so that no drive is searched
    const std::string path = "the file.omcampaign";
    for (const bool remake : {true, false}) {
        CAPTURE(remake);
        // The event lies in the queue before the page has its window.
        REQUIRE(SDL_InitSubSystem(SDL_INIT_EVENTS));
        SDL_Event drop{};
        drop.type = SDL_EVENT_DROP_FILE;
        drop.drop.data = path.c_str();
        REQUIRE(SDL_PushEvent(&drop));
        app::DroppedFiles dropped;
        CHECK(app::run_first_start(options, Language::english, nullptr, nullptr, remake ? &dropped : nullptr) ==
              app::FirstStart::quit);
        CHECK(dropped.waiting() == remake);
    }
}
