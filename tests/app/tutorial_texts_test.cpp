// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The words of the tutorial against its buttons (#1704): a sentence that tells the player to press a button names the
// one the step marks, in both languages. No game data.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/ui/page_buttons.hpp"
#include "openmoo2/ui/tutorial_layer.hpp"

using namespace openmoo2;
using Button = campaign::GuideButton;

namespace {

// What stands on a button, or what the sentence calls it when it is a picture or a line.
struct ButtonWord {
    std::string_view screen{};
    Button button = Button::none;
    std::string_view english{}, german{};
};

// The painted buttons: the German data shows the same English words (looked at in the running program with the data of
// both languages, 2026-12-24 and 2026-12-27; the page of the options again on 2026-12-31, at 640x480 and 1280x540).
constexpr std::array<ButtonWord, 24> kPainted{{
    {"new-game-options", Button::accept, "ACCEPT", "ACCEPT"},
    {"ruler-name", Button::accept, "ACCEPT", "ACCEPT"},
    {"home-star-prompt", Button::accept, "ACCEPT", "ACCEPT"},
    {"landing", Button::accept, "ACCEPT", "ACCEPT"},
    {"star-system-popup", Button::back, "CLOSE", "CLOSE"},
    {"arrival-report", Button::back, "CLOSE", "CLOSE"},
    {"planet-choice", Button::back, "CLOSE", "CLOSE"},
    {"colony", Button::back, "RETURN", "RETURN"},
    {"colony", Button::change, "CHANGE", "CHANGE"},
    {"build", Button::accept, "OK", "OK"},
    {"confirm-box", Button::yes, "YES", "YES"},
    {"galaxy-map", Button::research, "microscope", "Mikroskop"},
    {"galaxy-map", Button::colonies, "COLONIES", "COLONIES"},
    {"galaxy-map", Button::planets, "PLANETS", "PLANETS"},
    {"galaxy-map", Button::races, "RACES", "RACES"},
    {"galaxy-map", Button::turn, "TURN", "TURN"},
    {"planets-list", Button::send_colony, "SEND COLONY SHIP", "SEND COLONY SHIP"},
    {"races", Button::audience, "AUDIENCE", "AUDIENCE"},
    {"races", Button::declare_war, "DECLARE WAR", "DECLARE WAR"},
    {"audience", Button::leave, "goodbye", "Verabschiede"},
    {"tactical", Button::done, "DONE", "DONE"},
    {"colony-popup", Button::invade, "INVADE", "INVADE"},
    {"colony-popup", Button::bombard, "BOMBARD", "BOMBARD"},
    {"colony-popup", Button::back, "CANCEL", "CANCEL"},
}};

// Capitals, as the metal buttons write their words.
std::string capitals(std::string_view word) {
    std::string out{word};
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (out[i] >= 'a' && out[i] <= 'z') {
            out[i] = static_cast<char>(out[i] - 'a' + 'A');
        } else if (out[i] == '\xC3' && i + 1 < out.size() && static_cast<unsigned char>(out[i + 1]) >= 0xA0U) {
            ++i;  // the second byte of an umlaut
            out[i] = static_cast<char>(static_cast<unsigned char>(out[i]) - 0x20U);
        }
    }
    return out;
}

// The word of a button on a screen; empty = the table does not know it.
std::string word_of(std::string_view screen, Button button, Language language) {
    if (screen == "rules" && button == Button::accept) {  // the program draws it (RulesScreen::draw)
        return capitals(ui::page_button_word(ui::PageButton::accept).in(language));
    }
    const auto row =
        std::ranges::find_if(kPainted, [&](const ButtonWord& w) { return w.screen == screen && w.button == button; });
    if (row == kPainted.end()) {
        return {};
    }
    return std::string{language == Language::german ? row->german : row->english};
}

// The words of a text that stand in capitals, those beside each other as one: they name buttons.
std::vector<std::string> names_in(std::string_view text) {
    std::vector<std::string> out;
    std::string words, word;
    bool capital = true;
    const auto end_word = [&] {
        if (word.size() > 1 && capital) {
            words += (words.empty() ? "" : " ") + word;
        } else if (!word.empty() && !words.empty()) {
            out.push_back(std::exchange(words, {}));
        }
        word.clear();
        capital = true;
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        const bool small = c >= 'a' && c <= 'z', large = c >= 'A' && c <= 'Z';
        if (small || large) {
            word += text[i];
            capital = capital && large;
        } else if (c == 0xC3U && i + 1 < text.size()) {  // an umlaut
            word += text.substr(i, 2);
            capital = capital && static_cast<unsigned char>(text[++i]) < 0xA0U;
        } else {
            end_word();
            if (c != ' ' && !words.empty()) {
                out.push_back(std::exchange(words, {}));
            }
        }
    }
    end_word();
    if (!words.empty()) {
        out.push_back(words);
    }
    return out;
}

}  // namespace

TEST_CASE("tutorial: a word in capitals stands on a button of its screen, in both languages (#2682)",
          "[campaign][tutorial]") {
    CHECK(names_in("Press SEND COLONY SHIP, then \xC3\x9C"
                   "BERNEHMEN. A x.") == std::vector<std::string>{"SEND COLONY SHIP",
                                                                  "\xC3\x9C"
                                                                  "BERNEHMEN"});
    auto files = campaign::read_folder(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "campaigns" / "tutorial");
    REQUIRE(files.has_value());
    const auto package = campaign::open_package(std::move(*files));
    REQUIRE(package.has_value());
    const campaign::Texts& texts = (*package)->texts;
    int looked_at = 0;
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        const std::string_view code = german ? "de" : "en";
        // The buttons of the guide's own box.
        std::set<std::string, std::less<>> always{german ? "WEITER" : "NEXT"};
        for (const std::string& label : ui::tutorial_button_labels(german)) {
            always.insert(capitals(label));
        }
        // A text and its second one for the light name only buttons of the screens they are shown on.
        const auto look = [&](std::string_view key, const std::set<std::string, std::less<>>& words) {
            for (const std::string& text : {std::string{key}, std::string{texts.with_light(key, code)}}) {
                const std::string said = texts.find(text, code);
                for (const std::string& name : names_in(said)) {
                    INFO(code << ", text " << text << ": \"" << said << "\" names \"" << name << "\"");
                    CHECK((words.contains(name) || always.contains(name)));
                    ++looked_at;
                }
            }
        };
        const auto add_words = [&](std::string_view screen, std::set<std::string, std::less<>>& words) {
            for (const ButtonWord& w : kPainted) {
                if (w.screen == screen) {
                    words.emplace(german ? w.german : w.english);
                }
            }
            words.insert(word_of(screen, Button::accept, language));
        };
        for (const campaign::Station& station : (*package)->campaign.stations) {
            for (const campaign::GuideStep& step : station.map.guide.steps) {
                std::set<std::string, std::less<>> of_step;
                for (const campaign::GuidePlace& place : step.way) {
                    std::set<std::string, std::less<>> here;
                    add_words(place.screen, here);
                    if (place.text.empty()) {
                        of_step.merge(here);
                    } else {
                        look(place.text, here);
                    }
                }
                for (const std::string& page : step.pages) {
                    look(page, of_step);
                }
            }
        }
    }
    CHECK(looked_at > 60);
}

TEST_CASE("tutorial: every sentence names the button its step marks, in both languages (#1704)",
          "[campaign][tutorial]") {
    auto files = campaign::read_folder(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "campaigns" / "tutorial");
    REQUIRE(files.has_value());
    const auto package = campaign::open_package(std::move(*files));
    REQUIRE(package.has_value());
    // While the bombs fall the same places carry other words: the sentence only says "choose once more".
    const std::set<std::string, std::less<>> without_name{"note.again"};
    int looked_at = 0;
    for (const campaign::Station& station : (*package)->campaign.stations) {
        for (const campaign::GuideStep& step : station.map.guide.steps) {
            for (const campaign::GuidePlace& place : step.way) {
                if (place.buttons.empty() || without_name.contains(place.text)) {
                    continue;
                }
                // The map between YES and the landing, for a moment only: another sentence would flash there.
                if (step.id == "found" && place.screen == "galaxy-map") {
                    continue;
                }
                for (const Language language : {Language::english, Language::german}) {
                    const std::string_view code = language == Language::german ? "de" : "en";
                    std::string said;  // the sentence of this place, else the pages of the step
                    if (place.text.empty()) {
                        for (const std::string& page : step.pages) {
                            said += (*package)->texts.find(page, code) + "\n";
                        }
                    } else {
                        said = (*package)->texts.find(place.text, code);
                    }
                    for (const Button button : place.buttons) {
                        const std::string word = word_of(place.screen, button, language);
                        INFO("step " << step.id << ", screen " << place.screen << ", button number "
                                     << static_cast<int>(button) << ", " << code << ": \"" << said
                                     << "\" should name \"" << word << "\"");
                        CHECK_FALSE(word.empty());
                        CHECK(said.find(word) != std::string::npos);
                        ++looked_at;
                    }
                }
            }
        }
    }
    CHECK(looked_at > 50);
}

TEST_CASE("tutorial: a sentence that names the white corners has a second one for the light, in both languages (#2501)",
          "[campaign][tutorial]") {
    auto files = campaign::read_folder(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "campaigns" / "tutorial");
    REQUIRE(files.has_value());
    const auto package = campaign::open_package(std::move(*files));
    REQUIRE(package.has_value());
    const campaign::Texts& texts = (*package)->texts;
    for (const auto& [code, corner] : {std::pair{"en", "corner"}, std::pair{"de", "Ecke"}}) {
        int named = 0;
        for (const std::string_view key : texts.keys(code)) {
            const std::string light = texts.with_light(key, code);
            INFO(code << ", text " << key << ", with light " << light);
            CHECK(texts.find(light, code).find(corner) == std::string::npos);
            if (texts.find(key, code).find(corner) != std::string::npos) {
                CHECK(light != key);
                const std::string word = word_of("new-game-options", Button::accept,
                                                 std::string_view{code} == "de" ? Language::german : Language::english);
                CHECK(texts.find(light, code).find(word) != std::string::npos);
                ++named;
            }
        }
        CHECK(named == 1);
    }
}

// The player can move "List of keys" to another key or switch its comfort off, and these texts are shown as written.
TEST_CASE("tutorial: no text names a function key, in both languages (#2200)", "[campaign][tutorial]") {
    auto files = campaign::read_folder(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "campaigns" / "tutorial");
    REQUIRE(files.has_value());
    const auto package = campaign::open_package(std::move(*files));
    REQUIRE(package.has_value());
    int looked_at = 0;
    for (const std::string_view code : {"en", "de"}) {
        for (const std::string_view key : (*package)->texts.keys(code)) {
            const std::string said = (*package)->texts.find(key, code);
            INFO(code << ", text " << key << ": \"" << said << "\"");
            for (std::size_t at = said.find('F'); at != std::string::npos; at = said.find('F', at + 1)) {
                CHECK_FALSE((at + 1 < said.size() && said[at + 1] >= '0' && said[at + 1] <= '9'));
            }
            ++looked_at;
        }
    }
    CHECK(looked_at > 100);
}
