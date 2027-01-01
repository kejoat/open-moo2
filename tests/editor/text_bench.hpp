// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A campaign with one map and two languages for the tests of an author's texts: changed by hand, opened again, and what
// the player reads at a place.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "made_up_galaxy.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/plan.hpp"
#include "openmoo2/editor/text_table.hpp"
#include "openmoo2/editor/work.hpp"

namespace openmoo2::test {

inline const std::string kEn = "text/en.json", kDe = "text/de.json", kMainFile = "campaign.json";

inline JsonValue json(std::string_view text) {
    const JsonParseResult read = parse_json(text);
    INFO(text);
    REQUIRE(read.value.has_value());
    return *read.value;
}
inline editor::Command words(const std::string& file, const std::string& key, std::string_view said) {
    return editor::set_value({file, key}, editor::text_value(said));
}

struct Bench {
    std::filesystem::path root = unique_root("text-rule");
    std::unique_ptr<editor::Work> work{};
    Bench() {
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);
        auto made = editor::Work::begin("en", root, 100, made_up_look());
        REQUIRE(made.has_value());
        work = std::move(*made);
        REQUIRE(work->begin_language("l", "de").fault.empty());
    }
    [[nodiscard]] std::filesystem::path folder() const { return editor::work_folder(root) / "hand"; }
    // Somebody has changed the files by hand, and the campaign is opened again.
    void by_hand(std::vector<editor::Command> commands) {
        editor::Document document = work->document();
        const auto done = document.change("by hand", std::move(commands));
        INFO((done ? std::string{} : done.error().en));
        REQUIRE(done.has_value());
        std::filesystem::remove_all(folder());
        std::filesystem::remove_all(editor::copies_folder(root) / folder().filename());  // its state, too
        for (const auto& [name, text] : document.files().files) {
            std::filesystem::create_directories((folder() / name).parent_path());
            std::ofstream(folder() / name, std::ios::binary) << text;
        }
        auto opened = editor::Work::open(folder(), root, made_up_look());
        REQUIRE(opened.has_value());
        work = std::move(*opened);
    }
    // The same, and drafts in this file until it has only so much room left (roughly: not less, and not much more).
    void fill(const std::string& file, std::size_t left, std::vector<editor::Command> commands) {
        editor::Document document = work->document();
        REQUIRE(document.change("by hand", commands).has_value());
        for (int n = 0;; ++n) {
            constexpr std::size_t kRound = 32;  // the name of a draft and what stands round it
            const std::size_t now = document.file_text(file).size();
            if (now + left + kRound >= campaign::kMaxTextFile) {
                break;
            }
            const std::size_t room = std::min<std::size_t>(campaign::kMaxTextFile - now - left - kRound, 4000);
            const auto done =
                document.change("fill", {words(file, "draft." + std::to_string(n), std::string(room, 'd'))});
            REQUIRE(done.has_value());
        }
        std::vector<editor::Command> all;
        for (const std::string& name : document.file_names()) {
            all.push_back(editor::set_value({name}, *document.find({name})));
        }
        by_hand(std::move(all));
    }
    // The name of the text a part shows; "" = it names none.
    [[nodiscard]] std::string key(const editor::Path& named) const {
        const JsonValue* v = work->document().find(named);
        return v != nullptr ? v->string : std::string{};
    }
    // What the player reads there in a language; "-" = nothing.
    [[nodiscard]] std::string said(const editor::Path& named, const std::string& file) const {
        return at(file, key(named));
    }
    [[nodiscard]] std::string at(const std::string& file, const std::string& name) const {
        const JsonValue* v = work->document().find({file, name});
        return v != nullptr ? v->string : std::string{"-"};
    }
    [[nodiscard]] editor::TextRow row(const editor::Path& named) const {
        const editor::TextTable all = work->text_table();
        const auto found = std::ranges::find(all.rows, named, &editor::TextRow::named);
        REQUIRE(found != all.rows.end());
        return *found;
    }
    [[nodiscard]] editor::Path in_map(std::vector<editor::Step> more) const {
        const editor::ChartStation* s = work->chart().find("map");
        REQUIRE(s != nullptr);
        more.insert(more.begin(), {kMainFile, std::string{"nodes"}, s->node});
        return more;
    }
    [[nodiscard]] editor::Path begin() const { return editor::begin_named(work->document(), "map"); }
    [[nodiscard]] editor::Path end() const { return editor::end_named(work->document(), "map"); }
    [[nodiscard]] std::string on_disk(const std::string& file, const std::string& name) const {
        const auto files = campaign::read_folder(work->folder());
        REQUIRE(files.has_value());
        const std::string* text = files->find(file);
        REQUIRE(text != nullptr);
        const JsonValue all = json(*text);
        const JsonValue* v = all.find(name);
        return v != nullptr ? v->string : std::string{"-"};
    }
    [[nodiscard]] std::string points() const {
        std::string out;
        for (const editor::Point& p : work->points()) {
            out += p.text.en + "\n";
        }
        return out;
    }
    [[nodiscard]] bool stops() const {
        return std::ranges::any_of(work->points(),
                                   [](const editor::Point& p) { return p.kind == editor::Advice::Kind::stop; });
    }
};
inline const editor::Path kTitle{kMainFile, std::string{"package"}, std::string{"title"}};

}  // namespace openmoo2::test
