// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The hint before the first game over a network (S53, #2595): once, before anything opens, and a sentence instead where
// the computer cannot take part. Made-up data; its picture: net_join_data_test.cpp.
#include "../../src/app/src/net_hint.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "net_programs.hpp"
#include "openmoo2/ui/choice_box.hpp"

using namespace net_programs;

namespace {

// Something behind START, LOAD or JOIN.
class Page final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "page"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& /*surface*/) override {}
};

struct InMenu {
    explicit InMenu(const char* folder) : session(two_tables::program(data_with_room(folder), std::nullopt)) {
        session->on_network_hint = [this] { ++written; };
        session->can_take_part = [this] { return can; };
        stack.set_fade_speed(0);
        stack.push(std::make_unique<Menu>());
    }
    void presses_join() {
        stack.request(app::after_network_hint(*session, [this] {
            ++opened;
            return ui::Transition::push(std::make_unique<Page>());
        }));
        ticks();
    }
    void ticks() {
        for (int n = 0; n < 60; ++n) {  // an answer that comes at once counts for nothing
            stack.tick();
        }
    }
    [[nodiscard]] std::string shown() { return std::string{stack.top()->name()}; }
    std::unique_ptr<app::Session> session;
    ui::ScreenStack stack{};
    int opened = 0, written = 0;
    bool can = true;
};

}  // namespace

TEST_CASE("network hint: read once before the first game, then never again (S53, #2595)", "[app][net]") {
    InMenu m("openmoo2-net-hint");
    m.presses_join();
    REQUIRE(m.shown() == "choice-box");
    CHECK(m.opened == 0);  // first the words, then the page
    const auto* box = dynamic_cast<const ui::ChoiceBoxScreen*>(m.stack.top());
    CHECK(box->words().text.find("encrypted") != std::string::npos);
    CHECK(box->words().text.find("address") != std::string::npos);
    CHECK(box->words().text.find("private networks are enough") != std::string::npos);
    REQUIRE(box->options().size() == 1);
    // Escape leads back: nothing was opened, and it comes again.
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    m.stack.handle(escape);
    m.ticks();
    CHECK(m.shown() == "menu");
    CHECK(m.written == 0);
    m.presses_join();
    REQUIRE(m.shown() == "choice-box");
    box = dynamic_cast<const ui::ChoiceBoxScreen*>(m.stack.top());
    const auto place = box->option_rect(0);
    REQUIRE(place.has_value());
    click_at(m.stack, {place->x + place->w / 2, place->y + place->h / 2});
    m.ticks();
    CHECK(m.shown() == "page");
    CHECK(m.stack.names().size() == 2);  // the box lies no more between the menu and the page
    CHECK(m.opened == 1);
    CHECK(m.written == 1);
    m.stack.request(ui::Transition::pop());
    m.ticks();
    m.presses_join();
    CHECK(m.shown() == "page");
    CHECK(m.opened == 2);
    CHECK(m.written == 1);
}

TEST_CASE("network hint: a computer that cannot take part reads so, before any page opens (#2595)", "[app][net]") {
    InMenu m("openmoo2-net-hint-cannot");
    m.can = false;
    m.session->network_hint_read = true;
    m.presses_join();
    const auto* const box = dynamic_cast<const ui::NoticeBoxScreen*>(m.stack.top());
    REQUIRE(box != nullptr);
    CHECK(box->text().find("cannot play over a network") != std::string::npos);
    CHECK(m.opened == 0);
}
