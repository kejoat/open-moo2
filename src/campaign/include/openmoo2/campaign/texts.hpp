// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The words of a campaign (docs/design/campaign.md section 11): flat lists of key and text per language, placeholders
// filled with names of the player's own data, and the sentences the game writes itself for goals without a text.
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/campaign/campaign.hpp"

namespace openmoo2::campaign {

inline constexpr std::size_t kMaxTextLength = 4000;  // characters of one text
inline constexpr std::size_t kMaxTexts = 5000;       // texts of one language

inline constexpr std::string_view kLightText = ".light";  // the end of such a key

class Texts {
public:
    // Adds the file of a language ("en"). The mistakes are appended; a file with one adds nothing.
    void read(std::string_view language, std::string_view json, std::string_view file, std::vector<Problem>& problems);
    void set(std::string_view language, std::string_view key, std::string text);
    // The text in the language, else in the default language, else the key itself.
    [[nodiscard]] std::string find(std::string_view key, std::string_view language) const;
    [[nodiscard]] bool has(std::string_view key, std::string_view language) const;
    // Whether a file of this language could be read.
    [[nodiscard]] bool has_language(std::string_view language) const;
    // The names of all texts of a language, for the time in which none is added.
    [[nodiscard]] std::vector<std::string_view> keys(std::string_view language) const;
    // The line of the text in its file, 0 = not from a file.
    [[nodiscard]] std::uint32_t line(std::string_view key, std::string_view language) const;
    // The key of the second text a page of a guide may have, for a player who has the places marked with light (#2501):
    // `key` with kLightText. Without one in the language the text would come from, `key` itself.
    [[nodiscard]] std::string with_light(std::string_view key, std::string_view language) const;
    void set_default_language(std::string_view language) { default_ = language; }

private:
    using List = std::map<std::string, std::string, std::less<>>;
    std::map<std::string, List, std::less<>> languages_{};
    std::map<std::string, std::map<std::string, std::uint32_t, std::less<>>, std::less<>> lines_{};
    std::string default_ = "en";
};

// Every text the campaign uses must exist in its default language; one missing in another language is a warning.
// `script` = the texts that only the script shows: they get the same checks, but never more than a warning, and they
// stand on no map.
void check_texts(const Campaign& campaign, const Texts& texts, std::vector<Problem>& problems,
                 FilesFrom from = FilesFrom::author, const std::vector<TextUse>& script = {});

// Why a text cannot be the name of a star; empty = it can. The name of a place is written into the star when the map
// starts (#807), whose record holds 14 characters of the game's fonts: letters, digits and signs of ASCII without those
// under which the German fonts keep their umlauts, and the umlauts themselves. Whether it is too wide only the fonts
// know (app/campaign_game).
inline constexpr std::size_t kStarNameLetters = 14;
// `strict` = also the signs that show letters in French, Spanish and Italian only (`& < = >` and the backtick, #1592).
[[nodiscard]] std::string star_name_fault(std::string_view name, bool strict = true);
// Letters of a ruler's name that fit the game's boxes; the rest is cut (as of a design's name after
// sim::kDesignNameMax), which check_texts() tells.
inline constexpr std::size_t kRulerLetters = 14;
// About the letters of a campaign's description that the list of campaigns shows at once; the player opens a box for
// a longer one, which check_texts() tells (#1843).
inline constexpr std::size_t kSummaryLetters = 380;
// Signs of the title of a campaign or of a map, on one line, that the heading of a box holds, about (#2001).
inline constexpr std::size_t kTitleSigns = 60;

// Names of the player's own data and of the running map, UTF-8. A function that is not set, or gives an empty text,
// makes the number (or id) appear instead.
struct NameSource {
    std::function<std::string(int)> race{}, leader{}, technology{}, building{}, star{}, hull{};
    std::function<std::string(int)> race_dative{};  // {race_dat:N}; not set = as `race`
    std::function<std::string(int)> empire{};       // by number in the game
    std::function<std::string(int)> place_star{};   // the name of star n of the running map
    std::string ruler{};
    std::string player_race{};
};
// What the words are about; `map` and `mission_state` may be null (outside a map).
struct TextContext {
    const Campaign* campaign = nullptr;
    const Map* map = nullptr;
    const std::vector<std::int64_t>* variables = nullptr;
    const NameSource* names = nullptr;
    std::string language = "en";  // "en" or "de" for the game's own sentences, any for the author's texts
    Level level = Level::normal;
    // The way the game's data write a date and money: the map's separator and unit (#873).
    char date_separator = '.';
    std::string money_unit = "BC";
    std::int64_t now = -1;  // {date}: the stardate x 10 as it is shown, -1 = there is no map
};
// Replaces {race:5}, {place:gate} ... ; what is not known stays as it is.
[[nodiscard]] std::string fill_placeholders(std::string_view text, const TextContext& context);
// The author's text of a key with its placeholders filled.
[[nodiscard]] std::string say(const Texts& texts, std::string_view key, const TextContext& context);
// The placeholders of a text that the program does not know (for the checks).
[[nodiscard]] std::vector<std::string> unknown_placeholders(std::string_view text);

// The name of a place: what its star is called now (the author's name since the map started, or the player's own), and
// the author's while no map runs.
[[nodiscard]] std::string place_name(const Texts& texts, std::string_view id, const TextContext& context);
// A condition as a sentence without a full stop ("Hold 3 star systems").
[[nodiscard]] std::string condition_sentence(const Texts& texts, const Condition& condition,
                                             const TextContext& context);
// A goal: the author's text or the sentence of its condition, with "for 5 turns" and "by stardate 3510.0".
[[nodiscard]] std::string goal_sentence(const Texts& texts, const Goal& goal, const TextContext& context);
[[nodiscard]] std::string failure_sentence(const Texts& texts, const Failure& failure, const TextContext& context);
// "3510.0" for the end of turn `turn` of a map that begins with the date `start`, with the separator of the map.
[[nodiscard]] std::string stardate_text(std::int64_t turn, char separator, std::int64_t start = kUsualDate);

}  // namespace openmoo2::campaign
