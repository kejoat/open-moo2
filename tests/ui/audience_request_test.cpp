// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The scene of an empire that comes by itself and asks something (issue #270, docs/re/diplomacy-audience.md "An empire
// asks"), without game data: the steps of the scene and the order the answer sends. Pictures and saves of the original:
// tests/app/audience_play_data_test.cpp.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

using Kind = ui::Transition::Kind;

// Input events for the screen under test.
ui::InputEvent click_at(std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = {x, y};
    return e;
}

// Input events for the screen under test.
ui::InputEvent key(ui::Key k) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    return e;
}

// Canvas y inside the menu entry `i`.
constexpr std::int32_t entry_y(int i) {
    return 139 + 21 * i + 4;
}

// An audience screen that records what it sends.
struct Scene {
    std::vector<std::string> sent{};
    std::unique_ptr<ui::AudienceScreen> screen{};

    Scene(int message, int reply, std::vector<std::uint16_t> techs = {}) {
        sim::AudienceView v;
        v.viewer = 0;
        v.empire = 2;
        v.request = {.message = static_cast<std::uint8_t>(message), .techs = techs};
        auto a = std::make_shared<ui::AudienceArt>();
        a->message = "hello";
        a->request_text = "give me";
        a->request_menu = {"well?", {"yes", "no"}};
        if (!techs.empty()) {
            a->request_menu.entries.assign(techs.size(), "tech");
        }
        a->counter_menu = {"", {"agree", "forget it"}};
        a->cancel = "cancel";
        a->next_page = "next";
        a->previous_page = "previous";
        a->replies[0x25] = {"pity"};
        screen = std::make_unique<ui::AudienceScreen>(v, a);
        ui::AudienceHandlers h;
        h.send = [this, reply](const sim::Command& c, bool) {
            sent.push_back(sim::to_text(c));
            return sim::CommandResult{.reply = reply};
        };
        screen->set_handlers(h);
        screen->handle(key(ui::Key::space));  // the entrance
        for (int i = 0; i < ui::AudienceScreen::kTicksPerFrame; ++i) {
            screen->tick();
        }
    }
};

}  // namespace

TEST_CASE("empire request: greeting, question, answer", "[ui][audience][diplomacy]") {
    Scene s(0x61, 0);
    CHECK(s.screen->state().closing);  // the greeting has no menu
    CHECK_FALSE(s.screen->binding_question());
    CHECK(s.screen->handle(click_at(60, entry_y(0))).kind == Kind::stay);
    CHECK(s.screen->binding_question());  // the second half of a double click answers nothing now
    CHECK(s.screen->state().message == "give me");
    CHECK(!s.screen->closing());
    CHECK(s.screen->state().pick.heading == "well?");
    SECTION("yes") {
        CHECK(s.screen->handle(click_at(60, entry_y(0))).kind == Kind::pop);
        CHECK(s.sent == std::vector<std::string>{"answer 0 2 1 0"});
    }
    SECTION("no") {
        CHECK(s.screen->handle(click_at(60, entry_y(1))).kind == Kind::pop);
        CHECK(s.sent == std::vector<std::string>{"answer 0 2 0 0"});
    }
    SECTION("escape") {
        CHECK(s.screen->handle(key(ui::Key::escape)).kind == Kind::pop);
        CHECK(s.sent == std::vector<std::string>{"answer 0 2 0 0"});
    }
    SECTION("a click beside the menu") {
        CHECK(s.screen->handle(click_at(400, 300)).kind == Kind::stay);
        CHECK(s.sent.empty());
    }
}

TEST_CASE("empire request: the refusal is highlighted first", "[ui][audience][diplomacy]") {
    Scene s(0x53, 0);
    (void)s.screen->handle(click_at(400, 300));
    CHECK(s.screen->state().selected == 1);
}

TEST_CASE("empire request: the reply stays until the next click", "[ui][audience][diplomacy]") {
    Scene s(0x69, 0x25);
    (void)s.screen->handle(click_at(400, 300));
    CHECK(s.screen->handle(click_at(60, entry_y(1))).kind == Kind::stay);
    CHECK(s.screen->state().message == "pity");
    CHECK(s.screen->closing());
    CHECK(s.screen->handle(click_at(60, entry_y(0))).kind == Kind::pop);
    CHECK(s.sent.size() == 1);
}

TEST_CASE("empire request: an exchange lists the technologies", "[ui][audience][diplomacy]") {
    Scene s(0x65, 0, {7, 9});
    (void)s.screen->handle(click_at(400, 300));
    CHECK(s.screen->state().pick.entries == std::vector<std::string>{"  tech", "  tech", "forget it"});
    CHECK(s.screen->state().selected == 0);
    SECTION("the second one") {
        CHECK(s.screen->handle(click_at(60, entry_y(1))).kind == Kind::pop);
        CHECK(s.sent == std::vector<std::string>{"answer 0 2 1 9"});
    }
    SECTION("none") {
        CHECK(s.screen->handle(click_at(60, entry_y(2))).kind == Kind::pop);
        CHECK(s.sent == std::vector<std::string>{"answer 0 2 0 0"});
    }
}

TEST_CASE("empire request: an exchange shows eight technologies a page (#2041)", "[ui][audience][diplomacy]") {
    for (const std::size_t count : {std::size_t{8}, std::size_t{10}}) {
        INFO(count << " technologies");
        Scene s(0x65, 0, std::vector<std::uint16_t>(count, 40));
        (void)s.screen->handle(click_at(400, 300));  // the greeting goes, the list comes
        const std::vector<std::string>& shown = s.screen->state().pick.entries;
        // Seen in the original on 2026-12-28: ten technologies stand as eight, "next page" and the refusal.
        REQUIRE(shown.size() == (count > 8 ? 10 : 9));
        CHECK(shown.back() == "forget it");
        CHECK((shown[8] == "next") == (count > 8));
        if (count > 8) {
            CHECK(s.screen->handle(click_at(60, entry_y(8))).kind == Kind::stay);
            CHECK(s.screen->state().pick.entries.size() == 4);  // "previous page", two technologies, the refusal
            CHECK(s.sent.empty());
        }
    }
}

TEST_CASE("empire request: one message only waits for a click", "[ui][audience][diplomacy]") {
    Scene s(0x7D, 0);
    (void)s.screen->handle(click_at(400, 300));
    CHECK(s.screen->closing());
    CHECK(s.screen->handle(click_at(400, 300)).kind == Kind::pop);
    CHECK(s.sent == std::vector<std::string>{"answer 0 2 0 0"});
}

// The click on the greeting opens the request and nothing else, in both modes: one click is one step.
TEST_CASE("empire request: the click on the greeting answers nothing", "[ui][audience][diplomacy]") {
    const bool original = GENERATE(false, true);
    const int line = GENERATE(0, 1);
    const bool from_elsewhere = GENERATE(false, true);
    CAPTURE(original, line, from_elsewhere);
    Scene s(0x61, 0);
    ui::AudienceScreen& screen = *s.screen;
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    stack.push(std::move(s.screen));
    const auto at = [](ui::InputEvent::Type type, std::int32_t y) {
        ui::InputEvent e = click_at(60, y);
        e.type = type;
        return e;
    };
    stack.handle(at(ui::InputEvent::Type::mouse_down, from_elsewhere ? 20 : entry_y(line)));
    stack.handle(at(ui::InputEvent::Type::mouse_up, entry_y(line)));
    CHECK(s.sent.empty());
    REQUIRE(stack.size() == 1);
    CHECK(screen.state().message == "give me");
    stack.handle(at(ui::InputEvent::Type::mouse_down, entry_y(line)));
    stack.handle(at(ui::InputEvent::Type::mouse_up, entry_y(line)));
    CHECK(s.sent.size() == 1);
}

// Seen in the original (2026-12-29, #2406): at the entrance, a statement, a refusal to talk, the greeting, the reply
// and the request 0x7D the left button counts when it is let go; the right one goes on nowhere. The Remake goes on at
// the press.
TEST_CASE("empire request: Classic goes on when the button is let go", "[ui][audience][diplomacy][classic]") {
    using Type = ui::InputEvent::Type;
    const bool original = GENERATE(false, true);
    CAPTURE(original);
    const auto send = [](ui::ScreenStack& stack, Type type, ui::MouseButton button) {
        ui::InputEvent e = click_at(400, 300);
        e.type = type;
        e.button = button;
        stack.handle(e);
    };
    SECTION("greeting, then the reply") {
        Scene s(0x69, 0x25);
        const ui::AudienceScreen& screen = *s.screen;
        ui::ScreenStack stack;
        stack.set_original_keys([original] { return original; });
        stack.push(std::move(s.screen));
        if (original) {
            send(stack, Type::mouse_down, ui::MouseButton::right);
            send(stack, Type::mouse_up, ui::MouseButton::right);
            CHECK(screen.state().message != "give me");
        }
        send(stack, Type::mouse_down, ui::MouseButton::left);
        CHECK((screen.state().message == "give me") == !original);
        send(stack, Type::mouse_up, ui::MouseButton::left);
        CHECK(screen.state().message == "give me");
        ui::InputEvent no = click_at(60, entry_y(1));
        stack.handle(no);
        no.type = Type::mouse_up;
        stack.handle(no);
        REQUIRE(screen.state().message == "pity");
        const auto over = [&stack] {
            for (int n = 0; n < 90 && !stack.finished(); ++n) {
                stack.tick();
            }
            return stack.finished();
        };
        send(stack, Type::mouse_down, ui::MouseButton::left);
        CHECK(over() == !original);
        send(stack, Type::mouse_up, ui::MouseButton::left);
        CHECK(over());
    }
    SECTION("entrance and statement") {
        sim::AudienceView v;
        v.viewer = 0;
        v.empire = 2;
        v.statement = true;
        auto made = std::make_unique<ui::AudienceScreen>(v, std::make_shared<ui::AudienceArt>());
        const ui::AudienceScreen& screen = *made;
        ui::ScreenStack stack;
        stack.set_original_keys([original] { return original; });
        stack.push(std::move(made));
        const auto over = [&stack] {
            for (int n = 0; n < 90 && !stack.finished(); ++n) {
                stack.tick();
            }
            return stack.finished();
        };
        REQUIRE_FALSE(screen.state().cut);
        if (original) {
            send(stack, Type::mouse_down, ui::MouseButton::right);
            send(stack, Type::mouse_up, ui::MouseButton::right);
            CHECK_FALSE(screen.state().cut);
        }
        send(stack, Type::mouse_down, ui::MouseButton::left);
        CHECK(screen.state().cut == !original);
        send(stack, Type::mouse_up, ui::MouseButton::left);
        CHECK(screen.state().cut);
        REQUIRE_FALSE(over());
        if (original) {
            send(stack, Type::mouse_down, ui::MouseButton::right);
            send(stack, Type::mouse_up, ui::MouseButton::right);
            CHECK_FALSE(over());
        }
        send(stack, Type::mouse_down, ui::MouseButton::left);
        CHECK(over() == !original);
        send(stack, Type::mouse_up, ui::MouseButton::left);
        CHECK(over());
    }
    SECTION("refusal to talk, a request that only tells") {
        const bool tells = GENERATE(false, true);
        CAPTURE(tells);
        ui::ScreenStack stack;
        stack.set_original_keys([original] { return original; });
        Scene s(0x7D, 0);  // keeps what is sent
        if (tells) {
            (void)s.screen->handle(click_at(400, 300));  // the greeting
            stack.push(std::move(s.screen));
        } else {
            sim::AudienceView v;
            v.viewer = 0;
            v.empire = 2;
            v.talks = false;
            stack.push(std::make_unique<ui::AudienceScreen>(v, std::make_shared<ui::AudienceArt>()));
        }
        const auto over = [&stack] {
            for (int n = 0; n < 90 && !stack.finished(); ++n) {
                stack.tick();
            }
            return stack.finished();
        };
        if (original) {
            send(stack, Type::mouse_down, ui::MouseButton::right);
            send(stack, Type::mouse_up, ui::MouseButton::right);
            CHECK_FALSE(over());
        }
        send(stack, Type::mouse_down, ui::MouseButton::left);
        CHECK(over() == !original);
        send(stack, Type::mouse_up, ui::MouseButton::left);
        CHECK(over());
    }
}
