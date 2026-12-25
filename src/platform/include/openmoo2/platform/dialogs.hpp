// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Native "open file" and "choose folder" dialogs (SDL3: Windows common dialogs, xdg-desktop-portal or zenity on
// Linux). Asynchronous: the dialog answers later, possibly on another thread, while the game keeps drawing frames;
// poll take() once per frame. Used by the import screen of the first start (picking a disc image or a game folder).
//
//   openmoo2::platform::FileDialog dialog;
//   dialog.open_file(window, "CD images", "cue;iso;mds;ccd");
//   ... every frame: if (auto chosen = dialog.take()) use(*chosen->path);
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace openmoo2::platform {

class Window;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct DialogAnswer {
    std::optional<std::filesystem::path> path{};  // nullopt: cancelled or failed
    std::string error{};                          // set when the dialog could not be shown
};
// NOLINTEND(readability-redundant-member-init)

// A system dialog to pick a file or a folder, one at a time.
class FileDialog {
public:
    FileDialog();
    FileDialog(const FileDialog&) = delete;
    FileDialog& operator=(const FileDialog&) = delete;
    FileDialog(FileDialog&&) = delete;
    FileDialog& operator=(FileDialog&&) = delete;
    ~FileDialog();

    // `patterns`: extensions without dots, separated by ';' (SDL syntax), e.g. "cue;iso". Ignored while busy().
    void open_file(Window& parent, std::string_view filter_name, std::string_view patterns,
                   const std::filesystem::path& start = {});
    void open_folder(Window& parent, const std::filesystem::path& start = {});
    // A dialog is open and has not answered yet.
    [[nodiscard]] bool busy() const;
    // The answer, once, after the dialog closed.
    [[nodiscard]] std::optional<DialogAnswer> take();

    struct State;  // shared with the SDL callback, which may outlive this object

private:
    std::shared_ptr<State> state_;
};

// A box of the system with an error, for a program that has no window yet (#1093); returns when it is closed. Only
// main() of the game may call it (scripts/ci/check_layers.py): no test and no other program opens one.
void show_error_box(const std::string& title, const std::string& text);

}  // namespace openmoo2::platform
