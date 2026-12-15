// The research state of a save (synthetic saves, no game data).
#include "openmoo2/save/research_state.hpp"

#include <catch2/catch_test_macros.hpp>

#include "synthetic_save.hpp"

using namespace openmoo2;

TEST_CASE("research state: the player record's fields", "[save][research]") {
    save::Bytes b = test::synthetic_save_bytes(4);
    const std::size_t p1 = save::kPlayerOffset + save::kPlayerSize;
    for (std::size_t i = 0; i < save::kPlayerSize; ++i) {
        b[p1 + i] = 0;
    }
    b[p1 + save::kPlayerFieldStateOffset + 4] = 2;
    b[p1 + save::kPlayerFieldStateOffset + 82] = 3;
    b[p1 + save::kPlayerAppStateOffset + 13] = 1;
    b[p1 + save::kPlayerAppStateOffset + 211] = 3;
    b[p1 + save::kPlayerCompletionsOffset + 75] = 2;
    b[p1 + 0x1EB] = 0x10;  // accumulated points 0x110
    b[p1 + 0x1EC] = 0x01;
    b[p1 + save::kPlayerResearchTargetOffset] = 4;
    b[p1 + save::kPlayerResearchTargetOffset + 1] = 13;
    b[p1 + save::kPlayerCreativeOffset] = 1;
    auto parsed = save::parse_save(b, "test");
    REQUIRE(parsed);
    auto s = save::to_research_state(*parsed, 1, "test");
    REQUIRE(s);
    CHECK(s->field_state[4] == 2);
    CHECK(s->field_state[82] == 3);
    CHECK(s->app_state[13] == 1);
    CHECK(s->app_state[211] == 3);
    CHECK(s->completions[75] == 2);
    CHECK(s->accumulated == 0x110);
    CHECK(s->target_field == 4);
    CHECK(s->target_app == 13);
    CHECK(s->creative);
    // Another empire does not have the Creative pick (the byte is random there, only the value 1 counts).
    b[p1 + save::kPlayerCreativeOffset] = 2;
    auto other = save::parse_save(b, "test");
    REQUIRE(other);
    CHECK_FALSE(save::to_research_state(*other, 1, "test")->creative);
}

TEST_CASE("research state: damaged values are errors with the offset", "[save][research]") {
    save::Bytes b = test::synthetic_save_bytes(4);
    const std::size_t p0 = save::kPlayerOffset;
    b[p0 + save::kPlayerResearchTargetOffset] = 83;
    b[p0 + save::kPlayerResearchTargetOffset + 1] = 0;
    auto s = save::to_research_state(*save::parse_save(b, "test"), 0, "test");
    REQUIRE_FALSE(s);
    CHECK(s.error().offset == p0 + save::kPlayerResearchTargetOffset);
    CHECK(s.error().message.find("83") != std::string::npos);
    b[p0 + save::kPlayerResearchTargetOffset] = 5;
    b[p0 + save::kPlayerResearchTargetOffset + 1] = 212;
    auto app = save::to_research_state(*save::parse_save(b, "test"), 0, "test");
    REQUIRE_FALSE(app);
    CHECK(app.error().offset == p0 + save::kPlayerResearchTargetOffset + 1);
    // Player 5 does not exist in a 5-player save.
    auto none = save::to_research_state(*save::parse_save(b, "test"), 5, "test");
    REQUIRE_FALSE(none);
    CHECK(none.error().message.find("player 5") != std::string::npos);
}
