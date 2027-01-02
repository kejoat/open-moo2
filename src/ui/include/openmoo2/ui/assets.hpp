// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Pictures and palettes of the imported data for the screens, decoded once and kept (docs/design/ui-screens.md). A
// screen's factory loads everything it draws through this, so drawing itself never fails.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/own_words.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/running_frames.hpp"

namespace openmoo2::ui {

// Archives of fonts and texts in the data.
inline constexpr std::string_view kFontArchive = "FONTS.LBX";
inline constexpr std::string_view kHStringArchive = "HESTRNGS.LBX";
inline constexpr std::string_view kEnglishEStrings = "ESTRINGS.LBX";  // also in the data of the other languages
inline constexpr std::string_view kEStringArchive = "ESTRINGS.LBX";
inline constexpr std::string_view kTechNameArchive = "TECHNAME.LBX";

// Loads and keeps the pictures, palettes, fonts and texts of the imported data.
class Assets {
public:
    // `classic`: every picture of the original's fonts stays as it is (render::with_own_signs).
    explicit Assets(content::DataFiles& files, bool classic = false);

    // The data files the assets are read from (for loaders that need entries of their own, e.g. race tables). They
    // never have a picture of a mod in them: what the rules read comes from there.
    [[nodiscard]] content::DataFiles& files() const noexcept { return *files_; }

    // The entries of pictures in place of those of the data (#2945), by archive and number. Everything that is drawn
    // comes through here; size, flags and palette part are those of the data. Classic takes none. True = something
    // changed: screens that are open keep the pictures they have loaded.
    using OwnPictures = std::map<std::pair<std::string, std::size_t>, std::shared_ptr<const std::vector<std::uint8_t>>>;
    bool set_own_pictures(OwnPictures pictures);
    [[nodiscard]] const OwnPictures& own_pictures() const noexcept { return own_pictures_; }
    // Another number for each object and after each change of the pictures, never 0: whoever keeps pictures longer
    // than one screen lives loads them again when it is another one.
    [[nodiscard]] std::uint64_t pictures_number() const noexcept { return pictures_number_; }
    // The bytes of a picture entry as it is shown: of a mod, else of the data.
    [[nodiscard]] Expected<std::span<const std::uint8_t>, std::string> picture_bytes(std::string_view archive,
                                                                                     std::size_t entry);

    // Animations that go on over windows and screens as long as this game data is in use.
    [[nodiscard]] const std::shared_ptr<RunningFrames>& running_frames() const noexcept { return running_; }

    // Header (size, frame count, palette part) of a picture entry. Errors name the archive, entry and problem.
    [[nodiscard]] Expected<std::shared_ptr<const formats::Picture>, std::string> picture(std::string_view archive,
                                                                                         std::size_t entry);
    // The stored frame `frame` of a picture entry, ready to draw with the original's rules.
    [[nodiscard]] Expected<std::shared_ptr<const render::Sprite>, std::string> sprite(std::string_view archive,
                                                                                      std::size_t entry,
                                                                                      std::size_t frame = 0);
    // All frames of an entry with its colours, for a picture that is looked at once: nothing of it is kept here, and
    // its archive is closed again unless it was open before (#2471).
    struct Frames {
        std::vector<std::shared_ptr<const render::Sprite>> sprites{};
        std::optional<formats::PalettePart> palette{};
    };
    [[nodiscard]] Expected<Frames, std::string> frames_once(std::string_view archive, std::size_t entry);
    // Palette n of the language's font archive (entry n + 1; docs/re/formats/lbx-palettes.md), with its 20 mouse
    // cursors.
    [[nodiscard]] Expected<std::shared_ptr<const formats::PaletteEntry>, std::string> font_palette(std::size_t n);

    // The font archive of the data's language: FONTSG.LBX / FONTSF.LBX / FONTSS.LBX / FONTSI.LBX when the data has it,
    // else FONTS.LBX. Its entry 0 holds the fonts every text of the data is drawn with, its other entries the palettes
    // with their mouse cursors (German 1.31: same colours as FONTS.LBX, other cursor pictures).
    [[nodiscard]] std::string font_archive_name() const;

    // The six fonts of the language's font archive (entry 0), glyphs decoded once.
    [[nodiscard]] Expected<std::shared_ptr<const render::FontSet>, std::string> fonts();

    // The 16 blend colours of the language's font archive (entry 0), for translucent pictures
    // (Surface::set_blend_colours).
    [[nodiscard]] Expected<std::array<formats::BlendColour, formats::kFontBlendCount>, std::string> blend_colours();
    // The game's H strings (HESTRNGS.LBX or the data's language variant, entry 0), addressed by number like the
    // original's message routine. The older tables of an edition's other languages are filled up with our own words.
    [[nodiscard]] Expected<std::shared_ptr<const formats::StringTable>, std::string> h_strings();

    // The game's E strings (ESTRINGS.LBX or the data's language variant, entry 0), addressed by number.
    [[nodiscard]] Expected<std::shared_ptr<const formats::StringTable>, std::string> e_strings();
    // The same as the data have them, for what is stored: the race names of a new game and of the hall of fame.
    [[nodiscard]] Expected<std::shared_ptr<const formats::StringTable>, std::string> data_e_strings();
    // The H and R strings as the data have them, for a text that is stored; it goes through own_text() when it is
    // shown.
    [[nodiscard]] Expected<std::shared_ptr<const formats::StringTable>, std::string> data_h_strings();
    [[nodiscard]] Expected<std::shared_ptr<const formats::StringTable>, std::string> data_r_strings();

    // The texts and tables of these functions are for the screen: they have the own names of mods in them (#2503). What
    // a game stores asks the ones that say "data". More natural German names of three peoples (#1051) in every text
    // these functions give; only with German data. True = something changed. Screens that are open keep the texts they
    // have loaded.
    bool set_natural_names(bool on);
    [[nodiscard]] bool natural_names() const noexcept { return natural_names_; }
    // A text read past these functions (a record of the help archive).
    [[nodiscard]] std::string shown_text(std::string_view text, std::span<const std::string> keep = {},
                                         bool utf8 = false) const;
    // The same for a title or text of the help archive: one of the Spanish files has two codes that the original draws
    // nothing for and the Remake's fonts have a sign on (#2447). Classic keeps every byte.
    [[nodiscard]] std::string shown_help(std::string text) const;
    // The same for the title of help record `record`: that of a technology is its own name.
    [[nodiscard]] std::string shown_help_title(std::size_t record, std::string title) const;
    // The English table of the E strings, which the data of the other languages hold too: for the few places where the
    // original prints an English word of its program whatever the language.
    [[nodiscard]] Expected<std::shared_ptr<const formats::StringTable>, std::string> english_e_strings();

    // The game's R strings (RSTRING<language>.LBX, entry 0): the colonise and outpost questions and similar texts
    // (docs/re/colonise-question.md), addressed by number.
    [[nodiscard]] Expected<std::shared_ptr<const formats::StringTable>, std::string> r_strings();

    // The tech / building name list of the data's language (TECHNAME.LBX, entry = language number; the building with id
    // k has the name at index 295 + k, docs/re/star-system-popup.md). Names are the player's own data.
    // Whatever a turn, a save or a recording gets comes from here; a window asks shown_tech_names().
    [[nodiscard]] Expected<std::shared_ptr<const std::vector<std::string>>, std::string> tech_names();
    // The same list with the own names of the player's mods in it (#2490); without any it is the very same one.
    [[nodiscard]] Expected<std::shared_ptr<const std::vector<std::string>>, std::string> shown_tech_names();
    // In the codes of the fonts. Classic takes none.
    struct OwnNames {
        std::map<std::size_t, std::string> things{};  // by the place in the list
        std::map<std::size_t, std::string> races{};   // by the number of the race
        [[nodiscard]] bool empty() const noexcept { return things.empty() && races.empty(); }
        friend bool operator==(const OwnNames&, const OwnNames&) = default;
    };
    void set_own_names(OwnNames names);
    [[nodiscard]] const OwnNames& own_names() const noexcept { return own_names_; }
    // The own name of a race whose name is stored so; nothing when it has none, or when a player has typed the name.
    [[nodiscard]] std::optional<std::string> own_race(std::size_t race, std::string_view stored) const;
    // A finished text with the names of the data, with the own ones in their place (#2503); once for each text, for two
    // things may swap their names. `keep` = names the players typed; `utf8` = the text is none in the game's codes.
    [[nodiscard]] std::string own_text(std::string_view text, std::span<const std::string> keep = {},
                                       bool utf8 = false) const;
    // Whether a mod or the option for natural names could change something in a given name: a thing or a people is
    // called like it or like a word in it. With or without a mod: what a save keeps must not depend on it.
    [[nodiscard]] bool names_something(std::string_view codes);
    // A line of a message log (UTF-8) that a program of before has saved: it wrote a blank where the data have the mark
    // for parting a long word (#2643). Closed where the words with the blank are just such a name of the data, and no
    // other name is written so.
    [[nodiscard]] std::string closed_gaps(std::string_view text);
    // What a new colony ship, outpost ship and transport are called. 1.31 has these words in tables of its program, one
    // for each language, not in the list above (0x56484, docs/re/build-screen.md "Names of the support ships"); here
    // they come from the texts of the data that say the same.
    struct SupportShipNames {
        std::string colony{};
        std::string outpost{};
        std::string transport{};
    };
    [[nodiscard]] Expected<SupportShipNames, std::string> support_ship_names();
    // What a mod calls these ships while they are still to be built (#2769). The records keep the names above, and so
    // does the finished ship.
    struct QueuedShipNames {
        SupportShipNames own{};   // empty where no mod names the ship
        SupportShipNames data{};  // support_ship_names()
        // The own name of a queue item (sim::kQueueColonyShip ...); empty = no such ship, or no name for it.
        [[nodiscard]] std::string_view of_item(std::int16_t code) const noexcept;
        // The text for a ship record in a queue: `kind` is its byte +0x11, `stored` its name. A number stays.
        [[nodiscard]] std::string of_record(std::uint8_t kind, std::string_view stored) const;
    };
    [[nodiscard]] QueuedShipNames queued_ship_names();
    // The short descriptions of the ship special systems by special id (TECHDESC.LBX entry 1 or the archive of the
    // installed language) and of the weapons by weapon id (entry 3; the notes of the design screen's weapon list).
    [[nodiscard]] Expected<std::shared_ptr<const std::vector<std::string>>, std::string> special_descriptions();
    [[nodiscard]] Expected<std::shared_ptr<const std::vector<std::string>>, std::string> weapon_notes();
    // The text language of the data: 0 English, 1 German, 2 French, 3 Spanish, 4 Italian
    // (content/data_language.hpp says which one of a copy with several).
    [[nodiscard]] unsigned language() const;
    // Help record `record` (docs/re/formats/lbx-text.md "Help records"): a title of which the first byte 0x14 means "no
    // heading", the page's text and the number of the record that continues it (0 = none).
    struct HelpRecord {
        std::string title{};
        std::string text{};
        std::size_t next = 0;
        std::string data_title{};  // the title as the data have it, also with the natural names on
    };
    [[nodiscard]] Expected<HelpRecord, std::string> help_record(std::size_t record);
    // The Remake's own text for a help record (#759), asked for by everything that shows the record; nothing = the
    // data's. The title and the picture stay the data's. Unset in Classic.
    using OwnHelp = std::function<std::optional<std::string>(std::size_t record)>;
    void set_own_help(OwnHelp text) { own_help_ = std::move(text); }
    [[nodiscard]] std::optional<std::string> own_help(std::size_t record) const {
        return own_help_ ? own_help_(record) : std::nullopt;
    }
    // The text of help record `record` (HELP.LBX or the data's language variant, entry 0: records of 1403 bytes, the
    // page text from offset 103): the item descriptions of the build screen. The text is the player's own data.
    [[nodiscard]] Expected<std::string, std::string> help_text(std::size_t record);
    // Entry `entry` of the help archive of the data's language: 0 the records, 1..16 the category lists. The records of
    // an older help are brought to the numbers of the whole one (late_words.hpp).
    [[nodiscard]] Expected<std::span<const std::uint8_t>, std::string> help_entry(std::size_t entry);
    // Message entry `entry` of MAINTEXT.LBX (600-byte descriptions, docs/re/formats/lbx-text.md).
    [[nodiscard]] Expected<std::string, std::string> main_text(std::size_t entry);
    // Message `number` of a message archive that interleaves the six languages (entry = 6 * number + language), e.g.
    // BILLTEXT.LBX.
    [[nodiscard]] Expected<std::string, std::string> language_message(std::string_view archive, std::size_t number);
    [[nodiscard]] Expected<std::string, std::string> data_message(std::string_view archive, std::size_t number);

private:
    [[nodiscard]] static std::uint64_t next_pictures_number() noexcept;
    // Every name of the data with the one it has now, as own_text() looks for them.
    [[nodiscard]] OwnWords words_for(bool utf8);
    // The bytes of help record `record`, whole.
    [[nodiscard]] Expected<std::span<const std::uint8_t>, std::string> help_bytes(std::size_t record);
    Expected<std::shared_ptr<const formats::StringTable>, std::string> load_strings(bool h);
    using Key = std::tuple<std::string, std::size_t, std::size_t>;
    // The table itself, or its copy with the natural names, made once.
    [[nodiscard]] std::shared_ptr<const formats::StringTable> shown_table(
        const std::shared_ptr<const formats::StringTable>& table);
    content::DataFiles* files_;
    bool classic_ = false;
    OwnHelp own_help_{};
    bool natural_names_ = false;
    std::map<const formats::StringTable*, std::shared_ptr<const formats::StringTable>> shown_tables_;
    std::shared_ptr<RunningFrames> running_ = std::make_shared<RunningFrames>();
    std::map<std::tuple<std::string, std::size_t>, std::shared_ptr<const formats::Picture>> pictures_;
    std::map<Key, std::shared_ptr<const render::Sprite>> sprites_;
    OwnPictures own_pictures_;
    std::uint64_t pictures_number_ = next_pictures_number();
    std::map<std::size_t, std::shared_ptr<const formats::PaletteEntry>> palettes_;
    std::shared_ptr<const render::FontSet> fonts_;
    std::shared_ptr<const formats::StringTable> h_strings_;
    std::shared_ptr<const formats::StringTable> e_strings_;
    std::shared_ptr<const formats::StringTable> english_e_strings_;
    std::shared_ptr<const formats::StringTable> r_strings_;
    std::optional<std::vector<std::uint8_t>> filled_help_;  // empty = the data's help is whole
    std::shared_ptr<const std::vector<std::string>> tech_names_;
    OwnNames own_names_;
    std::vector<std::string> race_names_;  // of the data, while there are own names
    std::optional<OwnWords> all_names_;    // for names_something(), made at the first question
    std::optional<OwnWords> gaps_;         // for closed_gaps(), the same
    OwnWords own_codes_, own_utf8_;        // for own_text(), empty without own names
    std::shared_ptr<const std::vector<std::string>> shown_tech_names_;  // tech_names_ with own_names_, made once
    std::shared_ptr<const std::vector<std::string>> special_descriptions_;
    std::shared_ptr<const std::vector<std::string>> weapon_notes_;
};

// The second frame of a button's picture: how it looks while it is held down. Null when the picture has no such frame;
// the button works without it.
[[nodiscard]] inline std::shared_ptr<const render::Sprite> pressed_picture(Assets& assets, std::string_view archive,
                                                                           std::size_t entry) {
    auto sprite = assets.sprite(archive, entry, 1);
    return sprite ? *sprite : nullptr;
}

}  // namespace openmoo2::ui
