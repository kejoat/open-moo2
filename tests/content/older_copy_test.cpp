// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// An older copy of the game together with the official patch becomes version 1.31 (issue #584), and an import over an
// earlier one is finished completely or not at all. Everything is made up (older_copy_fixture.hpp); the built-in table
// is checked by its own hashes.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <iostream>
#include <memory>
#include <sstream>

#include "../held_file.hpp"
#include "older_copy_fixture.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/prepared.hpp"
#include "openmoo2/content/source.hpp"
#include "openmoo2/content/warnings.hpp"

namespace fs = std::filesystem;
namespace c = openmoo2::content;
namespace o = openmoo2::test::older;

namespace {

c::ImportOptions options_for(const fs::path& root, const fs::path& source, std::vector<fs::path> others = {}) {
    c::ImportOptions opt;
    opt.source = source;
    opt.text_sources = std::move(others);
    opt.data_dir = root / "data";
    opt.scratch_dir = root / "scratch";
    return opt;
}

bool has_note(const c::ImportResult& r, const std::string& key) {
    return std::ranges::any_of(r.note_messages, [&](const c::Message& m) { return m.key == key; });
}

// The note with that key as text ("" = none).
std::string note(const c::ImportResult& r, const std::string& key) {
    for (const c::Message& m : r.note_messages) {
        if (m.key == key) {
            return m.text;
        }
    }
    return {};
}

}  // namespace

TEST_CASE("older copy: with the official patch it is version 1.31, file by file", "[content][patch][older]") {
    const c::EditionTable table = o::table();
    struct Case {
        const char* name;
        o::Files game;
        std::vector<o::Files> patches;
        const char* edition;
    };
    const std::vector<Case> cases{
        {"11-en", o::cd_11(), {o::patch_en()}, "installed-1.31-en"},
        {"130-en", o::cd_130(), {o::patch_en()}, "cd-1.30-patched-en"},
        {"130-de", o::cd_130(), {o::patch_de()}, "cd-1.30-patched-de"},
        {"130-en-de", o::cd_130(), {o::patch_en(), o::patch_de()}, "cd-1.30-patched-en-de"},
        {"130-de-en", o::cd_130(), {o::patch_de(), o::patch_en()}, "cd-1.30-patched-en-de"},
    };
    for (const Case& k : cases) {
        INFO(k.name);
        const fs::path root = o::scratch(k.name);
        o::Files want = k.game;
        o::make_folder(root / "game", k.game);
        o::make_image(root / "game.iso", k.game);
        std::vector<fs::path> zips;
        std::vector<fs::path> folders;
        for (std::size_t i = 0; i < k.patches.size(); ++i) {
            want = o::laid_over(want, k.patches[i]);
            zips.push_back(root / ("patch" + std::to_string(i) + ".zip"));
            folders.push_back(root / ("patch" + std::to_string(i)));
            o::make_zip(zips.back(), k.patches[i]);
            o::make_folder(folders.back(), k.patches[i]);
        }
        const auto game_before = o::contents(root / "game");
        // What the patch makes of an installed game, imported on its own: the data has to be the same.
        o::make_folder(root / "patched", want);
        c::ImportOptions by_hand = options_for(root, root / "patched");
        by_hand.data_dir = root / "by-hand";
        const c::ImportResult reference = c::import_data(by_hand, table);
        CHECK(reference.detection.edition_id == k.edition);
        CHECK(reference.patched_from.empty());
        for (const fs::path& game : {root / "game", root / "game.iso"}) {
            for (const std::vector<fs::path>& patches : {zips, folders}) {
                for (const bool patch_first : {false, true}) {
                    INFO(c::to_utf8(game) << ", patch " << c::to_utf8(patches[0]) << ", patch first " << patch_first);
                    fs::remove_all(root / "data");
                    std::vector<fs::path> sources = patches;
                    sources.insert(patch_first ? sources.end() : sources.begin(), game);
                    const c::ImportResult r =
                        c::import_data(options_for(root, sources[0], {sources.begin() + 1, sources.end()}), table);
                    CHECK(o::archives(root / "data") == o::expected(want));
                    CHECK(o::archives(root / "data") == o::archives(root / "by-hand"));
                    CHECK(r.detection.edition_id == k.edition);
                    CHECK(r.detection.match == c::Match::exact);
                    CHECK_FALSE(r.detection.pre_131);
                    CHECK(r.source == game);
                    CHECK(r.english_texts == reference.english_texts);
                    CHECK(r.german_texts == reference.german_texts);
                    CHECK(r.patches.size() == k.patches.size());
                    CHECK_FALSE(r.patched_from.empty());
                    CHECK(has_note(r, "note-patched"));
                    CHECK_FALSE(has_note(r, "note-pre131"));
                    CHECK_FALSE(has_note(r, "note-pre131-eg"));
                    CHECK(std::ranges::find(r.patch_files, "RULES.LBX") != r.patch_files.end());
                    CHECK(std::ranges::find(r.patch_files, "ADDED.LBX") != r.patch_files.end());
                    const c::VerifyResult v = c::verify_data(root / "data");
                    CHECK(v.passed());
                    CHECK(v.manifest.edition_id == k.edition);
                    CHECK(v.manifest.patched_from.starts_with("cd-1."));
                    CHECK_FALSE(v.manifest.patch_source.empty());
                    CHECK(fs::is_empty(root / "scratch"));
                }
            }
        }
        CHECK(o::contents(root / "game") == game_before);  // the player's copy is only read
        // The box with French texts says that no patch has them.
        const c::ImportResult r = c::import_data(options_for(root, root / "game", zips), table);
        CHECK(has_note(r, "note-patched-other-texts") == k.game.contains("HFSTRNGS.LBX"));
    }
}

TEST_CASE("older copy: the English patch makes the English texts those of 1.31, the German one the German ones",
          "[content][patch][older]") {
    const c::EditionTable table = o::table();
    const fs::path root = o::scratch("texts");
    o::make_folder(root / "game", o::cd_130());
    o::make_zip(root / "en.zip", o::patch_en());
    o::make_zip(root / "de.zip", o::patch_de());
    const c::ImportResult en = c::import_data(options_for(root, root / "game", {root / "en.zip"}), table);
    CHECK(en.english_texts == "1.31");
    CHECK_FALSE(en.classic_texts_warning);
    CHECK(en.german_texts == "1.30");
    CHECK(has_note(en, "note-german-old"));
    CHECK(en.text_files_replaced == std::vector<std::string>{"HELP.LBX", "HESTRNGS.LBX"});
    CHECK(en.english_texts_source.find("en.zip") != std::string::npos);
    const c::ImportResult de = c::import_data(options_for(root, root / "game", {root / "de.zip"}), table);
    CHECK(de.english_texts == "1.30");
    CHECK(de.classic_texts_warning);
    CHECK(de.german_texts == "1.31");
    CHECK_FALSE(has_note(de, "note-german-old"));
    CHECK(has_note(de, "note-patched-english-old"));
    CHECK_FALSE(has_note(en, "note-patched-english-old"));
}

TEST_CASE("German 1.31 copy: its English texts are the 1.30 ones, the English patch gives the 1.31 ones",
          "[content][patch][older]") {
    // As the German store copy: official 1.31 German texts beside the older English string table and help (#628).
    const o::Files german = o::laid_over(o::cd_131(), {{"HESTRNGS.LBX", 3},
                                                       {"HELP.LBX", 3},
                                                       {"IFONTS.LBX", 9},
                                                       {"INSTALL.LBX", 9},
                                                       {"FILEDATA.LBX", 9},
                                                       {"HGSTRNGS.LBX", 9},
                                                       {"GER_HELP.LBX", 9}});
    c::EditionTable table = o::table();
    const std::uint32_t bit = std::uint32_t{1} << table.profiles.size();
    table.profiles.push_back({"digital-1.31-de", "Made-up German 1.31", "de", "1.30", false, ""});
    for (const auto& [name, variant] : german) {
        const std::string b = o::bytes(name, variant);
        const std::string sha = openmoo2::sha256_hex(b);
        const auto row =
            std::ranges::find_if(table.files, [&](const c::KnownFile& f) { return f.name == name && f.sha256 == sha; });
        if (row == table.files.end()) {
            table.files.push_back({name, b.size(), sha, bit});
        } else {
            row->mask |= bit;
        }
        if (name == "HESTRNGS.LBX" || name == "HELP.LBX") {
            CHECK_FALSE(c::is_german_131_text(table, name, sha));
            CHECK_FALSE(c::is_official_131_text(table, name, sha));
        }
        if (name == "HGSTRNGS.LBX" || name == "GER_HELP.LBX") {
            CHECK(c::is_german_131_text(table, name, sha));
        }
    }
    const fs::path root = o::scratch("german-131");
    o::make_folder(root / "game", german);
    const c::ImportResult alone = c::import_data(options_for(root, root / "game"), table);
    CHECK(alone.detection.edition_id == "digital-1.31-de");
    CHECK(alone.english_texts == "1.30");
    CHECK(alone.german_texts == "1.31");
    CHECK(alone.classic_texts_warning);
    // No word about it in a German game; it still comes when English is played.
    CHECK_FALSE(c::take_classic_texts_warning(root / "data", c::UiLanguage::de).has_value());
    CHECK(c::take_classic_texts_warning(root / "data", c::UiLanguage::en).has_value());
    fs::remove_all(root / "data");
    o::make_zip(root / "en.zip", o::patch_en());
    const c::ImportResult patched = c::import_data(options_for(root, root / "game", {root / "en.zip"}), table);
    CHECK(patched.english_texts == "1.31");
    CHECK_FALSE(patched.classic_texts_warning);
    CHECK(patched.german_texts == "1.31");
    CHECK(patched.text_files_replaced == std::vector<std::string>{"HELP.LBX", "HESTRNGS.LBX"});
}

TEST_CASE("older copy: a patch that does not fit, is changed or is unknown is named and not laid over",
          "[content][patch][older]") {
    const c::EditionTable table = o::table();
    const fs::path root = o::scratch("misfit");
    SECTION("the German patch over an English copy") {
        o::make_folder(root / "game", o::cd_11());
        o::make_zip(root / "de.zip", o::patch_de());
        const c::ImportResult r = c::import_data(options_for(root, root / "game", {root / "de.zip"}), table);
        CHECK(o::archives(root / "data") == o::expected(o::cd_11()));  // as without the patch, never a mixture
        CHECK(r.detection.edition_id == "cd-1.1");
        CHECK(r.patches.empty());
        CHECK(has_note(r, "note-patch-unfit"));
        CHECK(has_note(r, "note-unplayable"));
        // With the English one as well, that one is used and the German one is not, in either order.
        o::make_zip(root / "en.zip", o::patch_en());
        for (const std::vector<fs::path>& both :
             {std::vector<fs::path>{root / "de.zip", root / "en.zip"}, {root / "en.zip", root / "de.zip"}}) {
            fs::remove_all(root / "data");
            const c::ImportResult two = c::import_data(options_for(root, root / "game", both), table);
            CHECK(o::archives(root / "data") == o::expected(o::installed_en()));
            CHECK(two.detection.edition_id == "installed-1.31-en");
            CHECK(has_note(two, "note-patch-unfit"));
        }
    }
    SECTION("a patch with a changed and a missing file") {
        o::make_folder(root / "game", o::cd_130());
        o::Files changed = o::patch_en();
        changed["RULES.LBX"] = 77;
        o::make_zip(root / "changed.zip", changed);
        o::Files cut = o::patch_en();
        cut.erase("ADDED.LBX");
        o::make_folder(root / "cut", cut);
        for (const auto& [patch, wrong] : {std::pair{root / "changed.zip", std::string("RULES.LBX")},
                                           std::pair{root / "cut", std::string("ADDED.LBX")}}) {
            const c::ImportResult r = c::import_data(options_for(root, root / "game", {patch}), table);
            INFO(wrong);
            CHECK(r.patches.empty());
            CHECK(r.detection.edition_id == "cd-1.30");
            CHECK(note(r, "note-patch-changed").find(wrong) != std::string::npos);
            // Only its official texts are taken, as before #584, and the notes say that the copy is an older one.
            CHECK(o::archives(root / "data") ==
                  o::expected(o::laid_over(o::cd_130(), {{"HESTRNGS.LBX", 9}, {"HELP.LBX", 9}})));
            CHECK(r.text_files_replaced.size() == 2);
            CHECK(has_note(r, "note-pre131-eg"));
        }
    }
    SECTION("an archive that is no official patch") {
        o::make_folder(root / "game", o::cd_11());
        o::make_zip(root / "other.zip", {{"RULES.LBX", 50}, {"SOMETHING.LBX", 1}});
        const c::ImportResult r = c::import_data(options_for(root, root / "game", {root / "other.zip"}), table);
        CHECK(note(r, "note-patch-unknown").find("other.zip") != std::string::npos);
        CHECK(o::archives(root / "data") == o::expected(o::cd_11()));
    }
    SECTION("a whole 1.31 game beside the old copy is no patch: only its texts are taken") {
        o::make_folder(root / "game", o::cd_11());
        o::make_folder(root / "other", o::installed_en());
        const c::ImportResult r = c::import_data(options_for(root, root / "game", {root / "other"}), table);
        CHECK(r.patches.empty());
        CHECK(r.detection.edition_id == "cd-1.1");
        CHECK(o::archives(root / "data").at("RULES.LBX") == o::bytes("RULES.LBX", 1));
    }
    SECTION("a copy that is 1.31 itself: only the texts, as before") {
        o::make_folder(root / "game", o::cd_131());
        o::make_zip(root / "en.zip", o::patch_en());
        const c::ImportResult r = c::import_data(options_for(root, root / "game", {root / "en.zip"}), table);
        CHECK(r.patches.empty());
        CHECK(r.text_files_replaced == std::vector<std::string>{"HELP.LBX", "HESTRNGS.LBX"});
        CHECK(r.detection.edition_id == "cd-1.31");
    }
    SECTION("no patch: imports as it is, with the friendly sentence") {
        o::make_folder(root / "game", o::cd_11());
        const c::ImportResult r = c::import_data(options_for(root, root / "game"), table);
        CHECK(o::archives(root / "data") == o::expected(o::cd_11()));
        // Version 1.1 cannot be played without the patch, and the import says so (#1799).
        CHECK(note(r, "note-unplayable").find("cannot play it yet") != std::string::npos);
        CHECK(note(r, "note-unplayable").find("official patch 1.31") != std::string::npos);
        CHECK(note(r, "note-unplayable").find("http") == std::string::npos);
    }
}

TEST_CASE("older copy: the patch can be added later, without the copy", "[content][patch][older]") {
    const c::EditionTable table = o::table();
    const fs::path root = o::scratch("later");
    o::make_zip(root / "en.zip", o::patch_en());
    o::make_zip(root / "de.zip", o::patch_de());
    // Without an earlier import a patch alone stays refused.
    CHECK_THROWS_AS(c::import_data(options_for(root, root / "en.zip"), table), c::ImportError);
    o::make_folder(root / "game", o::cd_130());
    (void)c::import_data(options_for(root, root / "game"), table);
    const std::string source = c::read_manifest(root / "data").source;
    REQUIRE(c::earlier_import(root / "data", table).has_value());
    CHECK(c::earlier_import(root / "data", table)->kind == c::SourceKind::imported);
    fs::remove_all(root / "game");

    const c::ImportResult de = c::import_data(options_for(root, root / "de.zip"), table);
    CHECK(de.from_earlier_import);
    CHECK(de.detection.edition_id == "cd-1.30-patched-de");
    CHECK(c::earlier_import(root / "data", table).has_value());  // the English patch is still wanted
    const c::ImportResult en = c::import_data(options_for(root, root / "en.zip"), table);
    CHECK(en.detection.edition_id == "cd-1.30-patched-en-de");
    // One after the other gives what both at once give.
    CHECK(o::archives(root / "data") ==
          o::expected(o::laid_over(o::laid_over(o::cd_130(), o::patch_en()), o::patch_de())));
    const c::VerifyResult v = c::verify_data(root / "data");
    CHECK(v.passed());
    CHECK(v.manifest.source == source);
    CHECK(v.manifest.patched_from == "cd-1.30");
    CHECK(v.manifest.patch_source.find("en.zip") != std::string::npos);
    CHECK(v.manifest.patch_source.find("de.zip") != std::string::npos);
    CHECK_FALSE(fs::exists(root / "data" / c::kStagedFolder));
    CHECK_FALSE(fs::exists(root / "data" / c::kReplacedFolder));
    // Once more: nothing left to do.
    const c::ImportResult again = c::import_data(options_for(root, root / "en.zip"), table);
    CHECK(again.copied == 0);
    CHECK(again.detection.edition_id == "cd-1.30-patched-en-de");
}

TEST_CASE("import: over an earlier import everything or nothing", "[content][import][older]") {
    const c::EditionTable table = o::table();
    const fs::path root = o::scratch("whole");
    o::make_folder(root / "game", o::cd_130());
    o::make_zip(root / "en.zip", o::patch_en());
    (void)c::import_data(options_for(root, root / "game"), table);
    const auto before = o::contents(root / "data");
    const o::Files after = o::laid_over(o::cd_130(), o::patch_en());
    // The files of the old import with their contents, and that they still pass the check.
    const auto old_is_whole = [&] {
        auto now = o::contents(root / "data");
        std::erase_if(now, [](const auto& f) { return f.first.starts_with(std::string(c::kStagedFolder)); });
        CHECK(now == before);
        CHECK(c::verify_data(root / "data").passed());
        CHECK(c::data_state(root / "data") == c::DataState::usable);
    };
    c::ImportOptions opt = options_for(root, root / "game", {root / "en.zip"});

    SECTION("stopped at every file") {
        for (int stop_at = 0;; ++stop_at) {
            int left = stop_at;
            opt.progress = [&](std::string_view stage, std::size_t, std::size_t) {
                if (stage == "copy" && left-- == 0) {
                    throw c::ImportError("cancelled", "stopped");
                }
            };
            bool stopped = false;
            try {
                (void)c::import_data(opt, table);
            } catch (const c::ImportError&) {
                stopped = true;
            }
            if (!stopped) {
                CHECK(stop_at > 30);
                break;
            }
            old_is_whole();
        }
        CHECK(o::archives(root / "data") == o::expected(after));
        CHECK(c::verify_data(root / "data").passed());
    }
    SECTION("the disk is full") {
        std::uint64_t room = o::bytes("ADDED.LBX", 9).size() + 5;
        opt.simulated_free_bytes = &room;
        try {
            (void)c::import_data(opt, table);
            FAIL("expected an error");
        } catch (const c::ImportError& e) {
            CHECK(e.key() == "not-enough-space");
        }
        old_is_whole();
        opt.simulated_free_bytes = nullptr;
        const c::ImportResult r = c::import_data(opt, table);
        CHECK(r.copied == 3);  // the fourth was waiting already
        CHECK(o::archives(root / "data") == o::expected(after));
    }
    SECTION("a file cannot take its place: the old ones go back") {
        // A folder with something in it stands where the old HESTRNGS.LBX should go.
        o::write_file(root / "data" / c::kReplacedFolder / "HESTRNGS.LBX" / "x", "in the way");
        CHECK_THROWS_AS(c::import_data(opt, table), c::ImportError);
        fs::remove_all(root / "data" / c::kReplacedFolder);
        old_is_whole();
        CHECK_FALSE(c::finish_staged_import(root / "data"));  // nothing goes on by itself after a failure
        CHECK(c::import_data(opt, table).copied == 0);        // the checked files were waiting
        CHECK(o::archives(root / "data") == o::expected(after));
    }
    SECTION("the program was killed during the exchange: the next start ends it") {
        // As exchange_data leaves it: all new files staged with their manifest, one has its place already.
        c::ImportOptions other = options_for(root, root / "game", {root / "en.zip"});
        other.data_dir = root / "other";
        (void)c::import_data(other, table);
        const fs::path stage = root / "data" / c::kStagedFolder;
        for (const auto& [name, variant] : o::patch_en()) {
            o::write_file(stage / name, o::bytes(name, variant));
        }
        fs::copy_file(root / "other" / c::kManifestName, stage / c::kManifestName);
        fs::create_directories(root / "data" / c::kReplacedFolder);
        fs::rename(root / "data" / "HELP.LBX", root / "data" / c::kReplacedFolder / "HELP.LBX");
        fs::rename(stage / "HELP.LBX", root / "data" / "HELP.LBX");
        {  // while another program holds the list nothing is taken away (#1113)
            const openmoo2::test::HeldFile lock(stage / c::kManifestName);
            if (lock.holds()) {
                CHECK_FALSE(c::finish_staged_import(root / "data"));
                // An import does not go on over the half of an exchange either (#1529).
                const auto waiting = o::archives(root / "data");
                std::string why;
                try {
                    (void)c::import_data(opt, table);
                } catch (const c::ImportError& e) {
                    why = e.key();
                }
                CHECK(why == "manifest-held");
                CHECK(o::archives(root / "data") == waiting);
            }
        }
        {  // the same for the list of the data itself: nothing moves (#1529)
            const auto waiting = o::archives(root / "data");
            const openmoo2::test::HeldFile lock(root / "data" / c::kManifestName);
            if (lock.holds()) {
                CHECK_FALSE(c::finish_staged_import(root / "data"));
                CHECK(o::archives(root / "data") == waiting);
            }
        }
        if (!openmoo2::test::HeldFile(stage / c::kManifestName).holds()) {
            WARN("this user may read everything: the two exchanges held up by another program were not tried");
        }
        CHECK(fs::exists(stage / c::kManifestName));
        CHECK(c::finish_staged_import(root / "data"));
        CHECK(o::archives(root / "data") == o::expected(after));
        CHECK(c::verify_data(root / "data").passed());
        CHECK_FALSE(fs::exists(stage));
        CHECK_FALSE(c::finish_staged_import(root / "data"));
        // A list that cannot be read moves nothing.
        o::write_file(stage / c::kManifestName, "{ cut off");
        CHECK_FALSE(c::finish_staged_import(root / "data"));
        CHECK(o::archives(root / "data").size() == after.size());
    }
    SECTION("another program holds the list: the import says so and changes nothing (#1529)") {
        o::make_folder(root / "english", o::installed_en());
        for (const bool begins_later : {false, true}) {
            INFO("held from the exchange on: " << begins_later);
            for (const auto& given : {options_for(root, root / "english"), options_for(root, root / "en.zip")}) {
                c::ImportOptions held = given;
                std::unique_ptr<openmoo2::test::HeldFile> lock;
                bool holds = true;
                const auto hold = [&] {
                    lock = std::make_unique<openmoo2::test::HeldFile>(root / "data" / c::kManifestName);
                    holds = lock->holds();
                };
                if (begins_later) {
                    held.progress = [&](std::string_view stage, std::size_t, std::size_t) {
                        if (stage == "copy" && !lock) {
                            hold();
                        }
                    };
                } else {
                    hold();
                }
                std::string why;
                try {
                    (void)c::import_data(held, table);
                } catch (const c::ImportError& e) {
                    why = e.key();
                }
                lock.reset();
                if (!holds) {
                    SKIP("this user may read everything");
                }
                CHECK(why == "manifest-held");
                CHECK_FALSE(c::finish_staged_import(root / "data"));  // nothing goes on by itself
                old_is_whole();
            }
        }
        (void)c::import_data(opt, table);
        CHECK(o::archives(root / "data") == o::expected(after));
    }
    SECTION("files an ended import could not remove never come back (#1530)") {
        (void)c::import_data(opt, table);
        const fs::path old = root / "data" / c::kReplacedFolder;
        const auto leave = [&] { o::write_file(old / "HELP.LBX", o::bytes("HELP.LBX", 3)); };
        const auto data_now = [&] {
            auto now = o::archives(root / "data");
            std::erase_if(now, [](const auto& f) { return f.first.find('/') != std::string::npos; });
            return now;
        };
        // The next import fails: IFONTS.LBX cannot be put aside. HELP.LBX was right already.
        leave();
        o::write_file(old / "IFONTS.LBX" / "x", "in the way");
        o::make_folder(root / "english", o::installed_en());
        CHECK_THROWS_AS(c::import_data(options_for(root, root / "english"), table), c::ImportError);
        CHECK(data_now() == o::expected(after));
        CHECK(c::verify_data(root / "data").passed());
        // The next start tidies up.
        fs::remove_all(old);
        leave();
        CHECK_FALSE(c::finish_staged_import(root / "data"));
        CHECK_FALSE(fs::exists(old));
        // What may be the last copy stays.
        leave();
        o::write_file(root / "data" / "HELP.LBX", "damaged");
        CHECK_FALSE(c::finish_staged_import(root / "data"));
        CHECK(fs::exists(old / "HELP.LBX"));
    }
    SECTION("another edition: files it does not have go") {
        o::make_folder(root / "english", o::installed_en());
        const c::ImportResult r = c::import_data(options_for(root, root / "english"), table);
        CHECK(r.removed == 3);  // the two German files and the French one
        CHECK(o::archives(root / "data") == o::expected(o::installed_en()));
    }
}

TEST_CASE("import: what a stopped import of another copy left goes with the next one (#1302)",
          "[content][import][older]") {
    const c::EditionTable table = o::table();
    const fs::path root = o::scratch("leftovers");
    o::make_folder(root / "box", o::cd_130());
    o::make_folder(root / "english", o::installed_en());
    const c::Detection found = c::detect(root / "box", table);
    c::ImportOptions first = options_for(root, root / "box");
    first.detection = &found;
    first.on_file = [](std::string_view name) {
        if (name == "IFONTS.LBX") {  // the German texts are there by now
            throw c::ImportError("cancelled", "stopped");
        }
    };
    CHECK_THROWS_AS(c::import_data(first, table), c::ImportError);
    REQUIRE(fs::exists(root / "data" / "HGSTRNGS.LBX"));
    REQUIRE(c::data_state(root / "data", false) == c::DataState::unfinished);
    // Files that are not of the game stay: they are the player's own.
    o::write_file(root / "data" / "MINE.TXT", "mine");
    o::write_file(root / "data" / "MYOWN.LBX", "mine");
    o::write_file(root / "data" / "HFSTRNGS.LBX.part", "half a file");
    const c::ImportResult r = c::import_data(options_for(root, root / "english"), table);
    CHECK(r.removed == 3);  // two German files and a French one
    CHECK(fs::exists(root / "data" / "MINE.TXT"));
    CHECK(fs::exists(root / "data" / "MYOWN.LBX"));
    CHECK_FALSE(fs::exists(root / "data" / "HFSTRNGS.LBX.part"));
    fs::remove(root / "data" / "MYOWN.LBX");
    CHECK(o::archives(root / "data") == o::expected(o::installed_en()));
    CHECK(c::verify_data(root / "data").passed());
    CHECK(c::data_state(root / "data", false) == c::DataState::usable);
}

TEST_CASE("import: the message of a full disk names what is still to come (#1311)", "[content][import][older]") {
    const fs::path root = o::scratch("room");
    // Four files of 700 KB: each one alone is "1 MB", and so is what is free.
    c::EditionTable four;
    four.profiles = {{"fake-four", "Four files", "en"}};
    for (const char* name : {"A.LBX", "B.LBX", "C.LBX", "D.LBX"}) {
        const std::string b = o::bytes(name, 1) + std::string(std::size_t{700} * 1024, 'z');
        o::write_file(root / "game" / name, b);
        four.files.push_back({name, b.size(), openmoo2::sha256_hex(b), 1U});
    }
    std::uint64_t room = std::uint64_t{1700} * 1024;  // two of them and a half
    c::ImportOptions opt = options_for(root, root / "game");
    opt.simulated_free_bytes = &room;
    std::vector<std::string> values;
    try {
        (void)c::import_data(opt, four);
    } catch (const c::ImportError& e) {
        CHECK(e.key() == "not-enough-space");
        values = e.args();
    }
    REQUIRE(values.size() == 4);
    CHECK(values[0] == "C.LBX");
    CHECK(values[1] == "2");  // two files of 700 KB
    CHECK(values[2] == "0");  // 300 KB are free

    // Over an earlier import whose files have the same sizes and other contents: they all count.
    c::EditionTable both = four;
    both.profiles.push_back({"fake-other", "Four other files", "en"});
    for (const c::KnownFile& f : four.files) {
        std::string b = o::read_file(root / "game" / f.name);
        b.back() = 'q';
        o::write_file(root / "other" / f.name, b);
        both.files.push_back({f.name, b.size(), openmoo2::sha256_hex(b), 2U});
    }
    c::ImportOptions over = options_for(root, root / "other");
    fs::remove_all(root / "data");
    (void)c::import_data(over, both);
    over.source = root / "game";
    room = std::uint64_t{100} * 1024;
    over.simulated_free_bytes = &room;
    values.clear();
    try {
        (void)c::import_data(over, both);
    } catch (const c::ImportError& e) {
        values = e.args();
    }
    REQUIRE(values.size() == 4);
    CHECK(values[0] == "A.LBX");
    CHECK(values[1] == "3");  // four files of 700 KB
}

TEST_CASE("import: a folder that an older version has mixed is put right by the next import (#1302)",
          "[content][import][older]") {
    const c::EditionTable table = o::table();
    const fs::path root = o::scratch("mixed");
    o::make_folder(root / "english", o::installed_en());
    (void)c::import_data(options_for(root, root / "english"), table);
    // No list names these: a German text of the game and a file of the player.
    o::write_file(root / "data" / "HGSTRNGS.LBX", o::bytes("HGSTRNGS.LBX", 3));
    o::write_file(root / "data" / "MYOWN.LBX", "mine");
    const c::ImportResult r = c::import_data(options_for(root, root / "english"), table);
    CHECK(r.removed == 1);
    CHECK_FALSE(fs::exists(root / "data" / "HGSTRNGS.LBX"));
    CHECK(fs::exists(root / "data" / "MYOWN.LBX"));
    CHECK(c::verify_data(root / "data").passed());
    // One that cannot go (here a folder with something in it has its name): the import is good all the same and says
    // so.
    o::write_file(root / "data" / "HGSTRNGS.LBX" / "x", "in the way");
    const c::ImportResult stays = c::import_data(options_for(root, root / "english"), table);
    CHECK(has_note(stays, "note-leftover-stays"));
    CHECK(c::verify_data(root / "data").passed());
}

TEST_CASE("older copy: the built-in table knows what the official patches make of every older edition",
          "[content][patch][older]") {
    const c::EditionTable& table = c::builtin_edition_table();
    // The files of an edition as the table has them.
    const auto files_of = [&table](const std::string& id) {
        std::vector<c::SourceFile> out;
        for (std::size_t p = 0; p < table.profiles.size(); ++p) {
            for (const c::KnownFile& k : table.files) {
                if (table.profiles[p].id == id && ((k.mask >> p) & 1U) != 0) {
                    out.push_back({k.name, {}, k.size, k.sha256, true, {}, {}});
                }
            }
        }
        return out;
    };
    const auto lay = [](std::vector<c::SourceFile> base, const std::vector<c::SourceFile>& over) {
        for (const c::SourceFile& f : over) {
            std::erase_if(base, [&](const c::SourceFile& b) { return b.name == f.name; });
            base.push_back(f);
        }
        return base;
    };
    const auto en = files_of("patch-1.31-en");
    const auto de = files_of("patch-1.31-de");
    CHECK(en.size() == 27);
    CHECK(de.size() == 17);
    struct Case {
        const char* older;
        std::vector<std::vector<c::SourceFile>> patches;
        const char* edition;
        std::vector<std::string> wanted;  // afterwards
    };
    for (const Case& k :
         {Case{"cd-1.1", {en}, "cd-1.1-patched-en", {}}, Case{"installed-1.2-en", {en}, "installed-1.2-patched-en", {}},
          Case{"cd-1.30", {en}, "cd-1.30-patched-en", {"de"}}, Case{"cd-1.30", {de}, "cd-1.30-patched-de", {"en"}},
          Case{"cd-1.30", {de, en}, "cd-1.30-patched-en-de", {}}}) {
        INFO(k.edition);
        std::vector<c::SourceFile> files = files_of(k.older);
        const c::Detection old = c::identify({}, files, table);
        CHECK(old.edition_id == k.older);
        CHECK(old.pre_131);
        CHECK(c::older_origin(table, old));
        CHECK(c::wanted_patches(table, old) == (std::string(k.older) == "cd-1.30" ? std::vector<std::string>{"en", "de"}
                                                                                  : std::vector<std::string>{"en"}));
        for (const auto& patch : k.patches) {
            files = lay(files, patch);
        }
        const c::Detection now = c::identify({}, files, table);
        CHECK(now.edition_id == k.edition);
        CHECK(now.match == c::Match::exact);
        CHECK_FALSE(now.pre_131);
        CHECK(c::older_origin(table, now));
        CHECK(c::wanted_patches(table, now) == k.wanted);
        CHECK(c::check_patches(table, now).empty());  // a whole game is no patch
    }
    // Patches are recognised one by one and when both are unpacked into one folder.
    CHECK(c::check_patches(table, c::identify({}, en, table)).size() == 1);
    CHECK(c::check_patches(table, c::identify({}, de, table)).front().language == "de");
    const auto both = c::check_patches(table, c::identify({}, lay(en, de), table));
    CHECK(both.size() == 2);
    CHECK(std::ranges::all_of(both, [](const c::PatchCheck& p) { return p.complete(); }));
    // Editions that are 1.31 of themselves want none.
    for (const char* id : {"cd-1.31", "installed-1.31-en", "digital-1.40b-en", "digital-1.31-de"}) {
        const c::Detection d = c::identify({}, files_of(id), table);
        INFO(id);
        CHECK(d.edition_id == id);
        CHECK(d.match == c::Match::exact);
        CHECK(c::wanted_patches(table, d).empty());
    }
}

// Real copies and patches of the player (never on a build machine): MOO2_PATCH_CASES holds "game|patch[+patch]|edition"
// entries separated by ';', MOO2_IMPORT_WORK an optional folder for the copies. Each result is compared with the game's
// files with the patch's files laid over them by plain copying.
TEST_CASE("older copy: real copies with the real patch (data-gated)", "[content][patch][older][realdata]") {
    const std::string list = c::environment_variable("MOO2_PATCH_CASES");
    if (list.empty()) {
        SKIP("MOO2_PATCH_CASES is not set");
    }
    const auto split = [](const std::string& text, char by) {
        std::vector<std::string> out;
        std::stringstream ss(text);
        for (std::string part; std::getline(ss, part, by);) {
            out.push_back(part);
        }
        return out;
    };
    const std::string work_env = c::environment_variable("MOO2_IMPORT_WORK");
    const fs::path root =
        openmoo2::test::unique_root("moo2-older-real", work_env.empty() ? fs::path{} : c::from_utf8(work_env));
    const c::EditionTable& table = c::builtin_edition_table();
    for (const std::string& entry : split(list, ';')) {
        INFO(entry);
        const std::vector<std::string> parts = split(entry, '|');
        REQUIRE(parts.size() == 3);
        fs::remove_all(root);
        fs::create_directories(root / "scratch");
        std::vector<fs::path> patches;
        for (const std::string& p : split(parts[1], '+')) {
            patches.push_back(c::from_utf8(p));
        }
        const fs::path game = c::from_utf8(parts[0]);
        // By hand: name -> hash, the patch's files last.
        std::map<std::string, std::string> by_hand;
        std::vector<fs::path> layers{game};
        layers.insert(layers.end(), patches.begin(), patches.end());
        for (const fs::path& layer : layers) {
            c::PrepareOptions po;
            po.scratch_dir = root / "scratch";
            const c::PreparedSource unpacked = c::prepare_source(layer, po);
            for (const auto& e : fs::directory_iterator(unpacked.root)) {
                const std::string name = c::to_upper_ascii(c::to_utf8(e.path().filename()));
                if (e.is_regular_file() && name.ends_with(".LBX")) {
                    by_hand[name] = c::hash_file(e.path());
                }
            }
        }
        for (const bool patch_first : {false, true}) {
            fs::remove_all(root / "data");
            std::vector<fs::path> sources = patches;
            sources.insert(patch_first ? sources.end() : sources.begin(), game);
            const c::ImportResult r =
                c::import_data(options_for(root, sources[0], {sources.begin() + 1, sources.end()}), table);
            std::cout << "[older] " << entry << " -> " << r.detection.edition_id << " ("
                      << c::to_string(r.detection.match) << "), " << r.patch_files.size() << " files from the patch, "
                      << "English " << r.english_texts << ", German '" << r.german_texts << "'\n";
            CHECK(r.detection.edition_id == parts[2]);
            CHECK_FALSE(r.detection.pre_131);
            std::map<std::string, std::string> got;
            for (const auto& e : fs::directory_iterator(root / "data")) {
                const std::string name = c::to_utf8(e.path().filename());
                if (name.ends_with(".LBX")) {
                    got[name] = c::hash_file(e.path());
                }
            }
            CHECK(got.size() == by_hand.size());
            CHECK(got == by_hand);
        }
    }
    fs::remove_all(root);
}
