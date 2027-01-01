// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// F12 in the Remake (#2819, docs/design/window-pictures.md): a picture of the window as the player sees it, with the
// mouse pointer, as a PNG file. The programs of the system leave out a pointer that the system draws, and that is every
// pointer of the Remake.
#include <cstddef>
#include <ctime>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <vector>

#include "openmoo2/app/options.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::app {

// Where the pictures go, the best place first: the folder OpenMOO2 in the player's pictures, else `screenshots` beside
// the folder of the saves. A test run and a run with --save-dir take only the second one.
struct PictureFolder {
    std::filesystem::path path{};
    bool in_pictures = false;  // of the player
};
[[nodiscard]] std::vector<PictureFolder> window_picture_folders(const Options& options,
                                                                const std::filesystem::path& save_dir);

// A name nobody has yet in `folder`: "OpenMOO2 2026-12-31 23-47-05.png", in the same second with " (2)" and so on.
[[nodiscard]] std::filesystem::path free_picture_name(const std::filesystem::path& folder, std::time_t now);

// Takes one picture after the other. The file is written beside the game, which goes on meanwhile.
class WindowPictures {
public:
    // The pointer to lay over the picture; `at` = where its corner stands in the window. Without a size: none.
    struct Pointer {
        render::Rgba32Image picture{};
        render::Point at{};
    };
    // `file` is empty when it could not be written.
    struct Done {
        std::filesystem::path file{};
        bool in_pictures = false;
    };
    // Hands the next picture that goes to the window to the function (platform::Window::grab_next_frame).
    using Sink = std::function<void(const render::Rgba32Image&)>;
    using Grab = std::function<void(Sink)>;

    WindowPictures() = default;
    WindowPictures(const WindowPictures&) = delete;
    WindowPictures& operator=(const WindowPictures&) = delete;
    WindowPictures(WindowPictures&&) = delete;
    WindowPictures& operator=(WindowPictures&&) = delete;
    ~WindowPictures();  // a picture that is there already still gets its file

    // The player wants one. Pressed again before it is written: one more after it.
    void ask() noexcept { asked_ = true; }
    // One is wanted, and the picture that is drawn now shall be it.
    [[nodiscard]] bool wanted() const noexcept { return asked_ && !box_ && !file_.valid(); }
    void take(const Grab& grab, Pointer pointer, std::vector<PictureFolder> folders);
    // Every round: what became of a picture, once. `wait` = until its file is there (runs without a clock).
    [[nodiscard]] std::optional<Done> done(bool wait);

private:
    struct Box;  // the window's thread puts the picture in
    void write();

    bool asked_ = false;
    std::shared_ptr<Box> box_{};
    std::vector<PictureFolder> folders_{};
    std::future<Done> file_{};
};

}  // namespace openmoo2::app
