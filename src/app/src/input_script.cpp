// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/input_script.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <optional>
#include <utility>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/render/framebuffer.hpp"

namespace openmoo2::app {
namespace {

// The words of a line, split at blanks.
std::vector<std::string_view> split_words(std::string_view line) {
    std::vector<std::string_view> words;
    std::size_t i = 0;
    const auto blank = [&](char c) { return c == ' ' || c == '\t' || c == '\r'; };
    while (i < line.size()) {
        while (i < line.size() && blank(line[i])) {
            ++i;
        }
        const std::size_t start = i;
        while (i < line.size() && !blank(line[i])) {
            ++i;
        }
        if (i > start) {
            words.push_back(line.substr(start, i - start));
        }
    }
    return words;
}

// The whole of `text` as a number.
bool parse_int(std::string_view text, std::int64_t& out) {
    const auto* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, out);
    return ec == std::errc{} && ptr == end;
}

// The key names a script may use.
std::optional<ui::Key> named_key(std::string_view name) {
    struct Named {
        std::string_view name;
        ui::Key key;
    };
    static constexpr Named kNames[] = {
        {"escape", ui::Key::escape},
        {"enter", ui::Key::enter},
        {"backspace", ui::Key::backspace},
        {"tab", ui::Key::tab},
        {"space", ui::Key::space},
        {"left", ui::Key::left},
        {"right", ui::Key::right},
        {"up", ui::Key::up},
        {"down", ui::Key::down},
        {"page_up", ui::Key::page_up},
        {"page_down", ui::Key::page_down},
        {"home", ui::Key::home},
        {"end", ui::Key::end},
        {"delete", ui::Key::del},
    };
    for (const Named& n : kNames) {
        if (n.name == name) {
            return n.key;
        }
    }
    return std::nullopt;
}

// Fills `e` from a key name with optional modifier prefixes; returns an error text, empty when fine.
std::string parse_key(std::string_view text, ui::InputEvent& e) {
    e.type = ui::InputEvent::Type::key_down;
    std::string_view name = text;
    for (;;) {
        if (name.starts_with("shift+")) {
            e.shift = true;
            name.remove_prefix(6);
        } else if (name.starts_with("ctrl+")) {
            e.ctrl = true;
            name.remove_prefix(5);
        } else if (name.starts_with("alt+")) {
            e.alt = true;
            name.remove_prefix(4);
        } else {
            break;
        }
    }
    if (const auto key = named_key(name)) {
        e.key = *key;
        return {};
    }
    if (name.size() >= 2 && name.size() <= 3 && name[0] == 'f') {
        std::int64_t n = 0;
        if (parse_int(name.substr(1), n) && n >= 1 && n <= 12) {
            e.key = ui::Key::function;
            e.number = static_cast<std::uint8_t>(n);
            return {};
        }
    }
    if (name.size() == 1 && ((name[0] >= 'a' && name[0] <= 'z') || (name[0] >= '0' && name[0] <= '9') ||
                             std::string_view{"+-<>,./"}.find(name[0]) != std::string_view::npos)) {
        e.key = ui::Key::character;
        e.character = name[0];
        return {};
    }
    // The German keys as the platform reports them (app::key_event): Key::other with the Latin-1 code.
    static constexpr std::pair<std::string_view, int> kGerman[] = {
        {"\xC3\xA4", 0xE4}, {"\xC3\xB6", 0xF6}, {"\xC3\xBC", 0xFC}, {"\xC3\x9F", 0xDF}};
    for (const auto& [utf8, code] : kGerman) {
        if (name == utf8) {
            e.key = ui::Key::other;
            e.character = static_cast<char>(code);
            return {};
        }
    }
    return std::format(
        "unknown key '{}' (a named key, a pad_ key, f1..f12, a lower-case letter, a digit, one of + - < > , . / or an "
        "umlaut)",
        text);
}

// The keys of the number pad by their names in a script; 0 = none of them.
std::uint32_t pad_key_named(std::string_view name) {
    namespace k = platform::keys;
    if (!name.starts_with("pad_")) {
        return 0;
    }
    name.remove_prefix(4);
    if (name.size() == 1 && name[0] >= '0' && name[0] <= '9') {
        return name[0] == '0' ? k::keypad_0 : k::keypad_1 + static_cast<std::uint32_t>(name[0] - '1');
    }
    static constexpr std::pair<std::string_view, std::uint32_t> kNames[] = {
        {"point", k::keypad_point}, {"enter", k::keypad_enter},   {"plus", k::keypad_plus},
        {"minus", k::keypad_minus}, {"divide", k::keypad_divide}, {"multiply", k::keypad_multiply}};
    for (const auto& [text, key] : kNames) {
        if (name == text) {
            return key;
        }
    }
    return 0;
}

// Makes `se` the press of a key of the number pad when `text` names one, with its modifier prefixes.
bool parse_pad_key(std::string_view text, ScriptedEvent& se) {
    std::string_view name = text;
    std::uint8_t mods = 0;
    for (bool more = true; more;) {
        more = false;
        for (const auto& [prefix, bit] : {std::pair{std::string_view{"shift+"}, platform::kModShift},
                                          {std::string_view{"ctrl+"}, platform::kModCtrl},
                                          {std::string_view{"alt+"}, platform::kModAlt}}) {
            if (name.starts_with(prefix)) {
                mods = static_cast<std::uint8_t>(mods | bit);
                name.remove_prefix(prefix.size());
                more = true;
            }
        }
    }
    se.pad_key = pad_key_named(name);
    se.pad_modifiers = mods;
    return se.pad_key != 0;
}

// The characters of the command 'text': UTF-8, or one by its number as U+0023; empty = not readable.
std::vector<std::uint32_t> typed_characters(std::string_view text) {
    std::vector<std::uint32_t> out;
    if (text.starts_with("U+")) {
        std::uint32_t code = 0;
        const auto* end = text.data() + text.size();
        const auto [ptr, ec] = std::from_chars(text.data() + 2, end, code, 16);
        if (ec == std::errc{} && ptr == end && code >= 0x20 && code <= 0x10FFFF) {
            out.push_back(code);
        }
        return out;
    }
    for (std::size_t i = 0; i < text.size();) {
        const auto b = static_cast<std::uint8_t>(text[i]);
        const std::size_t len = b < 0x80 ? 1 : b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 0;
        if (len == 0 || i + len > text.size()) {
            return {};
        }
        std::uint32_t code = len == 1 ? b : b & (0x7FU >> len);
        for (std::size_t k = 1; k < len; ++k) {
            code = (code << 6U) | (static_cast<std::uint8_t>(text[i + k]) & 0x3FU);
        }
        out.push_back(code);
        i += len;
    }
    return out;
}

// A point inside the screen.
std::string parse_point(std::string_view x, std::string_view y, render::Size area, render::Point& out) {
    std::int64_t px = 0;
    std::int64_t py = 0;
    if (!parse_int(x, px) || px < 0 || px >= area.w) {
        return std::format("x must be a whole number 0..{}, got '{}'", area.w - 1, x);
    }
    if (!parse_int(y, py) || py < 0 || py >= area.h) {
        return std::format("y must be a whole number 0..{}, got '{}'", area.h - 1, y);
    }
    out = {static_cast<std::int32_t>(px), static_cast<std::int32_t>(py)};
    return {};
}

}  // namespace

bool InputScript::closes_window() const noexcept {
    return std::ranges::any_of(events, &ScriptedEvent::close_window);
}

bool InputScript::resizes_window() const noexcept {
    return std::ranges::any_of(events, [](const ScriptedEvent& e) { return e.window.w > 0 || e.minimise.has_value(); });
}

// Reads the lines "at <tick> <command> ..."; a click becomes move, press and release.
Expected<InputScript, std::string> parse_input_script(std::string_view text, std::string_view source,
                                                      render::Size area) {
    InputScript script;
    std::size_t line_no = 0;
    bool num_lock = true;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t eol = std::min(text.find('\n', pos), text.size());
        std::string_view line = text.substr(pos, eol - pos);
        pos = eol + 1;
        ++line_no;
        if (const auto hash = line.find('#'); hash != std::string_view::npos) {
            line = line.substr(0, hash);
        }
        const auto w = split_words(line);
        if (w.empty()) {
            continue;
        }
        const auto fail = [&](const std::string& why) {
            return Unexpected{std::format("{}:{}: {}", source, line_no, why)};
        };
        if (w[0] != "at" || w.size() < 3) {
            return fail(std::format("expected 'at <tick> <command> ...', got '{}'", line));
        }
        ScriptedEvent se;
        if (!parse_int(w[1], se.tick) || se.tick < 0) {
            return fail(std::format("tick must be a whole number >= 0, got '{}'", w[1]));
        }
        const std::string_view cmd = w[2];
        std::string err;
        if (cmd == "key") {
            if (w.size() != 4) {
                return fail("'key' takes one key name");
            }
            se.num_lock = num_lock;
            if (!parse_pad_key(w[3], se)) {
                err = parse_key(w[3], se.event);
            }
        } else if (cmd == "hold") {
            std::int64_t ticks = 0;
            if (w.size() != 5 || !parse_int(w[4], ticks) || ticks < 1) {
                return fail("'hold' takes one key name and a number of ticks from 1 on");
            }
            err = parse_key(w[3], se.event);
            se.held = true;
            if (err.empty()) {
                ScriptedEvent end;
                end.tick = se.tick + ticks;
                end.let_go = true;
                script.events.push_back(end);
            }
        } else if (cmd == "text") {
            const std::vector<std::uint32_t> typed =
                w.size() == 4 ? typed_characters(w[3]) : std::vector<std::uint32_t>{};
            if (typed.empty()) {
                return fail("'text' takes characters without a blank between them, or one as U+0023");
            }
            for (const std::uint32_t c : typed) {
                se.character = c;
                script.events.push_back(se);
            }
            continue;
        } else if (cmd == "numlock") {
            if (w.size() != 4 || (w[3] != "on" && w[3] != "off")) {
                return fail("'numlock' takes on or off");
            }
            num_lock = w[3] == "on";
            continue;
        } else if (cmd == "shift") {
            if (w.size() != 4 || (w[3] != "on" && w[3] != "off")) {
                return fail("'shift' takes on or off");
            }
            se.shift = w[3] == "on";
        } else if (cmd == "ctrl") {
            if (w.size() != 4 || (w[3] != "on" && w[3] != "off")) {
                return fail("'ctrl' takes on or off");
            }
            se.ctrl = w[3] == "on";
        } else if (cmd == "minimise") {
            if (w.size() != 4 || (w[3] != "on" && w[3] != "off")) {
                return fail("'minimise' takes on or off");
            }
            se.minimise = w[3] == "on";
        } else if (cmd == "click" || cmd == "press" || cmd == "release" || cmd == "move") {
            const bool with_button = cmd != "move";
            if (w.size() != 5 && !(with_button && w.size() == 6)) {
                return fail(with_button ? std::format("'{}' takes x y and an optional button", cmd)
                                        : std::string{"'move' takes x y"});
            }
            err = parse_point(w[3], w[4], area, se.event.pos);
            if (err.empty() && w.size() == 6) {
                if (w[5] == "left") {
                    se.event.button = ui::MouseButton::left;
                } else if (w[5] == "right") {
                    se.event.button = ui::MouseButton::right;
                } else if (w[5] == "middle") {
                    se.event.button = ui::MouseButton::middle;
                } else {
                    err = std::format("button must be left, right or middle, got '{}'", w[5]);
                }
            }
            se.event.type = ui::InputEvent::Type::mouse_move;
        } else if (cmd == "wheel") {
            if (w.size() != 6) {
                return fail("'wheel' takes x y and the rows (positive = up)");
            }
            err = parse_point(w[3], w[4], area, se.event.pos);
            int rows = 0;
            const auto [ptr, ec] = std::from_chars(w[5].data(), w[5].data() + w[5].size(), rows);
            if (err.empty() &&
                (ec != std::errc{} || ptr != w[5].data() + w[5].size() || rows == 0 || rows < -100 || rows > 100)) {
                err = std::format("wheel rows must be a whole number from -100 to 100 (not 0), got '{}'", w[5]);
            }
            se.event.type = ui::InputEvent::Type::mouse_wheel;
            se.event.button = ui::MouseButton::middle;
            se.event.wheel = rows;
        } else if (cmd == "window_click") {
            if (w.size() != 5) {
                return fail("'window_click' takes x y");
            }
            constexpr std::int32_t kMost = render::kMaxFramebufferSide;
            render::Point at;
            err = parse_point(w[3], w[4], {kMost, kMost}, at);
            se.in_window = at;
        } else if (cmd == "close") {
            if (w.size() != 3) {
                err = "'close' takes nothing more";
            }
            se.close_window = true;
        } else if (cmd == "window") {
            if (w.size() != 5) {
                return fail("'window' takes its width and height");
            }
            std::int64_t width = 0;
            std::int64_t height = 0;
            constexpr std::int64_t kMost = render::kMaxFramebufferSide;
            if (!parse_int(w[3], width) || !parse_int(w[4], height) || width < 320 || height < 240 || width > kMost ||
                height > kMost) {
                err = std::format("the window's size must be 320x240 to {}x{}, got '{}x{}'", kMost, kMost, w[3], w[4]);
            }
            se.window = {static_cast<std::int32_t>(width), static_cast<std::int32_t>(height)};
        } else {
            return fail(std::format(
                "unknown command '{}' (key, hold, text, numlock, shift, ctrl, click, press, release, move, wheel, "
                "window_click, close, window, minimise)",
                cmd));
        }
        if (!err.empty()) {
            return fail(err);
        }
        script.events.push_back(se);
        // Move, press, release in the order a real click produces.
        if (cmd == "click" || cmd == "press") {
            se.event.type = ui::InputEvent::Type::mouse_down;
            script.events.push_back(se);
        }
        if (cmd == "click" || cmd == "release") {
            se.event.type = ui::InputEvent::Type::mouse_up;
            script.events.push_back(se);
        }
    }
    OPENMOO2_LOG_DEBUG("app", "input script '{}': {} events", source, script.events.size());
    std::stable_sort(script.events.begin(), script.events.end(),
                     [](const ScriptedEvent& a, const ScriptedEvent& b) { return a.tick < b.tick; });
    return script;
}

Expected<InputScript, std::string> load_input_script(const std::string& path, render::Size area) {
    constexpr std::uint64_t kMostBytes = 64ULL * 1024 * 1024;
    const auto text = read_file_text(content::from_utf8(path), kMostBytes);
    if (!text) {
        return Unexpected{std::format("cannot read the input script '{}': {}", path, text.error().text())};
    }
    return parse_input_script(*text, path, area);
}

}  // namespace openmoo2::app
