// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Campaign files (#465, #2526): the list, drops, conflicts, --campaign and, with the player's data, playing on.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../../src/app/src/campaign_drop.hpp"
#include "../campaign/campaign_support.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/formats/zip.hpp"
#include "openmoo2/package/archive.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/titled_box.hpp"
#include "story_program.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// The files as one file on the disk; gives its number.
std::string pack(const fs::path& path, const campaign::PackageFiles& files) {
    std::vector<formats::ZipFile> entries;
    for (const auto& [name, text] : files.files) {
        entries.push_back({.name = name, .bytes = bytes_of(text)});
    }
    const std::vector<std::uint8_t> bytes = formats::write_stored_zip(entries);
    fs::create_directories(path.parent_path());
    REQUIRE_FALSE(replace_file(path, bytes).has_value());
    return sha256_hex(std::span<const std::uint8_t>{bytes});
}

}  // namespace

TEST_CASE("campaign file: the folder of the campaigns has files and folders, by name (#465)", "[app][campaign]") {
    const fs::path all = test::unique_root("campaign-file-list") / "campaigns";
    (void)pack(all / "b.omcampaign", test::small_files());
    (void)pack(all / "C.OMCAMPAIGN", test::small_files());
    (void)pack(all / "d.zip", test::small_files());  // shown with the hint about its ending
    (void)pack(all / ".omcampaign", test::small_files());
    fs::create_directories(all / "a" / "text");
    std::ofstream(all / "a" / "campaign.json") << "{}";
    std::vector<std::string> names;
    for (const fs::path& path : app::campaigns_in(all)) {
        names.push_back(content::to_utf8(path.filename()));
    }
    std::ranges::sort(names);
    CHECK(names == std::vector<std::string>{"C.OMCAMPAIGN", "a", "b.omcampaign", "d.zip"});
}

TEST_CASE("campaign drop: only the Remake asks, and copies just the bytes it showed (#2526)", "[app][campaign]") {
    const auto root = test::unique_root("campaign-drop");
    const auto folder = root / "campaigns";
    const auto file = root / "a name from somebody else.OMCAMPAIGN";
    auto files =
        test::small_files(test::with(test::small_campaign(), R"("authors":)", R"("summary":"about","authors":)"));
    files.files.back().second = test::with(test::small_texts(), "{", R"({"about":"A small story",)");
    const auto number = pack(file, files);
    app::Options options;
    options.campaign_dir = content::to_utf8(folder);
    app::Session session;
    session.game_mode = save::SidecarMode::modern;
    session.program_mode = save::SidecarMode::classic;
    CHECK(app::review_campaign_drop(options, session, file).text.empty());
    CHECK(app::review_campaign_drop(options, session, root / "wrong.zip").text.empty());
    session.program_mode = save::SidecarMode::modern;
    const auto drop = app::review_campaign_drop(options, session, file);
    INFO(drop.text);
    REQUIRE(drop.install);
    CHECK_FALSE(drop.conflict);
    CHECK(drop.text.find("Small") != std::string::npos);
    CHECK(drop.text.find("By: A") != std::string::npos);
    CHECK(drop.text.find("1.0.0") != std::string::npos);
    CHECK(drop.text.find("A small story") != std::string::npos);
    CHECK(drop.text.find("en, de") != std::string::npos);
    CHECK(drop.text.find(ui::grouped_check_number(number, 16)) != std::string::npos);
    CHECK(drop.text.find("somebody else") == std::string::npos);
    CHECK_FALSE(fs::exists(folder));
    std::ofstream(file, std::ios::binary) << "changed after the question";
    REQUIRE(drop.install(false).empty());
    const auto target = folder / ("test.small-1.0.0-" + number.substr(0, 8) + ".omcampaign");
    CHECK(app::campaigns_in(folder) == std::vector<fs::path>{target});
    const auto copied = campaign::read_files(target);
    REQUIRE(copied.has_value());
    CHECK(copied->file_sha256 == number);
    CHECK(fs::exists(file));
}

TEST_CASE("campaign drop: an exact match wins, a changed file and a new version have a choice (#2526)",
          "[app][campaign]") {
    const auto root = test::unique_root("campaign-conflicts");
    const auto folder = root / "campaigns";
    const auto first = folder / "by-hand.omcampaign";
    const auto file = root / "incoming.omcampaign";
    const auto original = pack(first, test::small_files());
    app::Options options;
    options.campaign_dir = content::to_utf8(folder);
    app::Session session;
    session.program_mode = save::SidecarMode::modern;
    const auto review = [&] { return app::review_campaign_drop(options, session, file); };
    // Same playable content, different archive.
    auto files = test::small_files();
    files.files.emplace_back("readme.txt", "a note");
    const auto other = pack(file, files);
    const auto changed = review();
    INFO(changed.text);
    REQUIRE(changed.install);
    REQUIRE(changed.conflict);
    CHECK(changed.text.find("Somebody has changed") != std::string::npos);
    for (const auto& n : {original, other}) {
        CHECK(changed.text.find(ui::grouped_check_number(n, 16)) != std::string::npos);
    }
    REQUIRE(changed.install(false).empty());
    CHECK(fs::exists(first));
    CHECK(app::campaigns_in(folder).size() == 2);
    const auto same = review();
    CHECK_FALSE(same.install);
    CHECK(same.text.find("already") != std::string::npos);

    session.language = Language::german;
    const auto next = pack(file, test::small_files(test::with(test::small_campaign(), "1.0.0", "2.0.0")));
    const auto newer = review();
    INFO(newer.text);
    REQUIRE(newer.install);
    REQUIRE(newer.conflict);
    CHECK(newer.text.find("Version: 2.0.0") != std::string::npos);
    CHECK(newer.text.find("Version 1.0.0") != std::string::npos);
    CHECK(newer.text.find("geändert") == std::string::npos);
    {
        DiskFullAfter full{0};
        CHECK_FALSE(newer.install(true).empty());
        CHECK(fs::exists(first));
    }
    REQUIRE(newer.install(true).empty());
    CHECK_FALSE(fs::exists(first));
    CHECK(app::campaigns_in(folder).size() == 2);
    CHECK(fs::exists(folder / ("test.small-2.0.0-" + next.substr(0, 8) + ".omcampaign")));
    CHECK_FALSE(review().install);

    // The matching version comes after the other one in the list. Its three numbers count.
    (void)pack(file, test::small_files(test::with(test::small_campaign(), "1.0.0", "02.0.0")));
    const auto same_version = review();
    REQUIRE(same_version.conflict);
    CHECK(same_version.text.find("Jemand hat die Datei geändert") != std::string::npos);
    CHECK(same_version.text.find(ui::grouped_check_number(next, 16)) != std::string::npos);
    CHECK(same_version.text.find(ui::grouped_check_number(other, 16)) == std::string::npos);
}

TEST_CASE("campaign drop: no silent overwrite, also when the folder changes during the question (#2526)",
          "[app][campaign]") {
    const auto root = test::unique_root("campaign-drop-change");
    const auto folder = root / "campaigns";
    const auto old = folder / "old.omcampaign";
    const auto file = root / "other.omcampaign";
    (void)pack(old, test::small_files());
    const auto number = pack(file, test::small_files(test::with(test::small_campaign(), "1.0.0", "1.0.1")));
    const auto occupied = folder / ("test.small-1.0.1-" + number.substr(0, 8) + ".omcampaign");
    std::ofstream(occupied) << "keep me";
    app::Options options;
    options.campaign_dir = content::to_utf8(folder);
    app::Session session;
    session.program_mode = save::SidecarMode::modern;
    const auto drop = app::review_campaign_drop(options, session, file);
    REQUIRE(drop.install);
    REQUIRE(drop.conflict);
    std::ofstream(old) << "changed";
    CHECK_FALSE(drop.install(true).empty());
    CHECK(fs::file_size(old) == 7);
    const auto again = app::review_campaign_drop(options, session, file);
    REQUIRE(again.install);
    REQUIRE(again.install(false).empty());
    CHECK(fs::file_size(occupied) == 7);
    CHECK(app::campaigns_in(folder).size() == 3);
}

TEST_CASE("campaign drop: COPY makes the folder with those above it (#2830)", "[app][campaign]") {
    const auto root = test::unique_root("campaign-drop-folders");
    const auto file = root / "new.omcampaign";
    const auto folder = root / "never" / "made" / "campaigns";
    (void)pack(file, test::small_files());
    app::Options options;
    options.campaign_dir = content::to_utf8(folder);
    app::Session session;
    session.program_mode = save::SidecarMode::modern;
    const auto drop = app::review_campaign_drop(options, session, file);
    REQUIRE(drop.install);
    CHECK_FALSE(fs::exists(root / "never"));  // only looked at so far
    CHECK(drop.install(false).empty());
    CHECK(app::campaigns_in(folder).size() == 1);
}

TEST_CASE("campaign drop: REPLACE takes away only the file that was shown (#2526)", "[app][campaign]") {
    const auto root = test::unique_root("campaign-drop-retire");
    const auto folder = root / "campaigns";
    const auto old = folder / "old.omcampaign";
    const auto file = root / "new.omcampaign";
    (void)pack(old, test::small_files());
    // Somebody's file has the name that the old one would get while it is looked at once more.
    const auto taken = folder / "old-old-1.omcampaign";
    std::ofstream(taken) << "keep me";
    const auto number = pack(file, test::small_files(test::with(test::small_campaign(), "1.0.0", "1.0.1")));
    app::Options options;
    options.campaign_dir = content::to_utf8(folder);
    app::Session session;
    session.program_mode = save::SidecarMode::modern;
    const auto drop = app::review_campaign_drop(options, session, file);
    REQUIRE(drop.conflict);
    REQUIRE(drop.install(true).empty());
    CHECK(app::campaigns_in(folder) ==
          std::vector<fs::path>{taken, folder / ("test.small-1.0.1-" + number.substr(0, 8) + ".omcampaign")});
    CHECK(fs::file_size(taken) == 7);
}

TEST_CASE("campaign drop: while another program works in the folder nothing is copied (#2526)", "[app][campaign]") {
    const auto root = test::unique_root("campaign-drop-lock");
    const auto folder = root / "campaigns";
    const auto file = root / "new.omcampaign";
    (void)pack(file, test::small_files());
    fs::create_directories(folder);
    app::Options options;
    options.campaign_dir = content::to_utf8(folder);
    app::Session session;
    session.program_mode = save::SidecarMode::modern;
    const auto drop = app::review_campaign_drop(options, session, file);
    REQUIRE(drop.install);
    std::string said;
    {
        const FolderLock other(folder);
        REQUIRE(other.held());
        std::thread([&] { said = drop.install(false); }).join();  // the lock is one of the thread on Windows
    }
    CHECK(said.find("have changed") != std::string::npos);
    CHECK(app::campaigns_in(folder).empty());
    CHECK(drop.install(false).empty());
    CHECK(app::campaigns_in(folder).size() == 1);
}

TEST_CASE("campaign drop: a full list can replace, but takes no more (#2526)", "[app][campaign]") {
    const auto root = test::unique_root("campaign-drop-full");
    const auto folder = root / "campaigns";
    const auto file = root / "new.omcampaign";
    const auto first = folder / "000.omcampaign";
    (void)pack(first, test::small_files());
    const auto others = folder / "001.omcampaign";
    (void)pack(others, test::small_files(test::with(test::small_campaign(), "test.small", "test.other")));
    for (std::size_t n = 2; n < app::kMostListed; ++n) {
        fs::copy_file(others, folder / (std::to_string(1000 + n) + ".omcampaign"));
    }
    std::ofstream(folder / "a.zip") << "a hint takes no place";
    REQUIRE(app::campaigns_in(folder).size() == app::kMostListed);
    (void)pack(file, test::small_files(test::with(test::small_campaign(), "1.0.0", "1.0.1")));
    app::Options options;
    options.campaign_dir = content::to_utf8(folder);
    app::Session session;
    session.program_mode = save::SidecarMode::modern;
    const auto drop = app::review_campaign_drop(options, session, file);
    INFO(drop.text);
    REQUIRE(drop.conflict);
    CHECK(drop.install(false).find("200") != std::string::npos);  // KEEP BOTH would hide another one
    // The same with a campaign in a folder that is called like a zip: it takes a place, too.
    const auto last = folder / (std::to_string(1000 + app::kMostListed - 1) + ".omcampaign");
    fs::rename(last, root / "aside");
    fs::create_directories(folder / "story.zip");
    std::ofstream(folder / "story.zip" / "campaign.json") << "{}";
    const auto beside_folder = app::review_campaign_drop(options, session, file);
    REQUIRE(beside_folder.install);
    CHECK(beside_folder.install(false).find("200") != std::string::npos);
    fs::remove_all(folder / "story.zip");
    fs::rename(root / "aside", last);
    CHECK(fs::exists(first));
    REQUIRE(drop.install(true).empty());
    CHECK_FALSE(fs::exists(first));
    bool more = true;
    CHECK(app::campaigns_in(folder, nullptr, &more).size() == app::kMostListed);
    CHECK_FALSE(more);
    // One too many: the list cannot show it, and it could be this very file.
    fs::copy_file(others, folder / "one-more.omcampaign");
    CHECK(app::campaigns_in(folder, nullptr, &more).size() == app::kMostListed);
    CHECK(more);
    (void)pack(file, test::small_files(test::with(test::small_campaign(), "1.0.0", "1.0.2")));
    CHECK_FALSE(app::review_campaign_drop(options, session, file).install);
}

// The old file changes behind the last look at it, so it is not the one of the question any more and stays.
TEST_CASE("campaign drop: in a full list REPLACE takes the new file back when the old one stays (#2777)",
          "[app][campaign]") {
    for (const bool full : {true, false}) {
        CAPTURE(full);
        const auto root = test::unique_root(full ? "campaign-drop-full-stays" : "campaign-drop-some-stays");
        const auto folder = root / "campaigns";
        const auto file = root / "new.omcampaign";
        const auto first = folder / "000.omcampaign";
        (void)pack(first, test::small_files());
        const auto others = folder / "001.omcampaign";
        (void)pack(others, test::small_files(test::with(test::small_campaign(), "test.small", "test.other")));
        const std::size_t count = full ? app::kMostListed : 5;
        for (std::size_t n = 2; n < count; ++n) {
            fs::copy_file(others, folder / (std::to_string(1000 + n) + ".omcampaign"));
        }
        (void)pack(file, test::small_files(test::with(test::small_campaign(), "1.0.0", "1.0.1")));
        app::Options options;
        options.campaign_dir = content::to_utf8(folder);
        app::Session session;
        session.program_mode = save::SidecarMode::modern;
        const auto drop = app::review_campaign_drop(options, session, file);
        REQUIRE(drop.conflict);
        std::string said;
        {
            const InsteadOfFlush changed([&](const fs::path& p) {
                if (p == folder) {
                    std::ofstream(first, std::ios::binary | std::ios::app) << "somebody else";
                }
                return true;
            });
            said = drop.install(true);
        }
        CHECK((said.find("Nothing was changed") != std::string::npos) == full);
        CHECK((said.find("was copied") != std::string::npos) != full);
        CHECK(fs::exists(first));
        bool more = true;
        CHECK(app::campaigns_in(folder, nullptr, &more).size() == (full ? count : count + 1));
        CHECK_FALSE(more);
    }
}

namespace {

// A network game that only is there.
class StillGame final : public app::NetGame {
public:
    void frame() override {}
    void begins_waiting() override {}
    ui::Transition goes_on(const std::string& /*name*/) override { return ui::Transition::stay(); }
    [[nodiscard]] bool may_sit(sim::PlayerId /*empire*/) const override { return false; }
    [[nodiscard]] ui::OthersView others() const override { return {}; }
    [[nodiscard]] bool over() const override { return false; }
};

// A screen with this name, and perhaps with a question that a click answers for good.
class Stand final : public ui::Screen {
public:
    explicit Stand(std::string name, bool asks = false) : name_(std::move(name)), asks_(asks) {}
    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        return asks_ ? std::optional<std::int64_t>{0} : std::nullopt;
    }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& /*surface*/) override {}

private:
    std::string name_;
    bool asks_;
};

}  // namespace

// Made-up data with the pictures of a box, so that the question opens as with real ones.
static fs::path data_with_box(const std::string& name) {
    fs::path dir = test::make_galaxy_data(name);
    const auto part = test::square_picture(1, 3);
    const auto spot = test::RleFrame(0).run(0, {3}).done();
    test::write_galaxy_file(dir / "TEXTBOX.LBX",
                            test::make_lbx({part, part, part, test::make_picture(1, 1, {spot, spot})}));
    std::vector<formats::Bytes> fonts(16, test::make_palette_entry());
    fonts[0] = test::make_galaxy_font_entry();
    test::write_galaxy_file(dir / "FONTS.LBX", test::make_lbx(fonts));
    return dir;
}

// Whoever plays on elsewhere never waits for this question, and it reads no folder that an import is changing.
TEST_CASE("campaign drop: a file waits for a network game, a battle, a question and an import (#2776)",
          "[app][campaign][net]") {
    const auto root = test::unique_root("campaign-drop-waits");
    const auto file = root / "new.omcampaign";
    const auto other = root / "other.omcampaign";
    (void)pack(file, test::small_files());
    (void)pack(other, test::small_files(test::with(test::small_campaign(), "test.small", "test.other")));
    app::Options options;
    options.data_dir = content::to_utf8(data_with_box("openmoo2-drop-waits"));
    options.campaign_dir = content::to_utf8(root / "campaigns");
    app::Session session;
    session.program_mode = session.game_mode = save::SidecarMode::modern;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(options.data_dir));
    app::open_assets(session);
    REQUIRE(session.assets);
    REQUIRE(ui::load_notice_box_art(*session.assets).has_value());  // without it no question ever opens
    REQUIRE(session.assets->fonts().has_value());
    ui::ScreenStack stack;
    stack.set_fade_speed(0);
    app::DroppedFiles dropped;
    const auto taken = [&] {
        dropped.take_up(options, session, stack);
        return !dropped.waiting();
    };
    const auto words = [&]() -> std::string {
        const auto* box = dynamic_cast<const ui::ChoiceBoxScreen*>(stack.top());
        REQUIRE(box != nullptr);
        std::string out = box->words().text;
        stack.request(ui::Transition::pop());
        return out;
    };
    stack.reset(std::make_unique<Stand>("main-menu"));
    dropped.add(content::to_utf8(root / "picture.png"));
    CHECK_FALSE(dropped.waiting());  // nothing for this program

    // Nobody waits: at once, and no word about waiting.
    dropped.add(content::to_utf8(file));
    REQUIRE(taken());
    CHECK(words().find("had to wait") == std::string::npos);

    // Dropped on the import page of the first start, before this stack was there (#2829).
    dropped.add_early(content::to_utf8(root / "picture.png"));
    CHECK_FALSE(dropped.waiting());
    dropped.add_early(content::to_utf8(file));
    REQUIRE(taken());
    CHECK(words().find("had to wait") != std::string::npos);
    dropped.add(content::to_utf8(file));  // the next one did not wait
    REQUIRE(taken());
    CHECK(words().find("had to wait") == std::string::npos);

    const auto waits_until = [&](std::string_view what, const auto& over) {
        CAPTURE(what);
        dropped.add(content::to_utf8(file));
        CHECK_FALSE(taken());
        CHECK_FALSE(taken());
        over();
        REQUIRE(taken());
        CHECK(words().find("had to wait") != std::string::npos);
    };
    session.net_game = std::make_shared<StillGame>();
    waits_until("a network game", [&] { session.net_game.reset(); });
    for (const char* const name : {"turn-battles", "tactical", "ground-combat", "import", "choice-box"}) {
        // Also with a harmless page over it.
        stack.push(std::make_unique<Stand>(name));
        stack.push(std::make_unique<Stand>("help-box"));
        waits_until(name, [&] { stack.reset(std::make_unique<Stand>("main-menu")); });
    }
    stack.push(std::make_unique<Stand>("council", true));
    waits_until("a question", [&] { stack.request(ui::Transition::pop()); });
    session.run.active = true;
    waits_until("a run of turns", [&] { session.run.active = false; });

    // One file at a time; the same one twice is no other file.
    dropped.add(content::to_utf8(file));
    dropped.add(content::to_utf8(file));
    REQUIRE(taken());
    CHECK(words().find("drop the others again") == std::string::npos);
    dropped.add(content::to_utf8(file));
    dropped.add(content::to_utf8(other));
    REQUIRE(taken());
    const std::string both = words();
    CHECK(both.find("drop the others again") != std::string::npos);
    CHECK(both.find("had to wait") == std::string::npos);
}

TEST_CASE("campaign drop: a file that is too large is refused in plain words (#2836)", "[app][campaign]") {
    const auto root = test::unique_root("campaign-drop-large");
    fs::create_directories(root);
    const auto file = root / "large.omcampaign";
    std::ofstream(file, std::ios::binary) << "PK";
    fs::resize_file(file, package::kMostPackageBytes + 1);
    app::Options options;
    options.campaign_dir = content::to_utf8(root / "campaigns");
    for (const auto language : {Language::english, Language::german}) {
        app::Session session;
        session.language = language;
        session.program_mode = save::SidecarMode::modern;
        const auto drop = app::review_campaign_drop(options, session, file);
        CHECK_FALSE(drop.install);
        CHECK(drop.text == (language == Language::german ? "Diese Datei ist zu groß für eine Kampagne."
                                                         : "This file is too large for a campaign."));
    }
    fs::remove(file);
}

// A question that is answered closes; nothing else would show that it worked.
TEST_CASE("campaign drop: one line says that COPY and REPLACE worked, also over the list (#2837)", "[app][campaign]") {
    const auto root = test::unique_root("campaign-drop-told");
    app::Options options;
    options.data_dir = content::to_utf8(data_with_box("openmoo2-drop-told"));
    for (const auto language : {Language::english, Language::german}) {
        const bool de = language == Language::german;
        CAPTURE(de);
        const auto file = root / (de ? "de.omcampaign" : "en.omcampaign");
        options.campaign_dir = content::to_utf8(root / (de ? "de" : "en"));
        app::Session session;
        session.language = language;
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        session.files = std::make_unique<content::DataFiles>(content::from_utf8(options.data_dir));
        app::open_assets(session);
        REQUIRE(session.assets);
        session.language = language;  // the made-up data had set its own
        ui::ScreenStack stack;
        stack.set_fade_speed(0);
        // Drops the file over this screen and takes the answer with this number; the words of the box behind it.
        const auto told_over = [&](const std::string& below, char answer) -> std::string {
            stack.reset(std::make_unique<Stand>(below));
            app::DroppedFiles dropped;
            dropped.add(content::to_utf8(file));
            dropped.take_up(options, session, stack);
            REQUIRE(stack.top()->name() == "choice-box");
            for (int n = 0; n < 40; ++n) {
                stack.tick();
            }
            ui::InputEvent press;
            press.type = ui::InputEvent::Type::key_down;
            press.key = ui::Key::character;
            press.character = answer;
            stack.handle(press);
            for (int n = 0; n < 20 && stack.top()->name() == "choice-box"; ++n) {
                stack.tick();
            }
            const auto* box = dynamic_cast<const ui::TitledBoxScreen*>(stack.top());
            std::string said = box != nullptr ? box->text() : std::string{stack.top()->name()};
            std::ranges::replace(said, '\n', ' ');  // the lines of the box
            return said;
        };
        (void)pack(file, test::small_files());
        const std::string copied = told_over("main-menu", '1');
        CAPTURE(copied);
        CHECK(copied.find(de ? "wurde kopiert" : "was copied") != std::string::npos);
        (void)pack(file, test::small_files(test::with(test::small_campaign(), "1.0.0", "1.0.1")));
        CHECK(told_over("main-menu", '3') == "main-menu");  // CANCEL
        const std::string replaced = told_over("galaxy-map", '2');
        CAPTURE(replaced);
        CHECK(replaced.find(de ? "neue ersetzt" : "was replaced") != std::string::npos);
        (void)pack(file, test::small_files(test::with(test::small_campaign(), "1.0.0", "1.0.2")));
        // Among many campaigns the new one can stand on another page of the list.
        CHECK(told_over("campaign-list", '1').find(de ? "wurde kopiert" : "was copied") != std::string::npos);
        CHECK(app::campaigns_in(app::campaign_folder(options)).size() == 2);
    }
}

TEST_CASE("campaign drop: no copy of a bad archive, a bad campaign, a zip or a link (#2526)", "[app][campaign]") {
    const auto root = test::unique_root("campaign-drop-bad");
    const auto folder = root / "campaigns";
    const auto file = root / "file.omcampaign";
    app::Options options;
    options.campaign_dir = content::to_utf8(folder);
    app::Session session;
    session.program_mode = save::SidecarMode::modern;
    const auto refused = [&](const fs::path& path) {
        const auto drop = app::review_campaign_drop(options, session, path);
        CHECK_FALSE(drop.install);
        CHECK_FALSE(drop.text.empty());
        return drop.text;
    };
    fs::create_directories(root);
    // Plain words, whole: names of files, numbers of bytes and what is wrong with an archive are for the log (#2836).
    const auto plain = [&](std::string_view en, std::string_view de) {
        for (const auto language : {Language::english, Language::german}) {
            session.language = language;
            const std::string said = refused(file);
            INFO(said);
            CHECK(said.find(language == Language::german ? de : en) != std::string::npos);
            CHECK(said.ends_with("."));
            for (const std::string_view word : {"zip", "archive", "Archiv", "byte", "Byte", "json", "..."}) {
                CHECK(said.find(word) == std::string::npos);
            }
        }
        session.language = Language::english;
    };
    std::ofstream(file) << "not a campaign";
    plain("This file is damaged", "Diese Datei ist beschädigt");
    (void)pack(file, test::small_files());
    fs::resize_file(file, fs::file_size(file) / 2);  // half of a download
    plain("This file is damaged", "Diese Datei ist beschädigt");
    {
        auto files = test::small_files();
        std::erase_if(files.files, [](const auto& f) { return f.first == "campaign.json"; });
        (void)pack(file, files);
        plain("no campaign", "keine Kampagne");
    }
    fs::resize_file(file, package::kMostPackageBytes + 1);
    CHECK(refused(file).find("too large") != std::string::npos);
    (void)pack(file, test::small_files(test::with(test::small_campaign(), "test.small", "../outside")));
    plain("This campaign has mistakes in it", "In dieser Kampagne stecken Fehler");
    // Made for a newer version, and it says so.
    (void)pack(file, test::small_files(
                         test::with(test::small_campaign(), R"("format_version": "1.)", R"("format_version": "9.)")));
    CHECK(refused(file).find("mistakes") == std::string::npos);
    CHECK(refused(root / "file.ZIP").find(".omcampaign") != std::string::npos);
    session.language = Language::german;
    CHECK(refused(root / "file.zip").find("Endung") != std::string::npos);
    CHECK_FALSE(fs::exists(folder));
    const auto number = pack(file, test::small_files(test::with(test::small_campaign(), "test.small", "nul.small")));
    options.campaign_dir = content::to_utf8(root / "devices");
    const auto device = app::review_campaign_drop(options, session, file);
    REQUIRE(device.install);
    REQUIRE(device.install(false).empty());
    CHECK(fs::exists(root / "devices" / ("-nul.small-1.0.0-" + number.substr(0, 8) + ".omcampaign")));
    options.campaign_dir = content::to_utf8(folder);
    const auto drop = app::review_campaign_drop(options, session, file);
    REQUIRE(drop.install);
    fs::create_directory(root / "outside");
    std::error_code ec;
    fs::create_directory_symlink(root / "outside", folder, ec);
    if (!ec) {
        CHECK_FALSE(drop.install(false).empty());
        (void)refused(file);
        CHECK(fs::is_empty(root / "outside"));
    }
}

TEST_CASE("campaign drop: zip hint, cancel, add to the list and replace during play (#2526, needs MOO2_LBX_DIR)",
          "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto root = test::unique_root("campaign-drop-play");
    const auto folder = root / "campaigns";
    const auto zip = folder / "story.ZIP";
    const auto file = root / "story.omcampaign";
    auto files = test::sample_campaign()->files;
    (void)pack(zip, files);
    const auto first = pack(file, files);
    test::StoryProgram p{dir, root / "saves"};
    auto list = app::open_campaign_list(p.options, p.session);
    REQUIRE(list.has_value());
    p.stack.request(ui::Transition::push(std::move(*list)));
    const auto* before = dynamic_cast<const ui::CampaignListScreen*>(p.stack.top());
    REQUIRE(before != nullptr);
    REQUIRE(before->rows().size() == 1);
    CHECK_FALSE(before->rows().front().playable);
    CHECK(before->rows().front().summary == app::review_campaign_drop(p.options, p.session, zip).text);
    const auto drop = [&](const fs::path& path) { p.stack.request(app::drop_campaign(p.options, p.session, path)); };
    drop(zip);
    CHECK(p.box().find(".omcampaign") != std::string::npos);
    for (int n = 0; n < 3 && p.top() == "titled-box"; ++n) {
        p.press(ui::Key::enter);  // the first key of all may only show the mark
    }
    REQUIRE(p.top() == "campaign-list");
    drop(file);
    REQUIRE(p.top() == "choice-box");
    p.press(ui::Key::escape);
    CHECK(p.top() == "campaign-list");
    CHECK(app::campaigns_in(folder).size() == 1);
    drop(file);
    p.choose(0);
    CHECK(p.box().find("was copied") != std::string::npos);  // over the list
    for (int n = 0; n < 3 && p.top() == "titled-box"; ++n) {
        p.press(ui::Key::enter);
    }
    p.stack.tick();
    const auto* after = dynamic_cast<const ui::CampaignListScreen*>(p.stack.top());
    REQUIRE(after != nullptr);
    REQUIRE(after->rows().size() == 2);
    REQUIRE(after->rows().front().check == first);
    for (int n = 0; n < 3 && p.top() == "campaign-list"; ++n) {
        p.press(ui::Key::enter);
    }
    p.read();
    REQUIRE(p.top() == "galaxy-map");
    REQUIRE(p.session.campaign);
    const auto playing = p.session.campaign;
    files.files.emplace_back("readme.txt", "a change");
    const auto second = pack(file, files);
    drop(file);
    const auto* question = dynamic_cast<const ui::ChoiceBoxScreen*>(p.stack.top());
    REQUIRE(question != nullptr);
    REQUIRE(question->options().size() == 3);
    CHECK(question->options()[0].text == "KEEP BOTH");
    CHECK(question->options()[1].text == "REPLACE");
    p.choose(1);
    CHECK(p.box().find("was replaced") != std::string::npos);
    p.read();
    REQUIRE(p.top() == "galaxy-map");
    CHECK(p.session.campaign == playing);
    CHECK(playing->run.file_sha256 == first);
    const auto paths = app::campaigns_in(folder);
    REQUIRE(paths.size() == 2);
    const auto replacement = campaign::read_files(paths.front());
    REQUIRE(replacement.has_value());
    CHECK(replacement->file_sha256 == second);
    CHECK(fs::exists(zip));
}

TEST_CASE("campaign file: --campaign says what is wrong with a file, in the language of the game (#465)",
          "[app][campaign]") {
    const fs::path root = test::unique_root("campaign-file-start");
    fs::create_directories(root);
    std::ofstream(root / "page.omcampaign", std::ios::binary) << "<html>not found</html>";
    app::Options options;
    app::Session session;
    session.program_mode = session.game_mode = save::SidecarMode::modern;
    options.campaign = content::to_utf8(root / "page.omcampaign");
    const auto page = app::start_campaign_folder(options, session);
    REQUIRE_FALSE(page);
    INFO(page.error());
    CHECK(page.error().find("the archive cannot be read") != std::string::npos);
    CHECK(page.error().find("folder") == std::string::npos);
    session.language = Language::german;
    (void)pack(root / "broken.omcampaign",
               test::small_files(test::with(test::small_campaign(), "\"to\": \"good\"", "\"to\": \"heaven\"")));
    options.campaign = content::to_utf8(root / "broken.omcampaign");
    const auto broken = app::start_campaign_folder(options, session);
    REQUIRE_FALSE(broken);
    INFO(broken.error());
    CHECK(broken.error().find("diese Station gibt es nicht") != std::string::npos);
}

TEST_CASE("campaign file: listed, started, saved and played on without the file (#465, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("campaign-file-play");
    const fs::path file = root / "campaigns" / "three-endings.omcampaign";
    const std::string number = pack(file, test::sample_campaign()->files);
    std::ofstream(root / "campaigns" / "z-page.omcampaign", std::ios::binary) << "<html>";
    {
        test::StoryProgram p{dir, root / "saves"};
        auto list = app::open_campaign_list(p.options, p.session);
        REQUIRE(list.has_value());
        p.stack.request(ui::Transition::push(std::move(*list)));
        const auto* screen = dynamic_cast<const ui::CampaignListScreen*>(p.stack.top());
        REQUIRE(screen != nullptr);
        REQUIRE(screen->rows().size() == 2);
        const ui::CampaignRow& row = screen->rows()[0];
        CHECK(row.playable);
        CHECK(row.title == "Three endings");
        CHECK(row.check == number);
        CHECK_FALSE(screen->rows()[1].playable);
        CHECK(screen->rows()[1].title == "z-page.omcampaign");
        CHECK(screen->rows()[1].summary.find("cannot be read") != std::string::npos);

        p.press(ui::Key::enter);  // PLAY
        p.read();
        INFO("on top: " << p.top());
        REQUIRE(p.top() == "galaxy-map");
        REQUIRE(p.session.campaign);
        CHECK(p.session.campaign->run.file_sha256 == number);
        const std::string error = app::end_turn(p.session);
        INFO(error);
        REQUIRE(error.empty());
    }
    fs::remove(file);  // a game holds its own copy
    test::StoryProgram p{dir, root / "saves"};
    p.go_on();
    p.read();
    REQUIRE(p.top() == "galaxy-map");
    REQUIRE(p.session.campaign);
    CHECK(p.session.campaign->run.file_sha256 == number);
    std::error_code ec;
    fs::remove_all(root, ec);
}

TEST_CASE("campaign file: its script is asked for, also by its name on the command line (#465, needs MOO2_LBX_DIR)",
          "[app][campaign][script][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    auto files = test::small_files(
        test::with(test::small_campaign(), "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": ["));
    files.files.insert(files.files.begin() + 1,
                       {std::string{campaign::kScriptFile}, "on('turn_end', function(event) end)\n"});
    REQUIRE(campaign::open_package(files).has_value());
    const fs::path root = test::unique_root("campaign-file-script");
    (void)pack(root / "s.omcampaign", files);
    fs::create_directories(root / "folder" / "text");
    fs::create_directories(root / "folder" / "script");
    for (const auto& [name, text] : files.files) {
        std::ofstream(root / "folder" / name, std::ios::binary) << text;
    }
    for (const bool packed : {true, false}) {
        CAPTURE(packed);
        test::StoryProgram p{dir, root / (packed ? "saves-file" : "saves-folder")};
        p.options.campaign = content::to_utf8(root / (packed ? "s.omcampaign" : "folder"));
        auto started = app::start_campaign_folder(p.options, p.session);
        INFO((started ? std::string{} : started.error()));
        REQUIRE(started.has_value());
        if (packed) {
            // The command line builds a fresh stack from these two screens.
            REQUIRE(started->next);
            REQUIRE(started->above);
            CHECK(started->next->name() == "main-menu");
            CHECK(started->above->name() == "confirm-box");
        }
        p.stack.request(std::move(*started));
        INFO("on top: " << p.top());
        CHECK(static_cast<bool>(p.session.campaign) != packed);  // nothing has begun before the answer
        if (packed) {
            ui::Surface surface;
            p.stack.draw(surface);
            p.press(ui::Key::character, 'n');
            REQUIRE_FALSE(p.stack.empty());
            CHECK(p.top() == "main-menu");
            // The question itself was seen: most of its middle is not the menu, and its words are bright.
            ui::Surface menu;
            p.stack.draw(menu);
            const auto colours = surface.rgb_palette();
            constexpr render::Rect kText{206, 152, 224, 126};
            std::int32_t other = 0, bright = 0;
            for (std::int32_t y = kText.y; y < kText.y + kText.h; ++y) {
                for (std::int32_t x = kText.x; x < kText.x + kText.w; ++x) {
                    const auto index = surface.pixels().at({x, y});
                    const bool same = index == menu.pixels().at({x, y});
                    const auto& c = colours.colors[index];
                    other += same ? 0 : 1;
                    bright += !same && c.r > 100 ? 1 : 0;
                }
            }
            CHECK(other > kText.w * kText.h / 2);
            CHECK(bright > 500);
            CHECK_FALSE(p.session.campaign);
            auto again = app::start_campaign_folder(p.options, p.session);
            REQUIRE(again);
            p.stack.request(std::move(*again));
            REQUIRE(p.top() == "confirm-box");
            p.press(ui::Key::character, 'y');
            REQUIRE(p.session.campaign);
        }
    }
    std::error_code ec;
    fs::remove_all(root, ec);
}
