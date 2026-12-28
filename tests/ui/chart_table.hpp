// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The chart of the campaign editor on made-up galaxies under the screen stack (#1948), for its tests: a desk, its page,
// and the hands of an author with the mouse or with the keys.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../editor/made_up_galaxy.hpp"
#include "../test_tmp.hpp"
#include "field_stack.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/ui/editor_chart.hpp"

namespace openmoo2::test {

using namespace openmoo2::ui;
using namespace openmoo2::ui::chart_spot;
using editor::StationKind;
using editor::WayRef;
using Type = InputEvent::Type;

// A desk with its chart, and the hands of an author.
struct Table {
    FieldStack fields{false};
    std::shared_ptr<EditorDesk> desk = std::make_shared<EditorDesk>();
    int played = 0, left = 0;
    std::vector<std::string> shown{};
    std::filesystem::path root = unique_root("editor-chart");

    explicit Table(render::Size canvas = {1280, 720}, Language language = Language::english,
                   EditorPage page = EditorPage::chart) {
        auto work = editor::Work::begin(language == Language::german ? "de" : "en", root, 100, made_up_look());
        REQUIRE(work.has_value());
        desk->work = std::move(*work);
        desk->place.page = page;
        fields.stack.set_canvas(canvas, {.now = true});
        fields.stack.push(std::make_unique<Above>());  // the list below
        EditorHost host;
        host.play = [this] {
            ++played;
            return Transition::stay();
        };
        host.leave = [this] {
            ++left;
            return Transition::pop();
        };
        host.show_box = [this](const std::string& title, const std::string& text) {
            shown.push_back(title + "|" + text);
            return Transition::stay();
        };
        host.new_seed = [] { return 1000U; };
        fields.stack.push(open_editor_page(nullptr, nullptr, desk, language, std::move(host)));
        fields.stack.tick();
    }
    [[nodiscard]] ChartScreen& chart() {
        auto* screen = dynamic_cast<ChartScreen*>(fields.stack.top());
        REQUIRE(screen != nullptr);
        return *screen;
    }
    [[nodiscard]] EditorScreen& page() {
        auto* screen = dynamic_cast<EditorScreen*>(fields.stack.top());
        REQUIRE(screen != nullptr);
        return *screen;
    }
    [[nodiscard]] editor::Work& work() { return *desk->work; }
    [[nodiscard]] std::vector<EditorScreen::Spot> spots() {
        const auto* chart = dynamic_cast<const ChartScreen*>(fields.stack.top());
        return chart != nullptr ? chart->spots() : page().spots();
    }
    [[nodiscard]] int focus() {
        const auto* chart = dynamic_cast<const ChartScreen*>(fields.stack.top());
        return chart != nullptr ? chart->focus() : page().focus();
    }
    [[nodiscard]] bool has(int id) {
        const auto all = spots();
        return std::ranges::find(all, id, &EditorScreen::Spot::id) != all.end();
    }
    [[nodiscard]] EditorScreen::Spot spot(int id) {
        const auto all = spots();
        const auto at = std::ranges::find(all, id, &EditorScreen::Spot::id);
        INFO("spot " << id);
        REQUIRE(at != all.end());
        return *at;
    }
    // ---- with the mouse ----
    void click(int id) {
        const render::Rect r = spot(id).rect;
        fields.click({r.x + r.w / 2, r.y + r.h / 2});
    }
    [[nodiscard]] render::Point middle_of(const std::string& station) {
        const auto r = chart().card(station);
        INFO("card of " << station);
        REQUIRE(r.has_value());
        return {r->x + r->w / 2, r->y + r->h / 2};
    }
    void click_card(const std::string& station) { fields.click(middle_of(station)); }
    void drag(render::Point from, render::Point to) {
        fields.mouse(Type::mouse_move, from);
        fields.drag(from, to);
    }
    // ---- with the keys ----
    void tab_to(int id) {
        for (int n = 0; n < 120 && focus() != id; ++n) {
            fields.key(Key::tab);
        }
        INFO("spot " << id);
        REQUIRE(focus() == id);
    }
    void press(int id) {
        tab_to(id);
        fields.key(Key::enter);
    }
    // The arrows to a card.
    void walk_to(const std::string& station) {
        const auto at = [&] { return chart().picking() ? desk->place.chart.aim : chart().station(); };
        for (const Key way : {Key::right, Key::down, Key::left, Key::up, Key::right, Key::down, Key::left, Key::up}) {
            for (int n = 0; n < 40 && at() != station; ++n) {
                const std::string before = at();
                fields.key(way);
                if (at() == before) {
                    break;
                }
            }
        }
        INFO("station " << station);
        REQUIRE(at() == station);
    }
    // ----
    [[nodiscard]] std::string of_kind(StationKind kind, std::size_t number = 0) {
        std::vector<std::string> all;
        for (const editor::ChartStation& s : work().chart().stations) {
            if (s.kind == kind) {
                all.push_back(s.id);
            }
        }
        REQUIRE(number < all.size());
        return all[number];
    }
    [[nodiscard]] std::string target(const std::string& station, std::size_t way) {
        const editor::ChartStation* s = work().chart().find(station);
        REQUIRE(s != nullptr);
        REQUIRE(way < s->ways.size());
        return s->ways[way].to;
    }
    // The game's own reader takes it, saved, opened again and all.
    void whole() {
        REQUIRE(work().save_now());
        const auto files = campaign::read_folder(work().folder());
        REQUIRE(files.has_value());
        const auto package = campaign::open_package(*files);
        INFO((package ? std::string{} : campaign::sentences_of(package.error())));
        REQUIRE(package.has_value());
        CHECK((*package)->warnings.empty());
        const auto again = editor::Work::open(work().folder(), root, made_up_look());
        REQUIRE(again.has_value());
        CHECK((*again)->chart().stations.size() == work().chart().stations.size());
        CHECK((*again)->points().empty());
    }
};

inline bool apart(const render::Rect& a, const render::Rect& b) {
    return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
}

}  // namespace openmoo2::test
