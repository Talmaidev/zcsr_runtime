# ZCSR Runtime

Version: 1.0.0 (internal). The `main` branch is the canonical history; no release tag is currently published.

Runtime is the **runtime host**: the single OS-window, surface, input-pump and
main-loop owner for ZCSR products. It links the engine and, when the product
needs it, UIM. A runtime module does not create a second window, surface,
renderer or input pump.

This README uses these words with exactly one meaning:

- **runtime host**: the module that owns the one OS window, one surface, one
input pump and one main loop.
- **runtime module**: a unit hosted by the runtime host. The editor is a runtime
  module; it is not a host.
- **window**: the one OS window owned by the runtime host.
- **surface**: the drawable owned by the runtime host.
- **setting page**: one group of setting rows.
- **setting page container**: the independent owner of setting page instances.
  It stores page identity and visibility. It is not a general page stack and it
  is not a UI document owner.

This README is the usage overview for every runtime module. Architecture and
API details belong in a module's header comments (and, if a repo adds one,
`docs/`); do not put plans, audits, or one-off reports in the repo.

## Modules

| Directory | Responsibility | Public entry |
| --- | --- | --- |
| `zcsr_frame_loop/` | Frame iteration, lazy module init/tick/shutdown, service ordering, optional fixed step (at most 8 substeps per call). | `zcsr_frame_loop.h` |
| `zcsr_task_scheduler/` | Generic worker pool. Non-blocking submit, blocking wait, `parallel_for` with inline fallback if scheduling fails. No render/UI/file knowledge. | `zcsr_task_scheduler.h` |
| `zcsr_runtime_shell/` | The only window/main-loop owner. Hosts a module table, keyboard/pointer/close routing, optional settings overlay, shared surface/renderer and task pool. | `zcsr_runtime_shell.h` |
| `player/` | Standalone `zcsr_player` executable. Loads a UIM project and renders pages through UIM; it never compiles editor chrome or ImGui. With no argument it uses the default `project.uireproj` name; a `.uiproj` scene fixture can also be loaded through `--play`. The checked fixtures are `tests/fixtures/rule_demo.uireproj` and `tests/fixtures/scene_demo.uiproj`. | `zcsr_player --play <project.uireproj|project.uiproj>` |
| `tests/` | Runtime-level frame-loop and shell tests; player autoquit cases use a window surface and follow the registration condition below. | CTest |

### Frame loop

`zcsr_frame_loop_create(capacity)` creates the loop; add descriptors with
`zcsr_frame_loop_add_module()`. A `service` module ticks on every frame; a
non-service module ticks only while it is the active module. Use
`zcsr_frame_loop_set_active(loop, -1)` for the shell home screen.
`zcsr_frame_loop_set_fixed_step(loop, seconds)` enables fixed-step accumulation;
`0` passes the frame delta through. `zcsr_frame_loop_tick()` initializes modules
lazily and returns false if an init/tick callback fails; the host should stop.
`zcsr_frame_loop_shutdown()` is idempotent and `zcsr_frame_loop_destroy()` also
shuts down initialized modules.

### Task scheduler

`zcsr_task_scheduler_create(worker_count)`; `worker_count <= 0` selects the
implementation default. `zcsr_task_scheduler_submit()` is non-blocking and
returns false when the queue is full. `zcsr_task_scheduler_wait()` must not be
called from a worker. `zcsr_task_scheduler_parallel_for()` splits `[begin,end)`
into `grain` chunks, blocks, and runs any remaining chunk inline if scheduling
fails. The shell creates one pool and exposes it through
`zcsr_runtime_shell_tasks()`.

### Runtime shell

`zcsr_runtime_shell_run(modules, count, argc, argv)` and
`zcsr_runtime_window_run(...)` are the same host contract: one window, one loop.
`zcsr_window_game_run(...)` is the legacy compatibility name. `argv` is forwarded
so `autoquit` can run headless self-tests. A module supplies optional `init`,
`frame`, `shutdown`, `key`, `pointer`, `text` and `close_request` callbacks. The
shell owns the shared `zcsr_surface` and renderer; read them with
`zcsr_runtime_shell_surface()` only while the shell is running.
`close_request` is consulted before the shell accepts an OS close request; false
keeps the window open. `zcsr_runtime_shell_inject_key()` queues a key into the
shell's single input ring for tests; platform backends must use the normal pump.
`zcsr_runtime_shell_request_exit()` asks the shell to exit after the module has
handled its own unsaved-work confirmation.

`ZCSR_RUNTIME_WITH_SETTINGS_PAGE=ON` adds the independent setting page container
overlay and its read-only test hooks. The default is `OFF`, so the default build
has no setting-page dependency and no SETTINGS entry. When the option is ON, the
top level forces `ZCSR_UIM_WITH_PAGE_MANAGER=ON` so a reused CMake cache cannot
silently omit the page-manager target. The real CMake target is
`zcsr_ui_page_manager`; `zcsr_page_manager` is a compatibility alias.

## Build

Requirements: C17. This repository's own `cmake_minimum_required` is 3.16; the
engine subproject it consumes declares 3.21, so an engine-consuming build needs
CMake 3.21 or newer. The top level defaults `ZCSR_ENGINE_DIR` and `ZCSR_UIM_DIR`
to sibling checkouts; override them for another layout.

The exported `zcsr_task_scheduler`, `zcsr_frame_loop` and `zcsr_runtime_shell`
targets depend only on the engine (and Threads). UIM is pulled in privately by
the optional player and settings-page features; it is not part of the exported
target interface.

```bat
cmake -S . -B ..\..\build\zcsr\zcsr_runtime\main -G "Visual Studio 18 2026" -A x64
cmake --build ..\..\build\zcsr\zcsr_runtime\main --config Release
ctest --test-dir ..\..\build\zcsr\zcsr_runtime\main -C Release --output-on-failure
```

Build layout: `<build-root>/<repo>/<preset>`. The guard default `<build-root>` is
`<checkout-parent>/build/zcsr`, so the default tree is
`<checkout-parent>/build/zcsr/<repo>/<preset>`; `<repo>` is `zcsr_runtime` and
`<preset>` is the build label (for example `main` or `settings`).

### Linux headless / CI

The CI workflow builds Release without a window or audio backend, the same way a
headless Linux container or a CI job should:

```bash
cmake -S . -B /path/to/zcsr-runtime-build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=gcc \
  -DZCSR_LINUX_WINDOW_BACKEND=none -DZCSR_AUDIO_BACKEND=none
cmake --build /path/to/zcsr-runtime-build --parallel
ctest --test-dir /path/to/zcsr-runtime-build --output-on-failure
```

`ZCSR_LINUX_WINDOW_BACKEND` and `ZCSR_AUDIO_BACKEND` are engine cache options
passed through to the engine subproject. `none` keeps the library and headless
tests building without window or audio development packages; no GL window is
created in that configuration.

Settings page build:

```bat
cmake -S . -B ..\..\build\zcsr\zcsr_runtime\settings -G "Visual Studio 18 2026" -A x64 ^
  -DZCSR_RUNTIME_WITH_SETTINGS_PAGE=ON
cmake --build ..\..\build\zcsr\zcsr_runtime\settings --config Release
ctest --test-dir ..\..\build\zcsr\zcsr_runtime\settings -C Release --output-on-failure
```

Options:

- `ZCSR_RUNTIME_BUILD_PLAYER=ON` (default): builds `zcsr_player`; requires UIM.
  The player autoquit CTest cases open a window surface: they register when a
  window backend is available, and are left unregistered when
  `ZCSR_LINUX_WINDOW_BACKEND=none`.
- `ZCSR_RUNTIME_WITH_SETTINGS_PAGE=OFF` (default): no setting page container;
  `ON` adds the settings overlay and forces the UIM `zcsr_ui_page_manager`
  target on; `zcsr_page_manager` is its compatibility alias.
- `ZCSR_ENGINE_DIR`, `ZCSR_UIM_DIR`: source directories for the two dependencies.

## Environment variables

The shell reads the following variables at startup. The two font/asset base
variables are provided by the engine but affect the shell and player directly.

| Variable | Default | Effect |
| --- | --- | --- |
| `ZCSR_SHELL_W`, `ZCSR_SHELL_H` | `1280` × `720` | Startup window client size in pixels. Both must be set and parse as decimal integers; accepted range is width 320–3840 and height 240–2160. An unset or invalid value keeps the default. |
| `ZCSR_FONT_PX` | `16` × DPI scale, clamped to at least `8` | UI font pixel size; decimal integer in `1`–`512`. |
| `ZCSR_LAYOUT_PATH` | `settings_layout.txt` (relative to the working directory) | Settings layout override file. Honored only by the settings-page build (`ZCSR_RUNTIME_WITH_SETTINGS_PAGE=ON`); a missing file keeps the formula layout. |
| `ZCSR_FONT_TTF` | system font probe, then the built-in 8×8 font | Engine-provided path to a TTF loaded in place of the system font candidates. |
| `ZCSR_ASSET_DIR` | process working directory | Engine-provided base directory used to resolve relative asset paths. |

## Release 1.0 test boundary

测试由 CTest 提供，当前结果以 `ctest` 输出为准；这些测试验证 runtime host、
frame loop、scheduler、settings key routing 与 player 入口，不是性能基准，
也不建立渲染性能结论。`ctest --test-dir <build> -N` 列出当前配置实际注册的用例；
player autoquit 用例在 headless Linux 配置下不注册。运行当前套件：
`ctest --test-dir <build> -C Release --output-on-failure`。

## Known 1.0 boundaries

- The `text` callback is part of the module descriptor. The 1.0 shell drains
  `zcsr_input_ext_take_text()` and dispatches it to the active module; text/IME
  behavior still depends on the engine text backend and must be tested per
  platform before a product relies on it.
- The optional setting page is owned by the independent setting page container.
  Runtime owns the host window and loop, not setting page content.
- Maintenance baseline: Windows 10+, macOS 15+, Linux 2026 current PC baseline
  (the SteamOS PC baseline is the same). This repository's 1.0 desktop build
  provides no Android backend; Android 13+ (API 33+) belongs to the ZCSR platform
  baseline, not this desktop target. Linux builds the player
  at `${CMAKE_BINARY_DIR}/zcsr_player` for single-config generators and
  `${CMAKE_BINARY_DIR}/Debug/zcsr_player` for multi-config generators; the
  editor's CMake Run entrypoint builds and launches that player from the editor's
  own build tree, while a standalone runtime build never compiles the editor.
  Runtime owns no Cocoa backend: the macOS window, renderer and input backends are
  engine modules (`modules/platform/platform_cocoa.m`,
  `modules/glrender/glrender_cocoa.m`, `modules/input/input_cocoa.m`,
  `modules/inputext/inputext_cocoa.m`, `modules/audio/audio_cocoa.m`); runtime
  and player reuse them through the engine targets.

## License

本项目按 GNU Affero General Public License v3.0（AGPL-3.0）授权，完整许可证文本见仓库根目录 `LICENSE`。版权行：Copyright (C) 2026 Talmaidev。
