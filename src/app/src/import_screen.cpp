// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The screen of the first-start data import (import_screen.hpp): list of copies, progress, result, failure.
#include "openmoo2/app/import_screen.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <string>

#include "openmoo2/content/message_text.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/plain_font.hpp"

namespace openmoo2::app {
namespace {

using render::Point;
using render::Rect;

// Palette slots (6-bit VGA values).
enum Colour : std::uint8_t {
    kBackground = 0,
    kPanel,
    kText,
    kDim,
    kAccent,
    kGood,
    kCaution,
    kBad,
    kButton,
    kButtonHover,
    kButtonOff,
    kBorder,
    kSelected,
    kBar,
    kTextOff,
    kWhite,
};

// The screen's own palette: no data of the game is there yet.
void load_palette(ui::Surface& surface) {
    formats::Vga6Palette p{};
    const auto set = [&p](Colour c, std::uint8_t r, std::uint8_t g, std::uint8_t b) { p[c] = {r, g, b}; };
    set(kBackground, 4, 6, 14);
    set(kPanel, 8, 11, 22);
    set(kText, 60, 60, 56);
    set(kDim, 36, 41, 50);
    set(kAccent, 63, 52, 20);
    set(kGood, 16, 52, 22);
    set(kCaution, 60, 44, 10);
    set(kBad, 60, 18, 16);
    set(kButton, 14, 22, 44);
    set(kButtonHover, 22, 34, 60);
    set(kButtonOff, 9, 12, 22);
    set(kBorder, 26, 34, 52);
    set(kSelected, 14, 24, 48);
    set(kBar, 20, 50, 56);
    set(kTextOff, 24, 28, 38);
    set(kWhite, 63, 63, 63);
    surface.set_palette(p);
}

std::uint8_t tone_colour(Tone tone) noexcept {
    return tone == Tone::good ? kGood : tone == Tone::caution ? kCaution : kBad;
}

// A filled box with a one pixel border.
void frame(ui::Surface& s, Rect r, std::uint8_t fill, std::uint8_t border) {
    s.pixels().fill_rect(r, border);
    s.pixels().fill_rect({r.x + 1, r.y + 1, r.w - 2, r.h - 2}, fill);
}

std::int32_t text_x_centred(Rect r, std::string_view text, std::int32_t scale) {
    return r.x + (r.w - render::plain_text_width(text, scale)) / 2;
}

char lower_key(char c) noexcept {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

}  // namespace

namespace import_layout {

// Where each button and accessibility switch is.
Rect button_rect(ImportButton button) noexcept {
    constexpr std::int32_t kSideX = kRight - kSideButton.w;
    switch (button) {
        case ImportButton::folder:
            return {kSideX, 114, kSideButton.w, kSideButton.h};
        case ImportButton::image:
            return {kSideX, 150, kSideButton.w, kSideButton.h};
        case ImportButton::drive:
            return {kSideX, 186, kSideButton.w, kSideButton.h};
        case ImportButton::remove:
            return {kSideX, 222, kSideButton.w, 24};
        case ImportButton::patch:
        case ImportButton::texts:
            return {224, 428, kPatchButton.w, kPatchButton.h};
        case ImportButton::quit:
            return {16, 428, kMainButton.w, kMainButton.h};
        case ImportButton::back:
        case ImportButton::cancel:
        case ImportButton::stop_check:
        case ImportButton::import_now:
        case ImportButton::start:
            return {kRight - kMainButton.w, 428, kMainButton.w, kMainButton.h};
    }
    return {};
}

Rect access_rect(std::size_t i) noexcept {
    return {kAccessBox.x + 8, kAccessBox.y + 26 + static_cast<std::int32_t>(i) * kAccessPitch, kAccessBox.w - 16,
            kAccessPitch - 1};
}

}  // namespace import_layout

bool ImportScreen::offers_access() const noexcept {
    return view_.phase == FlowPhase::done && !reopened() && static_cast<bool>(host_.keep_access);
}

// Changes one accessibility line of the result page and keeps it.
void ImportScreen::flip_access(std::size_t line) {
    AccessSettings& access = host_.access;
    if (line > kAccessFlags.size()) {
        return;
    }
    if (line == 0) {  // round the kinds; the player's own mix starts again at "no help"
        choose_colour_sight(access, access.sight >= ColourSight::none
                                        ? ColourSight::normal
                                        : static_cast<ColourSight>(static_cast<int>(access.sight) + 1));
    } else {
        bool& on = access.*(kAccessFlags[line - 1].member);
        on = !on;
        fit_colour_sight(access);
    }
    OPENMOO2_LOG_DEBUG("app", "import screen: accessibility line {} changed, colour sight {}, signs {}, lines {}", line,
                       colour_sight_choice(access.sight).word, access.signs, access.line_colours);
    host_.keep_access(host_.access);
}

DataLanguage ImportScreen::texts_language() const {
    const ImportedLanguages& now = view_.languages;
    return std::ranges::find(now.there, host_.data_language) != now.there.end() ? host_.data_language : now.starts_in;
}

void ImportScreen::next_texts_language() {
    const ImportedLanguages& now = view_.languages;
    if (now.there.empty()) {
        return;
    }
    auto next = std::ranges::find(now.there, texts_language());
    next = next == now.there.end() || std::next(next) == now.there.end() ? now.there.begin() : std::next(next);
    // The language it starts in anyway is no choice, unless nobody knows it: then a later import must not change it.
    host_.data_language = *next == now.starts_in && now.known ? DataLanguage::automatic : *next;
    OPENMOO2_LOG_INFO("app", "import screen: texts of the game in '{}'", data_language_word(*next).code);
    host_.keep_data_language(host_.data_language);
}

ImportScreen::ImportScreen(ImportFlow& flow, Language language, ImportScreenHost host)
    : flow_(flow), language_(language), host_(std::move(host)) {
    view_ = flow_.snapshot();
}

// The buttons of the current phase.
std::vector<ImportScreen::ShownButton> ImportScreen::buttons() const {
    const ImportLabels& t = import_labels(language_);
    std::vector<ShownButton> out;
    const auto add = [&out](ImportButton id, std::string_view label, bool enabled = true) {
        out.push_back({id, import_layout::button_rect(id), std::string{label}, enabled});
    };
    switch (view_.phase) {
        case FlowPhase::choose:
            add(ImportButton::folder, t.add_folder);
            add(ImportButton::image, t.add_image);
            add(ImportButton::drive, t.add_drive);
            add(ImportButton::remove, t.remove, !view_.entries.empty());
            add(ImportButton::quit, reopened() ? t.cancel_screen : t.quit);
            if (view_.selected < view_.entries.size() && view_.entries[view_.selected].importable() &&
                !upgrade_of(view_.selected).open.empty()) {
                add(ImportButton::patch, t.add_patch);
            }
            if (checking()) {
                add(ImportButton::stop_check, t.stop_check);
            } else {
                add(ImportButton::import_now, t.import_now, view_.ready(view_.selected));
            }
            break;
        case FlowPhase::importing:
            add(ImportButton::cancel, t.cancel);
            break;
        case FlowPhase::done:
            if (!reopened()) {  // reopened: the data has changed, the program has to restart
                add(ImportButton::quit, t.quit);
            }
            if (host_.keep_data_language && view_.languages.there.size() > 1) {
                const DataLanguageWord& word = data_language_word(texts_language());
                add(ImportButton::texts, language_ == Language::german ? word.german : word.english);
            }
            if (!unplayable()) {
                add(ImportButton::start, reopened() ? t.restart_game : t.start_game);
            } else if (reopened()) {  // the data have changed: only the restart leads on
                add(ImportButton::start, t.restart_game);
            } else {
                add(ImportButton::back, t.back);
            }
            break;
        case FlowPhase::failed:
            add(ImportButton::quit, reopened() ? t.cancel_screen : t.quit);
            add(ImportButton::back, t.back);
            break;
    }
    return out;
}

EntryUpgrade ImportScreen::upgrade_of(std::size_t index) const {
    return index < view_.upgrade.size() ? view_.upgrade[index] : EntryUpgrade{};
}

// The import that just ended brought a copy from which no game can be played (#1799).
bool ImportScreen::unplayable() const {
    return view_.phase == FlowPhase::done && view_.result && content::unplayable_version(view_.result->detection);
}

// Said below the result of such an import: how the patch is added.
std::string ImportScreen::unplayable_text() const {
    if (!unplayable()) {
        return {};
    }
    const bool german = language_ == Language::german;
    std::string out;
    if (!reopened()) {
        out = german ? "\nMit \"Zurück\" fügst du den Patch jetzt hinzu." : "\nWith \"Back\" you add the patch now.";
    }
    return out + (german ? "\nSpäter: das Programm mit --import-screen starten."
                         : "\nLater: start the program with --import-screen.");
}

// The explanation of the current phase.
std::string ImportScreen::detail_text() const {
    switch (view_.phase) {
        case FlowPhase::choose: {
            std::string out;
            if (!view_.busy.empty()) {
                out = describe_checking(view_, language_);
            }
            if (view_.selected < view_.entries.size()) {
                const EntryRepair none;
                const EntryRepair& repair = view_.selected < view_.repair.size() ? view_.repair[view_.selected] : none;
                out += (out.empty() ? "" : "\n\n") +
                       describe_entry(view_.entries[view_.selected], language_, repair, upgrade_of(view_.selected));
            }
            if (const std::string note = describe_notice(view_.notice, language_, view_.earlier_whole); !note.empty()) {
                out += (out.empty() ? "" : "\n\n") + note;
            }
            return out;
        }
        case FlowPhase::importing:
            return describe_progress(view_, language_);
        case FlowPhase::done:
            return describe_result(view_, language_,
                                   host_.keep_data_language ? texts_language() : DataLanguage::automatic,
                                   host_.data_language == DataLanguage::automatic) +
                   unplayable_text() + restart_text();
        case FlowPhase::failed:
            return describe_failure(view_, language_);
    }
    return {};
}

// Opened again: what the restart does, and that the running game was saved, if it was.
std::string ImportScreen::restart_text() const {
    if (!reopened()) {
        return {};
    }
    const ImportLabels& t = import_labels(language_);
    std::string out = "\n" + std::string(t.restart_note);
    if (host_.game_saved) {
        out += " " + std::string(t.saved_note);
    }
    return out;
}

std::vector<std::string> ImportScreen::detail_lines() const {
    return render::plain_wrap(detail_text(), import_layout::kDetail.w - 16, import_layout::kBodyScale);
}

// Takes what the file dialog delivered and reads the flow's state again.
ui::Transition ImportScreen::tick() {
    ++clock_;
    if (host_.poll_dialog) {
        if (const std::optional<std::filesystem::path> chosen = host_.poll_dialog()) {
            OPENMOO2_LOG_DEBUG("app", "import screen: chosen source {}", log::path_str(*chosen));
            flow_.add_source(*chosen);
        }
    }
    view_ = flow_.snapshot();
    if (view_.phase == FlowPhase::done && view_.languages.in_part == host_.data_language) {
        // The next start would refuse the game for the missing files; the sentence on the page tells it.
        host_.data_language = DataLanguage::automatic;
        if (host_.keep_data_language) {
            host_.keep_data_language(host_.data_language);
        }
    }
    if (view_.selected < first_row_) {
        first_row_ = view_.selected;
    } else if (view_.selected >= first_row_ + static_cast<std::size_t>(import_layout::kRows)) {
        first_row_ = view_.selected + 1 - static_cast<std::size_t>(import_layout::kRows);
    }
    return ui::Transition::stay();
}

ui::Transition ImportScreen::leave() {
    return host_.leave ? host_.leave() : ui::Transition::quit();
}

// What a button does.
ui::Transition ImportScreen::press(ImportButton button) {
    OPENMOO2_LOG_DEBUG("app", "import screen: button {} in phase {}", static_cast<int>(button),
                       static_cast<int>(view_.phase));
    switch (button) {
        case ImportButton::folder:
            if (host_.choose_folder) {
                host_.choose_folder();
            }
            break;
        case ImportButton::image:
        case ImportButton::patch:  // the same dialog: it takes archives too
            if (host_.choose_image) {
                host_.choose_image();
            }
            break;
        case ImportButton::drive:
            flow_.add_drives();
            break;
        case ImportButton::remove:
            flow_.remove(view_.selected);
            break;
        case ImportButton::import_now:
            flow_.start_import();
            break;
        case ImportButton::cancel:
        case ImportButton::stop_check:
            flow_.cancel();
            break;
        case ImportButton::texts:
            next_texts_language();
            break;
        case ImportButton::back:
            flow_.back_to_list();
            break;
        case ImportButton::quit:
            return leave();
        case ImportButton::start:
            started_ = true;
            return host_.start_game ? host_.start_game() : ui::Transition::quit();
    }
    view_ = flow_.snapshot();
    return ui::Transition::stay();
}

// Mouse and keys: buttons, the list of copies, the accessibility switches.
ui::Transition ImportScreen::handle(const ui::InputEvent& e) {
    using Type = ui::InputEvent::Type;
    const std::vector<ShownButton> shown = buttons();
    const auto find = [&shown](ImportButton id) -> const ShownButton* {
        for (const ShownButton& b : shown) {
            if (b.id == id) {
                return &b;
            }
        }
        return nullptr;
    };
    const auto press_if_enabled = [&](ImportButton id) {
        const ShownButton* b = find(id);
        return b != nullptr && b->enabled ? press(id) : ui::Transition::stay();
    };
    if (e.type == Type::mouse_move) {
        hover_.reset();
        for (const ShownButton& b : shown) {
            if (b.enabled && b.rect.contains(e.pos)) {
                hover_ = b.id;
            }
        }
        return ui::Transition::stay();
    }
    if (e.type == Type::mouse_wheel && view_.phase == FlowPhase::choose && import_layout::kList.contains(e.pos)) {
        if (e.wheel > 0 && view_.selected > 0) {
            flow_.select(view_.selected - 1);
        } else if (e.wheel < 0) {
            flow_.select(view_.selected + 1);
        }
        view_ = flow_.snapshot();
        return ui::Transition::stay();
    }
    if (e.type == Type::mouse_down && e.button == ui::MouseButton::left) {
        for (const ShownButton& b : shown) {
            if (b.rect.contains(e.pos)) {
                return b.enabled ? press(b.id) : ui::Transition::stay();
            }
        }
        for (std::size_t i = 0; offers_access() && i <= kAccessFlags.size(); ++i) {
            if (import_layout::access_rect(i).contains(e.pos)) {
                flip_access(i);
                return ui::Transition::stay();
            }
        }
        if (view_.phase == FlowPhase::choose && import_layout::kList.contains(e.pos)) {
            const std::size_t row = first_row_ + static_cast<std::size_t>((e.pos.y - import_layout::kList.y - 2) /
                                                                          import_layout::kRowHeight);
            if (row < view_.entries.size()) {
                flow_.select(row);
                view_ = flow_.snapshot();
            }
        }
        return ui::Transition::stay();
    }
    if (e.type != Type::key_down) {
        return ui::Transition::stay();
    }
    const ImportLabels& t = import_labels(language_);
    switch (view_.phase) {
        case FlowPhase::choose:
            if (e.key == ui::Key::escape) {
                // While a copy is being checked, Esc stops the check; the next Esc leaves.
                return checking() ? press(ImportButton::stop_check) : leave();
            }
            if (e.key == ui::Key::enter) {
                return press_if_enabled(ImportButton::import_now);
            }
            if (e.key == ui::Key::down || e.key == ui::Key::up) {
                const std::size_t at = view_.selected;
                if (e.key == ui::Key::down && at + 1 < view_.entries.size()) {
                    flow_.select(at + 1);
                } else if (e.key == ui::Key::up && at > 0) {
                    flow_.select(at - 1);
                }
            } else if (e.key == ui::Key::home) {
                flow_.select(0);
            } else if (e.key == ui::Key::end && !view_.entries.empty()) {
                flow_.select(view_.entries.size() - 1);
            } else if (e.key == ui::Key::del) {
                return press_if_enabled(ImportButton::remove);
            } else if (e.key == ui::Key::character && !e.ctrl && !e.alt) {
                const char c = lower_key(e.character);
                if (c == t.folder_key) {
                    return press(ImportButton::folder);
                }
                if (c == t.image_key) {
                    return press(ImportButton::image);
                }
                if (c == t.drive_key) {
                    return press(ImportButton::drive);
                }
                if (c == t.patch_key) {
                    return press_if_enabled(ImportButton::patch);
                }
            }
            break;
        case FlowPhase::importing:
            if (e.key == ui::Key::escape) {
                return press(ImportButton::cancel);
            }
            break;
        case FlowPhase::done:
            if (e.key == ui::Key::character && !e.ctrl && !e.alt && lower_key(e.character) == t.texts_key) {
                return press_if_enabled(ImportButton::texts);
            }
            if (offers_access() && e.key == ui::Key::character && e.character >= '0' && !e.ctrl && !e.alt) {
                flip_access(static_cast<std::size_t>(e.character - '0'));
            }
            if (e.key == ui::Key::enter || (e.key == ui::Key::escape && reopened())) {
                return press(unplayable() && !reopened() ? ImportButton::back : ImportButton::start);
            }
            if (e.key == ui::Key::escape) {
                return ui::Transition::quit();
            }
            break;
        case FlowPhase::failed:
            if (e.key == ui::Key::enter) {
                return press(ImportButton::back);
            }
            if (e.key == ui::Key::escape) {
                return leave();
            }
            break;
    }
    view_ = flow_.snapshot();
    return ui::Transition::stay();
}

// Draws the screen of the current phase.
void ImportScreen::draw(ui::Surface& surface) {
    using namespace import_layout;
    const ImportLabels& t = import_labels(language_);
    load_palette(surface);
    surface.clear_clip();
    surface.fill(kBackground);
    render::Framebuffer8& fb = surface.pixels();
    const auto text = [&fb](Point at, std::string_view s, std::int32_t scale, std::uint8_t colour,
                            const Rect* clip = nullptr) { render::draw_plain_text(fb, at, s, scale, colour, clip); };

    // Title and the sentence under it.
    std::string_view title = t.title;
    if (view_.phase == FlowPhase::importing) {
        title = t.importing_title;
    } else if (view_.phase == FlowPhase::done) {
        title = unplayable() ? t.unplayable_title : t.done_title;
    } else if (view_.phase == FlowPhase::failed) {
        title = t.failed_title;
    }
    text({16, 14}, title, kHeadScale, kAccent);
    fb.fill_rect({16, 40, 608, 1}, kBorder);
    if (view_.phase == FlowPhase::choose) {
        const std::vector<std::string> intro =
            render::plain_wrap(host_.warning.empty() ? t.intro : std::string_view{host_.warning}, 608, kBodyScale);
        for (std::size_t i = 0; i < intro.size() && i < 4; ++i) {
            text({16, 48 + static_cast<std::int32_t>(i) * kBodyLine}, intro[i], kBodyScale, kText);
        }
        text({16, 102}, t.list_head, kBodyScale, kDim);
        // The list of copies.
        frame(surface, kList, kPanel, kBorder);
        const Rect inner{kList.x + 2, kList.y + 2, kList.w - 4, kList.h - 4};
        if (view_.entries.empty()) {
            const std::string_view line = view_.searching || !view_.busy.empty() ? t.empty_searching
                                          : view_.search_open                    ? t.empty_stopped
                                                                                 : t.empty_none;
            const std::vector<std::string> lines = render::plain_wrap(line, inner.w - 16, kBodyScale);
            for (std::size_t i = 0; i < lines.size(); ++i) {
                text({inner.x + 8, inner.y + 8 + static_cast<std::int32_t>(i) * kBodyLine}, lines[i], kBodyScale, kDim,
                     &inner);
            }
        }
        for (std::size_t r = 0; r < static_cast<std::size_t>(kRows); ++r) {
            const std::size_t index = first_row_ + r;
            if (index >= view_.entries.size()) {
                break;
            }
            const content::SourceCheck& c = view_.entries[index];
            const EntryRepair no_repair;
            const EntryRepair& repair = index < view_.repair.size() ? view_.repair[index] : no_repair;
            const EntryUpgrade upgrade = upgrade_of(index);
            const Rect row{inner.x, inner.y + static_cast<std::int32_t>(r) * kRowHeight, inner.w, kRowHeight};
            if (index == view_.selected) {
                fb.fill_rect(row, kSelected);
                fb.fill_rect({row.x, row.y, 3, row.h}, kAccent);
            }
            fb.fill_rect({row.x + 10, row.y + 7, 10, 10}, tone_colour(entry_tone(c, repair, upgrade)));
            const std::int32_t room = row.w - 36;
            text({row.x + 28, row.y + 2}, render::plain_ellipsis_middle(c.label, room, kBodyScale), kBodyScale, kText,
                 &row);
            std::string second = entry_status(c, language_, repair, upgrade);
            if (c.readable && !c.detection.edition_label.empty() && c.detection.match != content::Match::unknown) {
                const auto words = language_ == Language::german ? content::UiLanguage::de : content::UiLanguage::en;
                const std::string name = second + " - " + content::edition_name(c.detection.edition_label, words);
                second = render::plain_text_width(name, kBodyScale) <= room
                             ? name
                             : second + " - " + content::short_edition_name(c.detection.edition_label, words);
            }
            text({row.x + 28, row.y + 14}, render::plain_ellipsis_middle(second, room, kBodyScale), kBodyScale, kDim,
                 &row);
        }
        if (checking()) {
            // A thin bar between the list and the explanation: files done, or a moving block while not known yet.
            const Rect bar{16, 249, 608, 8};
            frame(surface, bar, kPanel, kBorder);
            if (view_.total > 0) {
                const std::int32_t w = static_cast<std::int32_t>(
                    (static_cast<std::int64_t>(bar.w - 4) * static_cast<std::int64_t>(view_.done)) /
                    static_cast<std::int64_t>(view_.total));
                fb.fill_rect({bar.x + 2, bar.y + 2, w, bar.h - 4}, kBar);
            } else {
                const std::int32_t span = bar.w - 4 - 60;
                const std::int32_t at = (clock_ * 4) % (2 * span);
                fb.fill_rect({bar.x + 2 + (at < span ? at : 2 * span - at), bar.y + 2, 60, bar.h - 4}, kBar);
            }
        }
    } else if (view_.phase == FlowPhase::importing) {
        // The bar: filled by the files done, or a moving block while the number of files is not known yet.
        const Rect bar{16, 84, 608, 26};
        frame(surface, bar, kPanel, kBorder);
        if (view_.total > 0) {
            const std::int32_t w = static_cast<std::int32_t>(
                (static_cast<std::int64_t>(bar.w - 4) * static_cast<std::int64_t>(view_.done)) /
                static_cast<std::int64_t>(view_.total));
            fb.fill_rect({bar.x + 2, bar.y + 2, w, bar.h - 4}, kBar);
        } else {
            const std::int32_t span = bar.w - 4 - 80;
            const std::int32_t at = (clock_ * 4) % (2 * span);
            fb.fill_rect({bar.x + 2 + (at < span ? at : 2 * span - at), bar.y + 2, 80, bar.h - 4}, kBar);
        }
        if (!view_.busy.empty()) {
            text({16, 52}, render::plain_ellipsis_middle(view_.busy, 608, kBodyScale), kBodyScale, kDim);
        }
    }

    // The explanation in plain words.
    const Rect full = view_.phase == FlowPhase::choose      ? kDetail
                      : view_.phase == FlowPhase::importing ? kProgressBox
                                                            : kPageBox;
    // With the accessibility switches below, the result's box is shorter.
    const Rect box = offers_access() ? Rect{full.x, full.y, full.w, kAccessBox.y - 8 - full.y} : full;
    frame(surface, box, kPanel, kBorder);
    const Rect inner{box.x + 2, box.y + 2, box.w - 4, box.h - 4};
    const std::vector<std::string> lines = detail_lines();
    const std::int32_t capacity = (box.h - 12) / kBodyLine;
    for (std::int32_t i = 0; i < static_cast<std::int32_t>(lines.size()) && i < capacity; ++i) {
        std::string line = lines[static_cast<std::size_t>(i)];
        if (i + 1 == capacity && static_cast<std::int32_t>(lines.size()) > capacity) {
            constexpr std::size_t kRoom = 94;  // letters of a line less the dots
            while (line.size() > kRoom && line.rfind(' ') != std::string::npos) {
                line.erase(line.rfind(' '));
            }
            line += " ...";  // more than the box holds (#1843)
        }
        text({box.x + 8, box.y + 6 + i * kBodyLine}, line, kBodyScale,
             view_.phase == FlowPhase::failed ? kCaution : kText, &inner);
    }

    if (offers_access()) {
        frame(surface, kAccessBox, kPanel, kBorder);
        text({kAccessBox.x + 8, kAccessBox.y + 8},
             language_ == Language::german ? "Barrierefreiheit (Klick oder Ziffer; später in den Einstellungen, F10):"
                                           : "Accessibility (click or digit; later in the settings, F10):",
             kBodyScale, kAccent);
        const bool german = language_ == Language::german;
        const Rect first = access_rect(0);
        const ColourSightChoice& sight = colour_sight_choice(host_.access.sight);
        text({first.x + 20, first.y + 4},
             std::format("0  {}: {}", german ? kColourSightGerman : kColourSightEnglish,
                         german ? sight.german : sight.english),
             kBodyScale, kWhite, &first);
        for (std::size_t i = 0; i < kAccessFlags.size(); ++i) {
            const AccessFlag& f = kAccessFlags[i];
            const Rect row = access_rect(i + 1);
            const Rect mark{row.x, row.y + 2, 11, 11};
            frame(surface, mark, kButton, kBorder);
            if (host_.access.*(f.member)) {
                fb.fill_rect({mark.x + 3, mark.y + 3, 5, 5}, kAccent);
            }
            const std::string label = std::to_string(i + 1) + "  " + std::string{german ? f.german : f.english};
            text({row.x + 20, row.y + 4}, label, kBodyScale, kText, &row);
        }
    }

    // Buttons and the line of keys.
    for (const ShownButton& b : buttons()) {
        const bool hot = hover_ && *hover_ == b.id;
        const bool primary = b.id == ImportButton::import_now || b.id == ImportButton::start;
        frame(surface, b.rect,
              !b.enabled ? kButtonOff
              : hot      ? kButtonHover
                         : kButton,
              primary && b.enabled ? kAccent : kBorder);
        const std::int32_t y = b.rect.y + (b.rect.h - 14) / 2 - 2;  // the capitals (rows 1..7 of the font) are centred
        const std::uint8_t colour = b.enabled ? kWhite : kTextOff;
        const Rect clip{b.rect.x + 2, b.rect.y + 2, b.rect.w - 4, b.rect.h - 4};
        if (b.id == ImportButton::texts) {  // what it chooses in small letters, and its key; the language below
            text({text_x_centred(b.rect, t.texts, 1), b.rect.y + 5}, t.texts, 1, kAccent, &clip);
            text({text_x_centred(b.rect, b.label, 2), b.rect.y + 16}, b.label, 2, colour, &clip);
            continue;
        }
        text({text_x_centred(b.rect, b.label, 2), y}, b.label, 2, colour, &clip);
        // The hot key letter is underlined.
        if (view_.phase == FlowPhase::choose && b.enabled) {
            char key = 0;
            if (b.id == ImportButton::folder) {
                key = t.folder_key;
            } else if (b.id == ImportButton::image) {
                key = t.image_key;
            } else if (b.id == ImportButton::drive) {
                key = t.drive_key;
            } else if (b.id == ImportButton::patch) {
                key = t.patch_key;
            }
            if (key != 0) {
                const std::size_t at = [&] {
                    for (std::size_t i = 0; i < b.label.size(); ++i) {
                        if (lower_key(b.label[i]) == key) {
                            return i;
                        }
                    }
                    return std::string::npos;
                }();
                if (at != std::string::npos) {
                    const std::int32_t x = text_x_centred(b.rect, b.label, 2) + static_cast<std::int32_t>(at) * 12;
                    fb.fill_rect({x, y + 18, 10, 2}, kAccent);
                }
            }
        }
    }
    if (view_.phase == FlowPhase::choose) {
        const std::string_view hint = reopened() ? t.hint_keys_back : t.hint_keys;
        text({text_x_centred({0, 0, 640, 0}, hint, kBodyScale), 404}, hint, kBodyScale, kDim);
    }
}

}  // namespace openmoo2::app
