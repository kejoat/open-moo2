// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The browsing model of the asset viewer: archives -> entries -> one entry shown by an EntryView. Pure logic on an
// indexed 640x480 canvas (no SDL, no window), so everything is unit-tested without a display. The window loop
// (viewer/run.hpp) feeds it key presses and time and presents the canvas.
//
// Keys (F1 shows the same list in the program):
//   Up Down PgUp PgDn Home End   move in lists / scroll        Enter  open        Backspace/Esc  back (Esc leaves at
//   the top) [ ]  previous / next entry                                 H  hide the status line and overlays     Q quit
// and per view (pictures: Left Right frame, Space play, P O palette, E embedded palette part, A frame alone, T
// backdrop, = - zoom, Z auto zoom, 0-9 font palette n, L loop rule; palettes: arrows, C cursor; fonts: Left Right font,
// Up Down style, Tab sample).
//
// Texts (record tables, string tables, diplomacy entries) and sounds (WAV, music) have their own built-in views (issue
// #69); the hook for further entry kinds (issue #54): implement EntryView and register an EntryViewProvider with
// ViewerModel::register_provider(); providers registered later are asked first, the built-in ones follow, the hex dump
// takes everything else.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/audio/audio.hpp"
#include "openmoo2/formats/lbx.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/viewer/catalog.hpp"
#include "openmoo2/viewer/keys.hpp"

namespace openmoo2::viewer {

inline constexpr render::Size kCanvasSize{640, 480};
inline constexpr std::int32_t kStatusHeight = 12;  // one line; long states wrap onto up to kStatusMaxLines lines
inline constexpr std::int32_t kStatusLineHeight = 10;
inline constexpr std::size_t kStatusMaxLines = 3;
inline constexpr std::size_t kStatusLineChars = 78;
inline constexpr std::int32_t kRowHeight = 12;

// Palette indices of the viewer's own colours in the current palette (nearest match), so the menus stay readable on
// top of any picture palette.
struct UiColours {
    std::uint8_t black = 0;
    std::uint8_t white = 1;
    std::uint8_t grey = 2;
    std::uint8_t dark = 3;
    std::uint8_t accent = 4;
    [[nodiscard]] static UiColours nearest_in(const formats::Palette& palette);
};

// The viewer's own palette (black, white, greys, yellow) for list screens.
[[nodiscard]] formats::Palette ui_palette();
// Index of the palette colour closest to (r, g, b) (squared distance; lowest index wins ties).
[[nodiscard]] std::uint8_t nearest_index(const formats::Palette& palette, int r, int g, int b) noexcept;

// What a view draws into. The view sets `palette`; the model adds the status line afterwards.
struct ViewCanvas {
    render::Framebuffer8& canvas;
    formats::Palette& palette;
    std::int32_t height = 480;  // usable height (status line excluded unless hidden)
};

struct EntryContext {
    Catalog& catalog;
    ArchiveHandle archive;
    std::size_t index = 0;
    std::span<const std::uint8_t> bytes{};
    formats::EntryType type = formats::EntryType::other;
    audio::AudioDevice* audio = nullptr;  // never null in a view created by the model (silent by default)
};

class EntryView {
public:
    virtual ~EntryView() = default;
    virtual void draw(ViewCanvas& target) = 0;
    // True if the key was used; unused keys fall through to the model (back, [ ], H, Q).
    virtual bool on_key(KeyPress) { return false; }
    virtual void tick(std::uint32_t /*elapsed_ms*/) {}
    // One line for the status bar (the model prefixes archive and entry).
    [[nodiscard]] virtual std::string status() const = 0;
    // Help lines of this view for the F1 overlay.
    [[nodiscard]] virtual std::vector<std::string> help() const { return {}; }
};

struct EntryViewProvider {
    std::string name{};
    std::function<bool(const EntryContext&)> accepts{};
    std::function<std::unique_ptr<EntryView>(const EntryContext&)> create{};
};

class ViewerModel {
public:
    enum class Level : std::uint8_t { archives, entries, entry };

    explicit ViewerModel(Catalog& catalog);

    void register_provider(EntryViewProvider provider);
    // The device sounds play through; the model starts with a silent one, so nothing is heard unless a program sets a
    // real device. An open entry starts anew. nullptr restores the silent device. The device must outlive the model or
    // be taken back before it goes (DeviceLoan).
    void set_audio(audio::AudioDevice* device);
    [[nodiscard]] audio::AudioDevice& audio() noexcept { return *audio_; }

    // Opens an archive (and an entry) directly, as the command line does; false with `message` set on failure.
    bool open(std::string_view archive, std::optional<std::size_t> entry = std::nullopt);
    // False when the user asked to quit.
    bool on_key(KeyPress key);
    void tick(std::uint32_t elapsed_ms);
    // Draws the whole screen: a 640x480 canvas and its palette.
    void draw(render::Framebuffer8& canvas, formats::Palette& palette);

    [[nodiscard]] bool quit_requested() const noexcept { return quit_; }
    [[nodiscard]] Level level() const noexcept { return level_; }
    [[nodiscard]] std::size_t archive_cursor() const noexcept { return archive_cursor_; }
    [[nodiscard]] std::size_t entry_cursor() const noexcept { return entry_cursor_; }
    [[nodiscard]] const std::string& message() const noexcept { return message_; }
    [[nodiscard]] bool ui_hidden() const noexcept { return hide_ui_; }
    [[nodiscard]] bool help_shown() const noexcept { return show_help_; }
    [[nodiscard]] std::string status_line() const;
    // The status line wrapped to the canvas width (at most kStatusMaxLines lines, never cut mid-line) and the height
    // of the bar that holds it.
    [[nodiscard]] std::vector<std::string> status_lines() const;
    [[nodiscard]] std::int32_t status_height() const;
    // What F1 shows: the general keys, the keys of the list level or of the current view.
    [[nodiscard]] std::vector<std::string> help_lines() const;
    [[nodiscard]] const EntryView* view() const noexcept { return view_.get(); }

private:
    void move_cursor(std::size_t& cursor, std::size_t count, KeyPress key, std::size_t page);
    void enter_archive();
    void enter_entry(std::size_t index);
    void draw_list(ViewCanvas& t);
    void draw_help(ViewCanvas& t);
    [[nodiscard]] std::string entry_line(std::size_t i);

    Catalog& catalog_;
    audio::NullAudioDevice silent_audio_;
    audio::AudioDevice* audio_ = &silent_audio_;
    std::vector<EntryViewProvider> providers_;
    Level level_ = Level::archives;
    std::size_t archive_cursor_ = 0;
    std::size_t entry_cursor_ = 0;
    ArchiveHandle archive_;
    std::unique_ptr<EntryView> view_;
    std::string message_;
    bool quit_ = false;
    bool hide_ui_ = false;
    bool show_help_ = false;
    std::map<std::string, std::string> archive_info_;
};

// Gives a model a sound device and takes it back at the end, for a device that goes before the model.
class DeviceLoan {
public:
    DeviceLoan(ViewerModel& model, audio::AudioDevice* device) : model_(model) { model_.set_audio(device); }
    ~DeviceLoan() { model_.set_audio(nullptr); }
    DeviceLoan(const DeviceLoan&) = delete;
    DeviceLoan& operator=(const DeviceLoan&) = delete;

private:
    ViewerModel& model_;
};

}  // namespace openmoo2::viewer
