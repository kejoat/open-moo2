# The look of an old monitor (#307)

Optional effects on the **finished picture**: scanlines, colour stripes, glow, dark corners, a slight curve and a cooler colour tone. Nothing
of the game changes: snapshots (`--snap`, `--snap-at`), the tests and the comparison with the original see the picture
before the effect. Off by default. Offered in Modern on the settings page (group "Old monitor"); in Classic only through
the settings file or `--monitor-look`, because Classic has no settings page.

## Settings

| Key | Values | Meaning |
|---|---|---|
| `monitor_look` | `off` (default), `light`, `strong`, `own` | the preset that is drawn |
| `monitor_scanlines`, `monitor_stripes`, `monitor_glow`, `monitor_corners`, `monitor_curve`, `monitor_tone` | 0..100 | the values of `own` |

| Preset | Scanlines | Stripes | Glow | Corners | Curve | Tone |
|---|---|---|---|---|---|---|
| light | 30 | 0 | 20 | 20 | 0 | 0 |
| strong | 60 | 50 | 50 | 40 | 40 | 0 |

Changing a single value on the settings page makes the look `own`, starting from the values shown. `--monitor-look L`
overrides the file for one run and is not written back.

## How it is drawn

`platform::Window` draws the picture through SDL's `gpu` renderer (Direct3D 12, Vulkan, Metal) with three small
fragment shaders (`src/platform/shaders/monitor_*.frag.hlsl`): curve, scanlines and corners; colour stripes; glow.
They are own code, adapted from the sister project's display effects. The renderer is changed only when the look is
switched on; with the look off the picture is drawn as before.

- Scanlines need a window 2 times the size of the picture, colour stripes 3 times; below that they are left out and
  the settings page says so.
- With the curve on, the mouse is mapped by the same formula (`render::unbend`, whole numbers) before it reaches the
  canvas. The corners outside the curved picture are black and count as outside.
- A film that fills the window ([`videos.md`](videos.md) section 5b) gets the look over the whole window, as if the
  window were the monitor: the lines of a 480 row screen, one curve, black bars included.
- A painted scene of the player's own ([`own-pictures.md`](own-pictures.md)) gets it over the place of the picture, as the
  screens before and after it (`Window::present_scene`): bars stay outside, and a click hits what is seen (#1551).
- No graphics card that can do it, or a shader that does not load: plain picture, a warning in the log and a sentence
  on the settings page. Drawing fails: the same. Frames slower than 45 ms on average (a television with 24 pictures a second needs 41.7) over 90 frames: first without
  colour stripes and curve, then off. It starts again in full with another value of the look, and once the window has
  kept a size with at most three quarters of the pixels for a second (`render::ReducedLook`, #1553).
- `--monitor-look` counts until the player changes the look on the settings page, whatever it is changed to (#1555);
  Cancel makes it count again. As long as it counts, the row "Look" says so: it shows the value of the file.
- **The colour tone** (#3008) is no shader: one rectangle over the finished window multiplies its colours (`SDL_BLENDMODE_MOD`, `Window::draw_tone`), at 100 red by 0.85, green by 0.88 and blue by 1.00;
  below that in even steps. An emulator that imitates a monitor was measured at 0.80, 0.83 and 0.94 (#2993); that holds the darkening by its scanlines, too, which are a value of their own here, so all three are divided by blue. It works with every renderer and window size, over films and painted scenes too, and alone it neither changes
  the renderer nor brings a message. The pictures of F12 and `--window-shot` have it, as the rest of the look.
- Linux needs Vulkan (`sdl3[vulkan]` in `vcpkg.json`; SDL loads the driver at run time).

## The compiled shaders

The build needs no shader compiler: the compiled forms (DXIL, SPIR-V, MSL) are committed under
`src/platform/src/shader_blobs/`. They are the sister project's, compiled with its pinned DirectX Shader Compiler and
SPIRV-Cross; the shader sources differ from the sister project's only in comments. **Changing a shader needs those two
tools**, which this repository does not have: that is an owner decision.

## Tests

`tests/render/monitor_look_test.cpp` (mouse mapping at several window sizes, limits, watchdog),
`tests/platform/monitor_look_test.cpp` and one case of `film_window_test.cpp` (tag `[card]`: real graphics card, window
never shown; skipped in every silent run, also on a PC with a card, so run by hand before a release,
[`release.md`](../release.md#2-everything-else)), the settings tests, `tests/platform/picture_settings_test.cpp` (every pair
of widescreen, picture size, resolution and look: a click lands on the dot one sees; with a look only by hand, `"[monitor]"`).
Pictures of the running program: `openmoo2 --headless --data DIR --load SAVE --monitor-look strong
--window 1920x1440 --window-shot 5 out.png`. Cost per picture: `openmoo2_tests "[monitor-bench]"`.
