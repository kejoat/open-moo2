// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which line of a configuration file is whose (#1060, docs/design/settings-file.md): what the player has chosen, and
// what only repeats a default. The comment above a line names the default of the version that wrote it, so nobody has
// to know which version it was.
#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <set>
#include <utility>

#include "config_table.hpp"
#include "openmoo2/core/access_settings.hpp"

namespace openmoo2::config_detail {
namespace {

// Defaults that were changed for new players only. S37 (turn_warning, tooltips) is not among them, by S126: who never
// changed those two gets the new default. The other way round it would be two lines more: {"turn_warning", "false"} and
// {"tooltips", "false"}.
constexpr std::array<OldDefault, 6> kForNewPlayersOnly{{{"data_language_told", "false"},  // #1588
                                                        {"widescreen", "crisp"},          // S122, #1055
                                                        {"music_volume", "100"},          // #1677: 100 in Classic, too
                                                        {"effects_volume", "100"},
                                                        {"run_turns", "true"},  // off since S132, S146
                                                        {"battle_wait_all", "true"}}};

// The one setting that is younger than today's form (#1588 after #1060): a file of this form may not know it.
constexpr std::string_view kYoungerThanTheForm = "data_language_told";

// settings.ini (before #318) names no default. These differ from today's; a test reads such a file.
constexpr std::string_view kSettingsIniHead = "# OpenMOO2 comfort settings";
constexpr std::array<OldDefault, 5> kSettingsIniDefaults{{{"turn_warning", "false"},
                                                          {"tooltips", "false"},
                                                          {"video_letterbox", "false"},
                                                          {"run_turns", "true"},
                                                          {"widescreen", "crisp"}}};

// Own keys whose default has changed (#1801, #2052). Before #1134 the words above them named no default, so such a line
// of the program looks like one the player has switched off.
constexpr std::array<OldDefault, 4> kFormerKeys{{{"key_next_colony", "Tab, none"},
                                                 {"key_next_fleet", "Shift+Tab, none"},
                                                 {"key_battle_tab_own", "Tab, none"},
                                                 {"key_battle_tab_target", "Shift+Tab, none"}}};

// The value of a key in a list of old defaults.
std::optional<std::string_view> old_default(std::span<const OldDefault> list, std::string_view key) {
    const auto at = std::ranges::find(list, key, &OldDefault::key);
    return at == list.end() ? std::nullopt : std::optional{at->value};
}

// The first words of the head the program writes into a file of today's form.
constexpr std::string_view kHeadOfToday = "## OpenMOO2: ";

// Only the program writes a line that begins like this.
bool of_today(const Line& line) {
    const std::string_view text = trim(line.text);
    return text.starts_with(kHeadOfToday) || text.starts_with("## Values: ");
}

FileForm form_of(const std::vector<Line>& lines) {
    if (std::ranges::any_of(lines, of_today)) {
        return FileForm::today;
    }
    return std::ranges::any_of(lines, [](const Line& l) { return trim(l.text).starts_with(kSettingsIniHead); })
               ? FileForm::settings_ini
               : FileForm::older;
}

// The default in the words of a comment: "... Default: 100. Example: music_volume = 40", or without an example at its
// end, as at the own keys.
std::optional<std::string> default_in(std::string_view comment, std::string_view name) {
    constexpr std::string_view kWord = "Default: ";
    std::size_t end = comment.find(std::format(". Example: {} =", name));
    if (end == std::string_view::npos) {
        if (comment.find("Example: ") != std::string_view::npos || !comment.ends_with('.')) {
            return std::nullopt;  // it belongs to another setting
        }
        end = comment.size() - 1;
    }
    const std::size_t at = comment.substr(0, end).rfind(kWord);
    if (at == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view value = trim(comment.substr(at + kWord.size(), end - at - kWord.size()));
    return std::string{value == "empty" ? std::string_view{} : value};
}

// Whether two texts are the same value of a key.
bool same_value(const Key& key, std::string_view a, std::string_view b) {
    if (lower(a) == lower(b)) {
        return true;
    }
    const auto value = value_of(key, a);
    return value && value == value_of(key, b);
}

// `#key = value` as the program writes it for a setting nobody has changed.
bool written_as_untouched(const Line& line, const NamedDefault& named, FileForm form) {
    const Key& key = *line.shown;
    const std::string_view text = trim(line.text);
    const auto is = [&](std::string_view value) { return text == "#" + assignment(key, value); };
    const auto former = old_default(kFormerKeys, key.name);
    return (named.value && is(*named.value)) || is(key.standard) || (!named.value && former && is(*former)) ||
           // Before #1060 a key without a default showed nothing or an example.
           (key.optional && is("")) || (key.several && form != FileForm::today && is(key.example));
}

// Reads a file and judges its lines one after the other.
class Judge {
public:
    explicit Judge(std::string_view text) : r_{.file = split_lines(text)}, lines_(r_.file.lines) {
        r_.form = form_of(lines_);
        r_.whose.assign(lines_.size(), Whose::other);
        r_.added.assign(lines_.size(), false);
        r_.forgotten.assign(lines_.size(), false);
        if (r_.form != FileForm::today) {
            r_.config = silent_file_config();
            return;
        }
        // A whole file of this form (it has the head) that names that setting nowhere, neither in a line nor in an
        // explanation, is older than the setting. Who has it is no new player: the notice about the language is still
        // to come (#1588). Who only deleted their line keeps the explanation and gets the default back.
        const auto has_head = [](const Line& l) { return trim(l.text).starts_with(kHeadOfToday); };
        const auto names_it = [](const Line& l) { return l.text.find(kYoungerThanTheForm) != std::string::npos; };
        if (std::ranges::any_of(lines_, has_head) && std::ranges::none_of(lines_, names_it)) {
            const auto younger = std::ranges::find(table(), kYoungerThanTheForm, &Key::name);
            younger->read(r_.config, *old_default(kForNewPlayersOnly, kYoungerThanTheForm));
        }
    }

    Reading done() && {
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            if (lines_[i].key != nullptr) {
                r_.whose[i] = whose(i, *lines_[i].key);
            } else if (lines_[i].shown != nullptr) {
                switched_off(i, *lines_[i].shown);
            }
        }
        the_last_counts();
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            if (!r_.added[i]) {
                take(i);
            }
        }
        if (!panel_) {
            take_over_windows(r_.config, r_.config.program.old_battle);
        }
        if (!scale_) {
            r_.config.comfort.pointer_size = pointer_size_today(r_.config.program.old_pointer_size);
        }
        look_at_added();
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            if (r_.whose[i] == Whose::player) {
                chosen_.insert(lines_[i].key);
            }
        }
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            // Beside a line that counts, the one behind the '#' was switched off on purpose.
            r_.forgotten[i] = r_.forgotten[i] && !chosen_.contains(lines_[i].shown);
        }
        return std::move(r_);
    }

private:
    [[nodiscard]] std::string_view value(std::size_t i) const { return parts_of(lines_[i].text)->second; }

    // A line `key = value`.
    Whose whose(std::size_t i, const Key& key) {
        const std::string_view text = value(i);
        const auto meant = value_of(key, text);
        const NamedDefault named = named_default(lines_, i, key.name);
        const bool today = r_.form == FileForm::today;
        if (!meant || key.several) {
            return meant ? Whose::player : Whose::wrong;
        }
        r_.added[i] = today && named.older && !named.today && named.value.has_value();
        if (key.old) {
            return lower(text) == key.fresh.front() ? Whose::untouched : Whose::player;
        }
        if (today) {
            // Without '#' in a file of this form is chosen, whatever the value (S126). The added ones come later.
            return r_.added[i] && same_value(key, text, *named.value) ? Whose::untouched : Whose::player;
        }
        std::optional<std::string> before = named.value;
        if (!before && r_.form == FileForm::settings_ini) {
            before = old_default(kSettingsIniDefaults, key.name);
        }
        if (!before) {
            // An own key never had a line but one of the player's.
            return *meant == key.fresh && !key.short_comment ? Whose::untouched : Whose::player;
        }
        const auto kept = old_default(for_new_players_only(), key.name);
        return same_value(key, text, *before) && !(kept && same_value(key, *before, *kept)) ? Whose::untouched
                                                                                            : Whose::player;
    }

    // A line `#key = value`.
    void switched_off(std::size_t i, const Key& key) {
        const NamedDefault named = named_default(lines_, i, key.name);
        const bool program = written_as_untouched(lines_[i], named, r_.form);
        r_.whose[i] = program ? Whose::standard : Whose::switched_off;
        r_.forgotten[i] = !program && trim(lines_[i].text).starts_with('#') && r_.form == FileForm::today &&
                          named.today && named.value && !same_value(key, value(i), *named.value);
        if (const auto kept = old_default(for_new_players_only(), key.name); program && kept) {
            // The old default, or the new one: then the player is one of those it was changed for.
            const std::string_view then = named.value ? std::string_view{*named.value} : value(i);
            key.read(r_.config, same_value(key, then, *kept) ? *kept : std::string_view{key.standard});
        }
    }

    // Of several lines of one setting the last one counts: a default there is chosen when another value stands above.
    void the_last_counts() {
        std::set<const Key*> chosen;
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            if (r_.whose[i] == Whose::player && !r_.added[i]) {
                chosen.insert(lines_[i].key);
            }
        }
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            if (r_.whose[i] == Whose::untouched && !r_.added[i] && chosen.contains(lines_[i].key)) {
                r_.whose[i] = Whose::player;
            }
        }
    }

    // What a line says goes into the configuration.
    void take(std::size_t i) {
        const Key* key = lines_[i].key != nullptr ? lines_[i].key : lines_[i].shown;
        // Once a file has a line of the panel's tiles, the windows of before are over (#1015). The same with the size
        // of the pointer, or a size of before would be taken over at every start (#2981).
        const bool says = r_.whose[i] != Whose::other && r_.whose[i] != Whose::switched_off;
        panel_ = panel_ || (says && key->name.starts_with("battle_panel_"));
        scale_ = scale_ || (says && key->name == "pointer_scale");
        if (r_.whose[i] == Whose::untouched) {
            key->reset(r_.config);
        } else if (r_.whose[i] == Whose::player) {
            key->read(r_.config, value(i));
        }
    }

    // A program of before adds a line for everything it does not find: with its default, with what it takes a missing
    // line for, or with what other lines of the file set. Only another value was chosen there.
    void look_at_added() {
        PlayerConfig rest = r_.config;
        apply_colour_sight(rest.comfort.access);
        const PlayerConfig silent = silent_file_config();
        PlayerConfig gone;  // what was switched off there and has no line of its own today
        // Such a program adds a line only where there is none: another one was written by hand after that, and counts.
        std::set<const Key*> by_hand;
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            if (!r_.added[i] && r_.whose[i] == Whose::player) {
                by_hand.insert(lines_[i].key);
            }
        }
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            if (!r_.added[i] || r_.whose[i] != Whose::player) {
                continue;
            }
            const Key& key = *lines_[i].key;
            const auto meant = value_of(key, value(i));  // an added line has a value the key may have
            if (by_hand.contains(&key) || *meant == key.write(silent) || *meant == key.write(rest)) {
                r_.whose[i] = Whose::untouched;
                if (*meant != key.fresh) {
                    r_.passed_over.push_back(i);
                }
            } else {
                key.read(r_.config, value(i));
                if (key.old) {
                    key.read(gone, value(i));
                    r_.added[i] = false;  // the line stays, and is from now on one like in an older file
                }
            }
        }
        if (gone.program.old_battle != OldBattleWindows{}) {
            const PlayerConfig before = r_.config;
            take_over_windows(r_.config, gone.program.old_battle);
            for (const Key& key : table()) {
                if (key.write(before) != key.write(r_.config)) {
                    r_.by_windows.push_back(&key);
                }
            }
        }
    }

    Reading r_;
    const std::vector<Line>& lines_;
    std::set<const Key*> chosen_{};
    bool panel_ = false;
    bool scale_ = false;  // the file has a line with today's size of the pointer
};

}  // namespace

std::span<const OldDefault> for_new_players_only() noexcept {
    return kForNewPlayersOnly;
}

NamedDefault named_default(const std::vector<Line>& lines, std::size_t at, std::string_view name) {
    constexpr std::size_t kMostLines = 200;  // no comment is as long; a file without a blank line stays quick to read
    std::string today;
    std::string older;
    for (std::size_t i = at; i > 0 && at - i < kMostLines; --i) {
        const Line& line = lines[i - 1];
        const std::string_view text = trim(line.text);
        if (text.empty() || text.starts_with('[')) {
            break;
        }
        if (const Key* setting = line.key != nullptr ? line.key : line.shown; setting != nullptr) {
            if (setting->name != name) {
                break;
            }
            continue;
        }
        if (is_comment(text)) {
            const bool mark = text.starts_with("##");
            std::string& words = mark ? today : older;
            const std::string_view said = trim(text.substr(mark ? 2 : 1));
            words = words.empty() ? std::string{said} : std::format("{} {}", said, words);
        }
    }
    NamedDefault out{.today = !today.empty(), .older = !older.empty()};
    out.value = default_in(out.today ? today : older, name);
    return out;
}

Reading read_lines(std::string_view text) {
    return Judge(text).done();
}

}  // namespace openmoo2::config_detail
