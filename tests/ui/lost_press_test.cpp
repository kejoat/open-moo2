// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// No screen is left out when the window loses the focus with a mouse button held (#1507): the sources are read for
// every class that remembers a press. It must say how it forgets one, and a test must check it (lost_press.hpp).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string text_of(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(in), {}};
    std::erase(text, '\r');
    return text;
}

std::vector<fs::path> sources(const fs::path& folder) {
    std::vector<fs::path> out;
    for (const auto& entry : fs::recursive_directory_iterator(folder)) {
        const std::string end = entry.path().extension().string();
        if (entry.is_regular_file() && (end == ".hpp" || end == ".cpp")) {
            out.push_back(entry.path());
        }
    }
    std::ranges::sort(out);
    return out;
}

// The text from `at` to the first line that is `end`.
std::string piece(const std::string& text, std::size_t at, std::string_view end) {
    const std::size_t to = text.find(end, at);
    return text.substr(at, to == std::string::npos ? to : to - at);
}

// The word that begins at `at`.
std::string word(const std::string& text, std::size_t at) {
    std::size_t to = at;
    while (to < text.size() && (std::isalnum(static_cast<unsigned char>(text[to])) != 0 || text[to] == '_')) {
        ++to;
    }
    return text.substr(at, to - at);
}

// A line of a class that declares something which remembers a press.
bool remembers(const std::string& line) {
    if (line.find('(') != std::string::npos || line.find("shared_ptr") != std::string::npos ||
        line.find("Sprite") != std::string::npos || !line.starts_with("    ") || line.starts_with("     ")) {
        return false;
    }
    const std::string code = line.substr(0, line.find("//"));
    for (const std::string_view part : {"ButtonRow ",
                                        "ListScroller ",
                                        "BarHold ",
                                        "BoxDrag ",
                                        "MapNavigator ",
                                        "TextEdit ",
                                        "unique_ptr<Screen> current_",
                                        "unique_ptr<Screen> first_",
                                        "unique_ptr<Screen> overlay_",
                                        "held_ ",
                                        "held_{",
                                        "pressed_ ",
                                        "pressed_{",
                                        "pressed_at_",
                                        "holding_ ",
                                        "holding_{",
                                        "sliding_ ",
                                        "drag_ ",
                                        "drag_{",
                                        "press_ "}) {
        if (code.find(part) != std::string::npos && code.find(';') != std::string::npos) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE("every screen that remembers a press says how it forgets one, and a test checks it (#1507)",
          "[ui][screens][lost-press]") {
    const fs::path root{OPENMOO2_SOURCE_DIR};
    std::map<std::string, std::string> bodies;    // class -> its declaration
    std::map<std::string, std::string> handlers;  // class -> its handle()
    for (const char* const module : {"ui", "app"}) {
        for (const fs::path& file : sources(root / "src" / module)) {
            const std::string text = text_of(file);
            for (std::size_t at = text.find("class "); at != std::string::npos; at = text.find("class ", at + 1)) {
                const std::string head = text.substr(at, text.find('\n', at) - at);
                if ((at == 0 || text[at - 1] == '\n') && head.find(": public ") != std::string::npos &&
                    head.ends_with("Screen {")) {
                    bodies[word(text, at + 6)] = piece(text, at, "\n};");
                }
            }
            constexpr std::string_view kHandle = "::handle(const ";
            for (std::size_t at = text.find(kHandle); at != std::string::npos; at = text.find(kHandle, at + 1)) {
                const std::size_t line = text.rfind('\n', at) + 1;
                const std::size_t name = text.rfind(' ', at) + 1;
                if (name > line) {
                    handlers[text.substr(name, at - name)] = piece(text, at, "\n}\n");
                }
            }
        }
    }
    REQUIRE(bodies.size() > 90);
    std::set<std::string> checked;
    for (const fs::path& file : sources(root / "tests")) {
        const std::string text = text_of(file);
        constexpr std::string_view kCheck = "lost_press::check<";
        for (std::size_t at = text.find(kCheck); at != std::string::npos; at = text.find(kCheck, at + 1)) {
            const std::string name = piece(text, at + kCheck.size(), ">");
            const std::size_t space = name.rfind(':');
            checked.insert(space == std::string::npos ? name : name.substr(space + 1));
        }
    }
    std::size_t found = 0;
    for (const auto& [name, body] : bodies) {
        std::string why;
        for (std::size_t at = 0; at < body.size();) {
            const std::size_t end = std::min(body.find('\n', at), body.size());
            const std::string line = body.substr(at, end - at);
            why = why.empty() && remembers(line) ? line : why;
            at = end + 1;
        }
        const auto handler = handlers.find(name);
        if (why.empty() && handler != handlers.end() && handler->second.find("mouse_up") != std::string::npos) {
            why = "handle() acts on the release";
        }
        if (why.empty() && body.find("void other_opens() override { state_.edit.end_drag(); }") != std::string::npos) {
            why = "letters are marked with the button held";
        }
        if (name == "ColonyPopup") {
            CHECK(why == "handle() acts on the release");  // named there, but nothing happens
            continue;
        }
        const bool forgets = body.find("void press_lost()") != std::string::npos;
        if (name == "TurnBattlesScreen") {
            // It passes presses on to the console it shows and keeps none (net_program_test.cpp, "do not wait").
            CHECK((why.empty() && forgets && body.find("console->press_lost();") != std::string::npos));
            continue;
        }
        INFO(name << ": " << why);
        CHECK(forgets == !why.empty());
        if (name != "NoMenuScreen") {  // inside of app.cpp, no test can make it
            CHECK(checked.contains(name) == forgets);
        }
        found += forgets ? 1 : 0;
    }
    CHECK(found > 45);
}
