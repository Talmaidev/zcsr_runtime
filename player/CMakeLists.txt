cmake_minimum_required(VERSION 3.16)
project(zcsr_player LANGUAGES C)

include(GNUInstallDirs)

# Standalone game runtime. It consumes UIM project/page rendering and the
# native runtime host; it never compiles editor chrome, ImGui, or EditorKernel.
# 中文：独立游戏 runtime。它消费 UIM project/page rendering 和 native runtime host；绝不编译 editor
# chrome、ImGui 或 EditorKernel。
add_executable(zcsr_player
    player_main.c
    player_module.c
    player_reload.c)

target_include_directories(zcsr_player PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${ZCSR_ENGINE_DIR}/include
    ${ZCSR_UIM_DIR}/include
    ${ZCSR_UIM_DIR}/integrations/zcsr
    ${ZCSR_UIM_DIR}/zcsr_ui_page_manager/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../zcsr_runtime_shell/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../zcsr_runtime_config/include)

if(MSVC)
  target_compile_options(zcsr_player PRIVATE /experimental:c11atomics)
endif()

# The page container is a base runtime dependency: the player links it whether
# or not the optional settings overlay is enabled. The player still compiles no
# ImGui/editor source and links no editor target.
# 中文：page container 是常开基础依赖：无论可选 settings overlay 是否启用，player 都链接它。
# player 仍不编译 ImGui/editor 源码，也不链接任何 editor 目标。
target_link_libraries(zcsr_player PRIVATE
    zcsr_runtime_shell
    zcsr_runtime_config
    zcsr_uim_project
    zcsr_uim_page_view
    zcsr_uim
    zcsr_ui_page_manager
    zcsr_ui
    zcsr_glrender
    zcsr_platform
    zcsr_core
    zcsr_font
    zcsr_image
    zcsr_input
    zcsr_inputext
    zcsr_camera_3d_ortho
    zcsr_sprite
    zcsr_scene
    zcsr_scene_io
    zcsr_scene_render
    zcsr_scene_submit
    zcsr_assets
    zcsr_viewport)

if(WIN32)
  target_link_libraries(zcsr_player PRIVATE user32 gdi32 opengl32)
endif()

# Place the player at the build root. Multi-config generators append their
# per-config subdirectory automatically; single-config generators
# (Linux/macOS Makefiles/Ninja) keep it at the build root. Do not hard-code
# Debug/Release: a fixed config path breaks the Linux single-config output
# location.
# 中文：把 player 放在 build root。multi-config generator 会自动追加 per-config 子目录；single-config
# generator（Linux/macOS Makefiles/Ninja）保持在 build root。不要硬编码 Debug/Release：固定 config
# filesystem path 会破坏 Linux single-config 输出位置。
set_target_properties(zcsr_player PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

install(TARGETS zcsr_player RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# The player tests open a real native window surface; a headless Linux build
# (ZCSR_LINUX_WINDOW_BACKEND=none, as used by CI) has no native window surface to open,
# so only register them when a window backend is available.
# 中文：player 测试打开真实 native window surface；headless Linux 构建（CI 使用
# ZCSR_LINUX_WINDOW_BACKEND=none）没有可打开的 native window surface，因此仅在 window backend 可用时注册。
set(_zcsr_player_has_surface TRUE)
if(UNIX AND NOT APPLE AND ZCSR_LINUX_WINDOW_BACKEND STREQUAL "none")
  set(_zcsr_player_has_surface FALSE)
endif()
if(_zcsr_player_has_surface)
  add_test(NAME zcsr_player_autoquit
           COMMAND zcsr_player --play
                   "${CMAKE_CURRENT_SOURCE_DIR}/../tests/fixtures/rule_demo.uireproj"
                   autoquit)
  set_tests_properties(zcsr_player_autoquit PROPERTIES
      TIMEOUT 30
      LABELS "module;player;fast"
      RESOURCE_LOCK zcsr_gui_display)

  # Container decode pipeline: UIM extracts the project section, the player decodes
  # the embedded scene with zcsr_scene_io and submits it before the UI page.
  # 中文：容器 decode pipeline：UIM 提取 project section，player 用 zcsr_scene_io decode 内嵌 scene，
  # 并在 UI page 之前提交它。
  add_test(NAME zcsr_player_scene_autoquit
           COMMAND zcsr_player --play
                   "${CMAKE_CURRENT_SOURCE_DIR}/../tests/fixtures/scene_demo.uiproj"
                   autoquit)
  set_tests_properties(zcsr_player_scene_autoquit PROPERTIES
      TIMEOUT 30
      LABELS "module;player;fast"
      PASS_REGULAR_EXPRESSION "window shell ended"
      RESOURCE_LOCK zcsr_gui_display)
endif()
