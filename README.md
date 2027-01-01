# ZCSR Runtime

Version: 1.0.0.

Runtime is the **runtime host**: the single OS-window, native window surface, input-pump and
main-loop owner for ZCSR products. It links the engine and, when the product
needs it, UIM. A runtime module does not create a second window, native window surface,
renderer or input pump.

This README uses these words with exactly one meaning:

- **runtime host**: the module that owns the one OS window, one native window surface, one
input pump and one main loop.
- **runtime module**: a unit hosted by the runtime host. The editor runs as a
  runtime module; the runtime host and player are not editor products and do
  not depend on the editor.
- **window**: the one OS window owned by the runtime host.
- **native window surface** (`zcsr_surface`): the drawable owned by the runtime host.
- **setting page**: one group of setting rows.
- **setting page container**: the independent owner of setting page instances.
  It stores page identity and visibility. It is not a general page stack and it
  is not a UI document owner.

模块用法见下文；API 细节见对应头文件。

## Modules

| Directory | Responsibility | Public entry |
| --- | --- | --- |
| `zcsr_frame_loop/` | Frame iteration, lazy module init/tick/shutdown, service ordering, optional fixed step (at most 8 substeps per call). | `zcsr_frame_loop.h` |
| `zcsr_task_scheduler/` | Generic worker pool. Non-blocking submit, blocking wait, `parallel_for` with inline fallback if scheduling fails. No render/UI/file knowledge. | `zcsr_task_scheduler.h` |
| `zcsr_runtime_shell/` | The only window/main-loop owner. Hosts a module table, keyboard/pointer/close routing, optional settings overlay, shared native window surface/renderer and task pool. | `zcsr_runtime_shell.h` |
| `player/` | Standalone `zcsr_player` executable. Loads a UIM project and renders pages through UIM; it never compiles editor chrome or ImGui. With no argument it uses the default `project.uireproj` name; a `.uiproj` scene fixture can also be loaded through `--play`. The checked fixtures are `tests/fixtures/rule_demo.uireproj` and `tests/fixtures/scene_demo.uiproj`. | `zcsr_player --play <project.uireproj|project.uiproj>` |
| `tests/` | Runtime-level frame-loop and shell tests. | CTest |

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
shell owns the shared `zcsr_surface` (native window surface) and renderer; read them with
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
silently omit the page-manager CMake target. The real CMake target is
`zcsr_ui_page_manager`; `zcsr_page_manager` is a compatibility alias.

## Build

Requirements: C17. This repository's own `cmake_minimum_required` is 3.16; the
engine subproject it consumes declares 3.21, so an engine-consuming build needs
CMake 3.21 or newer. The top level defaults `ZCSR_ENGINE_DIR` and `ZCSR_UIM_DIR`
to sibling checkouts; override them for another layout.

The exported `zcsr_task_scheduler`, `zcsr_frame_loop` and `zcsr_runtime_shell`
CMake targets depend only on the engine (and Threads). UIM is pulled in privately by
the optional player and settings-page features; it is not part of the exported
CMake target interface.

### Workspace build entry

The canonical way to build a multi-repo checkout is the meta-repo entry script,
run from the workspace root:

```sh
sh tools/zcsr_build.sh --only runtime
```

`--only` accepts `engine`, `UIM`, `runtime`, `editor`, `tools`, or `all`;
`--build-root` and `--config` are optional. The POSIX shell entry reads
`components.json` for the fixed dependency order and defaults to an out-of-tree
build under the system temporary directory. On Linux, macOS, Git Bash, MSYS2,
or WSL, run the same `sh tools/zcsr_build.sh --only runtime` command. The shell
frontend does not add a second build entry point.

A standalone configure points at the dependency source directories with
`ZCSR_ENGINE_DIR` and `ZCSR_UIM_DIR` (defaults are sibling checkouts; see the
dependency note above). The build layout is `<build-root>/<repo>/<preset>`; the
guard default `<build-root>` is `<checkout-parent>/build/zcsr`.

Linux 有窗口的构建需要引擎的 X11/GLX 开发包：

```sh
sudo apt-get install libx11-dev libgl1-mesa-dev
```

缺少窗口开发包时配置回退到 `ZCSR_LINUX_WINDOW_BACKEND=none`，仅构建无窗口库与 headless 测试。

`ZCSR_LINUX_WINDOW_BACKEND=none` and `ZCSR_AUDIO_BACKEND=none` are engine cache
options passed through to the engine subproject; they apply to Linux only.
`none` keeps the library and headless tests building without window or audio
development packages; no GL window is created in that configuration.

Options:

- `ZCSR_RUNTIME_BUILD_PLAYER=ON` (default): builds `zcsr_player`; requires UIM.
  The player autoquit CTest cases open a native window surface: they are not
  registered when `ZCSR_LINUX_WINDOW_BACKEND=none`.
- `ZCSR_RUNTIME_WITH_SETTINGS_PAGE=OFF` (default): no setting page container;
  `ON` adds the settings overlay and forces the UIM `zcsr_ui_page_manager`
  CMake target on; `zcsr_page_manager` is its compatibility alias.
- `ZCSR_ENGINE_DIR`, `ZCSR_UIM_DIR`: source directories for the two dependencies.

## Environment variables

The shell reads the following variables at startup. The two font/asset base
variables are provided by the engine but affect the shell and player directly.

| Variable | Default | Effect |
| --- | --- | --- |
| `ZCSR_SHELL_W`, `ZCSR_SHELL_H` | `1280` × `720` | Startup window client size in pixels. Both must be set and parse as decimal integers; accepted range is width 320–3840 and height 240–2160. An unset or invalid value keeps the default. |
| `ZCSR_FONT_PX` | `16` × DPI scale, clamped to at least `8` | UI font pixel size; decimal integer in `1`–`512`. |
| `ZCSR_FONT_TTF` | system font probe, then the built-in 8×8 font | Engine-provided path to a TTF loaded in place of the system font candidates. |
| `ZCSR_ASSET_DIR` | process working directory | Engine-provided base directory used to resolve relative asset paths. |

## Testing

```sh
ctest --test-dir <build> -C Release --output-on-failure
```

`ctest --test-dir <build> -N` 列出当前配置注册的用例；`player` autoquit 用例需要原生窗口表面，在 `ZCSR_LINUX_WINDOW_BACKEND=none` 下不注册。

## 1.0 Boundaries

- `text` 回调是模块描述符的一部分；shell 将 `zcsr_input_ext_take_text()` 的文本分发给当前模块，文本/IME 行为取决于引擎文本后端。
- 可选设置页由独立 setting page container 持有；runtime 持有宿主窗口与主循环，不持有设置页内容。
- 维护基线：Windows 10+、macOS 15+、Android 13+ (API 33+)、Linux 2026 当前 PC 基线（SteamOS PC 基线同此）。本仓库 1.0 桌面目标不交付 Android backend；Android 属于 ZCSR 平台基线，不是本仓库桌面范围。各系统后端与依赖见引擎仓 `zero-coupling-signal-router/docs/PLATFORM_VERIFICATION.md`。
- Linux 上单配置生成器的 `zcsr_player` 位于 `${CMAKE_BINARY_DIR}/zcsr_player`，多配置生成器位于 `${CMAKE_BINARY_DIR}/Debug/zcsr_player`；editor 工作区可构建并启动 player，但独立 runtime 构建不编译 editor，player 可独立运行。
- 窗口、渲染、输入、输入扩展与音频后端由引擎模块提供，runtime 与 player 通过引擎 CMake target 使用它们。

## Theme configuration and samples

- **主题配置 (`zcsr_runtime_config`)**：解析 `.zcstheme` 并定位主题文件。主题按优先级加载：`--theme <file>` > 用户配置目录 > 项目目录；`.zcstheme` 缺少 `preset=` 时读取 `theme.ini` 的 preset；格式错误的层会被忽略。
- **Player**：`zcsr_player --play <project> [--theme <file>]` 启动项目；加载的主题作为页面 UI 的唯一主题源（`uim_Theme`），用于解析角色颜色。
- **Samples**：`samples/sample_{competitive_3d,anime_open_world,card,tower_defense}.c` 提供示例目标 `zcsr_runtime_sample_<id>`；示例不安装、不链接进 runtime。
- **Template viewer**：`zcsr_runtime_template_viewer` 可预览 combat/anime/card/tower-defense 模板的 Dark/Light 效果，支持 `--dump` 导出帧与 `--click x,y` 模拟点击。

## License

本项目按 GNU Affero General Public License v3.0（AGPL-3.0）授权，完整许可证文本见仓库根目录 `LICENSE`。版权行：Copyright (C) 2026 Talmaidev。
