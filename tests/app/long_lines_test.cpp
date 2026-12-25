// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A very long name or line in a file (#1115): the advice below it stays in the import window, the log's lines stay
// short. Made-up files only.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <numeric>
#include <string>
#include <string_view>
#include <vector>

#include "../formats/synthetic_zip.hpp"
#include "../log_to_file.hpp"
#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "first_start_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/import_flow.hpp"
#include "openmoo2/app/import_screen.hpp"
#include "openmoo2/app/import_texts.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/content/prepared.hpp"
#include "openmoo2/content/source.hpp"
#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/render/plain_font.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/sidecar.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
namespace fx = openmoo2::test::first_start;

namespace {

constexpr std::size_t kLongestLine = 9000;  // of the log, with the time and the place

// What the window shows of a text: its first ten lines, joined.
std::string in_the_window(const std::string& text) {
    namespace layout = app::import_layout;
    const auto lines = render::plain_wrap(text, layout::kDetail.w - 16, layout::kBodyScale);
    const auto shown = std::min<std::ptrdiff_t>(std::ssize(lines), layout::kDetailLines);
    return std::accumulate(lines.begin(), lines.begin() + shown, std::string{},
                           [](std::string all, const std::string& line) { return std::move(all) + line + " "; });
}

// Ends the log and looks at its lines: there are some, and none is long.
void check_log(const fs::path& file) {
    const std::vector<std::string> lines = test::end_log(file);
    CHECK_FALSE(lines.empty());
    std::size_t most = 0;
    for (const std::string& line : lines) {
        most = std::max(most, line.size());
    }
    CHECK(most <= kLongestLine);
}

}  // namespace

TEST_CASE("long lines: a name in a cue sheet or an archive leaves the advice in the window (#1115)",
          "[app][first-start][content]") {
    const fs::path root = fx::scratch("long-names");
    const std::string_view part = GENERATE("n", "\xC3\xBC", "a name ");
    std::string name;
    while (name.size() < 60000) {
        name += part;
    }
    const std::string tracks = "  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n";
    fx::write_file(root / "name.cue", "FILE \"" + name + ".bin\" BINARY\n" + tracks);
    fx::write_file(root / "kind.cue", "FILE \"a.bin\" " + name + "\n" + tracks);
    fx::write_file(root / "track.cue", "FILE \"a.bin\" BINARY\n  TRACK 01 " + name + "\n");
    test::write_bytes(root / "name.zip", test::build_zip({{name + "\xC3\xBC.LBX", {'x'}, {}}}));
    test::write_bytes(root / "file.zip", test::build_zip({{name + ".LBX", {'x'}, {}}}));

    test::log_to(root / "x.log");
    const content::EditionTable table = fx::fake_table();
    content::PrepareOptions options;
    options.scratch_dir = root / "scratch";
    for (const char* file : {"name.cue", "kind.cue", "track.cue", "name.zip", "file.zip"}) {
        INFO(file);
        const auto check = content::check_source({content::SourceKind::disc_image, root / file, file}, table, options);
        REQUIRE_FALSE(check.readable);
        INFO(check.error);
        CHECK(check.error.size() <= 2 * content::kMostSentenceLetters + 5);
        CHECK(is_utf8(check.error));
        for (const std::string& value : check.error_message.args) {
            CHECK(value.size() <= 2 * content::kMostValueLetters + 5);
            CHECK(is_utf8(value));
        }
        const std::string english = in_the_window(app::describe_entry(check, Language::english));
        const std::string german = in_the_window(app::describe_entry(check, Language::german));
        CHECK(english.find("choose another copy.") != std::string::npos);
        CHECK(german.find("andere Kopie.") != std::string::npos);
        // The same sentence after an import that failed.
        app::FlowSnapshot failed;
        failed.phase = app::FlowPhase::failed;
        failed.error = check.error;
        failed.error_message = check.error_message;
        CHECK(in_the_window(app::describe_failure(failed, Language::english)).find("choose another one.") !=
              std::string::npos);
        CHECK(in_the_window(app::describe_failure(failed, Language::german)).find("wähle eine andere.") !=
              std::string::npos);
    }
    check_log(root / "x.log");
}

TEST_CASE("long lines: the error of an import keeps the beginning and the reason (#1115)", "[content][first-start]") {
    const std::string name(5000, 'n');
    const content::ImportError e("io-error", "cannot read '" + name + "': the disc is dirty", "file-unreadable",
                                 {name, "the disc is dirty"});
    const std::string text = e.what();
    CHECK(text.starts_with("cannot read 'nnn"));
    CHECK(text.ends_with("nnn': the disc is dirty"));
    CHECK(text.size() == content::kMostSentenceLetters + 5);
    REQUIRE(e.args().size() == 2);
    CHECK(e.args()[0].size() == content::kMostValueLetters + 5);
    CHECK(e.args()[1] == "the disc is dirty");
    CHECK(e.message().text == text);
    // An ordinary one stays as it is, also with two long paths.
    const std::string path(200, 'p');
    const std::string both = "cannot rename '" + path + "' to '" + path + "': in use";
    CHECK(content::ImportError("io-error", both, "cannot-rename", {path, path}).what() == both);
}

TEST_CASE("long lines: a shortened error holds no part of the home folder (#1115)", "[content][first-start]") {
    std::string home = crash::home_folder();
    if (home.empty()) {
        SKIP("this system names no home folder");
    }
    std::ranges::replace(home, '\\', '/');
    for (std::size_t letters = 1; letters < 700; ++letters) {
        const std::string name(letters, 'n');
        const std::string message = home + "/a.cue: the cue sheet names '" + name +
                                    "', which is not next to it (looked "
                                    "for '" +
                                    home + "/" + name + "')";
        const content::ImportError e("disc-image-invalid", message, "disc-error", {message});
        for (const std::string& text : {std::string{e.what()}, e.args()[0]}) {
            INFO(text);
            for (std::size_t at = text.find('/'); text != message && at != std::string::npos;
                 at = text.find('/', at + 1)) {
                REQUIRE(at > 0);
                CHECK((text[at - 1] == '~' || text[at - 1] == ' '));  // nothing but "~" before it, or the cut
            }
        }
    }
}

TEST_CASE("long lines: the first line and a value of a companion file (#1115)", "[app][save]") {
    const std::string hash(64, 'a');
    const std::string rest = "remake 1.0.0\nmode modern\nruleset classic-1.31\nrules-hash " + hash + "\n";
    const std::string line(3 * 1024 * 1024, 'x');
    const fs::path root = fx::scratch("long-companion");
    auto made = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(made.has_value());
    made->header.header_u32_0 = save::kFormatVersion;
    made->header.colony_slot_high_water = 10;
    made->header.stardate_x10 = 35001;
    REQUIRE(save::write_original_save_file(root / "SAVE1.GAM", *made).has_value());
    test::log_to(root / "x.log");
    for (const std::string& text :
         {line + "\n" + rest, "openmoo2-sidecar 3\n" + rest + "option " + line + "\n",
          "openmoo2-sidecar 3\n" + rest + line + " 1\n", "openmoo2-sidecar 3\nmode " + line + "\n"}) {
        fx::write_file(save::sidecar_path(root / "SAVE1.GAM"), text);
        const auto read = save::load_save_with_sidecar(root / "SAVE1.GAM");
        REQUIRE(read.has_value());
        CHECK_FALSE(read->sidecar.has_value());  // as before: the game loads without it
        REQUIRE_FALSE(read->warnings.empty());
        for (const std::string& w : read->warnings) {
            CHECK(w.size() < 1000);
            OPENMOO2_LOG_WARN("app", "{}", w);  // as the program does
        }
    }
    check_log(root / "x.log");
}

TEST_CASE("long lines: a line of the settings file (#1115)", "[app][config]") {
    const fs::path root = fx::scratch("long-settings");
    const std::string line(200000, 'x');
    fx::write_file(root / "openmoo2.ini", "[sound]\nmusic_volume = " + line + "\n" + line + " = 1\n" + line + "\n[" +
                                              line + "]\n[gameplay]\nsave_dir = " + line + "\n");
    test::log_to(root / "x.log");
    const app::LoadedConfig loaded = app::load_config(root / "openmoo2.ini");
    REQUIRE(loaded.warnings.size() >= 3);
    for (const std::string& w : loaded.warnings) {
        OPENMOO2_LOG_WARN("config", "{}", w);  // as the program does
    }
    check_log(root / "x.log");
}
