// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Save + sidecar together (#124) and `openmoo2-tool save sidecar`. Synthetic saves only.
#include "openmoo2/save/save_with_sidecar.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "../test_tmp.hpp"
#include "openmoo2/cli/tool.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;
namespace fs = std::filesystem;

namespace {

// A synthetic original save.
SaveFile original_save() {
    Bytes b = test::synthetic_save_bytes(5);
    auto parsed = parse_save(b, "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = kFormatVersion;
    parsed->header.colony_slot_high_water = 10;
    return std::move(*parsed);
}

// A sidecar with made-up Modern settings.
Sidecar modern_settings() {
    Sidecar sc;
    sc.remake_version = "0.1.0";
    sc.mode = SidecarMode::modern;
    sc.overlays = {"opt-one"};
    sc.options = {"fix.economy.one"};
    sc.rules_hash = std::string(64, 'c');
    return sc;
}

// Writes a text file.
void write_text(const fs::path& path, std::string_view text) {
    std::ofstream(path, std::ios::binary) << text;
}

// Exit code and output of one call of openmoo2-tool, run in this process.
struct Run {
    int code;
    std::string out;
};
Run run(std::initializer_list<std::string_view> args) {
    const std::vector<std::string_view> v(args);
    std::ostringstream out;
    std::ostringstream err;
    const int code = cli::Tool{}.run(v, out, err);
    return {code, out.str() + err.str()};
}

}  // namespace

TEST_CASE("save+sidecar: written together, loaded back as Modern", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-wiring");
    fs::create_directories(dir);
    const SaveFile s = original_save();
    REQUIRE(write_save_with_sidecar(dir / "SAVE1.GAM", s, modern_settings()).empty());
    CHECK(fs::exists(dir / "SAVE1.GAM.openmoo2"));
    const auto loaded = load_save_with_sidecar(dir / "SAVE1.GAM");
    REQUIRE(loaded.has_value());
    CHECK(loaded->match == SidecarMatch::ok);
    CHECK(loaded->warnings.empty());
    CHECK(loaded->mode() == SidecarMode::modern);
    REQUIRE(loaded->sidecar.has_value());
    CHECK(loaded->sidecar->options == std::vector<std::string>{"fix.economy.one"});
    CHECK(loaded->sidecar->overlays == std::vector<std::string>{"opt-one"});
}

TEST_CASE("save+sidecar: a Classic game keeps its fixes as they are, a Remake game says what it has off (#1030)",
          "[save][sidecar][rules]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-options");
    fs::create_directories(dir);
    const std::vector<std::string> one{"fix.ui.queue_moves"};
    for (const SidecarMode mode : {SidecarMode::classic, SidecarMode::modern}) {
        const bool classic = mode == SidecarMode::classic;
        INFO("classic " << classic);
        Sidecar sc = modern_settings();
        sc.mode = mode;
        sc.overlays.clear();
        sc.options = one;
        REQUIRE(write_save_with_sidecar(dir / "SAVE1.GAM", original_save(), sc).empty());
        const auto file = read_sidecar_file(dir / "SAVE1.GAM.openmoo2");
        REQUIRE(file.has_value());
        REQUIRE(file->has_value());
        CHECK(((*file)->options == one) == classic);
        const auto loaded = load_save_with_sidecar(dir / "SAVE1.GAM");
        REQUIRE(loaded.has_value());
        REQUIRE(loaded->sidecar.has_value());
        CHECK(loaded->sidecar->options == one);
        // The file of an older program has the enabled ids only.
        sc.save_sha256 = (*file)->save_sha256;
        REQUIRE_FALSE(write_sidecar_file(dir / "SAVE1.GAM.openmoo2", sc).has_value());
        const auto old = load_save_with_sidecar(dir / "SAVE1.GAM");
        REQUIRE(old.has_value());
        REQUIRE(old->sidecar.has_value());
        CHECK((old->sidecar->options == one) == classic);
        CHECK(std::ranges::count(old->sidecar->options, std::string{"fix.ui.fleet_scroll_bar"}) == (classic ? 0 : 1));
    }
}

TEST_CASE("save+sidecar: no sidecar means Classic, without a warning", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-none");
    fs::create_directories(dir);
    REQUIRE(write_original_save_file(dir / "SAVE1.GAM", original_save()).has_value());
    const auto loaded = load_save_with_sidecar(dir / "SAVE1.GAM");
    REQUIRE(loaded.has_value());
    CHECK(loaded->match == SidecarMatch::none);
    CHECK(loaded->mode() == SidecarMode::classic);
    CHECK(loaded->warnings.empty());
}

TEST_CASE("save+sidecar: a stale sidecar is ignored with a warning", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-stale");
    fs::create_directories(dir);
    SaveFile s = original_save();
    REQUIRE(write_save_with_sidecar(dir / "SAVE1.GAM", s, modern_settings()).empty());
    s.header.description = "changed";  // the original saved over it
    REQUIRE(write_original_save_file(dir / "SAVE1.GAM", s).has_value());
    const auto loaded = load_save_with_sidecar(dir / "SAVE1.GAM");
    REQUIRE(loaded.has_value());
    CHECK(loaded->match == SidecarMatch::stale);
    CHECK(loaded->mode() == SidecarMode::classic);
    CHECK_FALSE(loaded->sidecar.has_value());
    REQUIRE(loaded->warnings.size() == 1);
    CHECK(loaded->warnings[0].find("SAVE1.GAM.openmoo2") != std::string::npos);
    CHECK(loaded->warnings[0].find("Classic") != std::string::npos);
}

TEST_CASE("save+sidecar: a broken sidecar never loses the save", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-broken");
    fs::create_directories(dir);
    REQUIRE(write_original_save_file(dir / "SAVE1.GAM", original_save()).has_value());
    write_text(dir / "SAVE1.GAM.openmoo2", "not a sidecar\n");
    const auto loaded = load_save_with_sidecar(dir / "SAVE1.GAM");
    REQUIRE(loaded.has_value());
    CHECK(loaded->mode() == SidecarMode::classic);
    REQUIRE(loaded->warnings.size() == 1);
    CHECK(loaded->warnings[0].find("SAVE1.GAM.openmoo2") != std::string::npos);
}

TEST_CASE("save+sidecar: a newer sidecar is trusted but warns", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-newer");
    fs::create_directories(dir);
    const SaveFile s = original_save();
    REQUIRE(write_save_with_sidecar(dir / "SAVE1.GAM", s, modern_settings()).empty());
    auto sc = read_sidecar_file(dir / "SAVE1.GAM.openmoo2");
    REQUIRE(sc.has_value());
    REQUIRE(sc->has_value());
    std::string text = serialize_sidecar(**sc).value();
    text.replace(text.find("openmoo2-sidecar 4"), 18, "openmoo2-sidecar 5");
    text += "future-key 7\n";
    write_text(dir / "SAVE1.GAM.openmoo2", text);
    const auto loaded = load_save_with_sidecar(dir / "SAVE1.GAM");
    REQUIRE(loaded.has_value());
    CHECK(loaded->mode() == SidecarMode::modern);
    REQUIRE(loaded->warnings.size() == 1);
    CHECK(loaded->warnings[0].find("newer") != std::string::npos);
}

TEST_CASE("save+sidecar: errors name the file; a save the original cannot load writes nothing", "[save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-errors");
    fs::create_directories(dir);
    const auto missing = load_save_with_sidecar(dir / "none.GAM");
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().message.find("none.GAM") != std::string::npos);
    SaveFile s = original_save();
    s.header.header_u32_0 = 1;
    const std::string err = write_save_with_sidecar(dir / "SAVE2.GAM", s, modern_settings());
    CHECK(err.find("0xE0") != std::string::npos);
    CHECK_FALSE(fs::exists(dir / "SAVE2.GAM"));
    CHECK_FALSE(fs::exists(dir / "SAVE2.GAM.openmoo2"));
}

TEST_CASE("tool save sidecar: none, ok, stale, broken", "[cli][save][sidecar]") {
    const fs::path dir = test::unique_root("openmoo2-sidecar-tool");
    fs::create_directories(dir);
    const std::string path = (dir / "SAVE1.GAM").generic_string();
    SaveFile s = original_save();
    REQUIRE(write_original_save_file(dir / "SAVE1.GAM", s).has_value());

    const Run none = run({"--json", "save", "sidecar", path});
    CHECK(none.code == 0);
    CHECK(none.out.find("\"present\": false") != std::string::npos);
    CHECK(none.out.find("\"mode\": \"classic\"") != std::string::npos);

    REQUIRE(write_save_with_sidecar(dir / "SAVE1.GAM", s, modern_settings()).empty());
    const Run ok = run({"--json", "save", "sidecar", path});
    CHECK(ok.code == 0);
    CHECK(ok.out.find("\"status\": \"ok\"") != std::string::npos);
    CHECK(ok.out.find("\"mode\": \"modern\"") != std::string::npos);
    // Behind it the switches that are off although the Remake always did so (#1030).
    CHECK(ok.out.find("\"options\": [\"fix.economy.one\", \"-fix.") != std::string::npos);
    CHECK(ok.out.find("\"overlays\": [\"opt-one\"]") != std::string::npos);
    CHECK(run({"save", "sidecar", path}).out.find("status: ok") != std::string::npos);

    s.header.description = "changed";
    REQUIRE(write_original_save_file(dir / "SAVE1.GAM", s).has_value());
    const Run stale = run({"save", "sidecar", path});
    CHECK(stale.code == 0);
    CHECK(stale.out.find("status: stale") != std::string::npos);
    CHECK(stale.out.find("loads it as Classic") != std::string::npos);

    write_text(dir / "SAVE1.GAM.openmoo2", "junk\n");
    const Run broken = run({"--json", "save", "sidecar", path});
    CHECK(broken.code == 1);
    CHECK(broken.out.find("sidecar-bad-header") != std::string::npos);

    CHECK(run({"save", "sidecar"}).code == 2);
    CHECK(run({"save", "sidecar", path, "--bogus"}).code == 2);
    CHECK(run({"save", "sidecar", (dir / "missing.GAM").generic_string()}).code == 1);
    CHECK(run({"save", "sidecar", "--help"}).out.find("Examples:") != std::string::npos);
}
