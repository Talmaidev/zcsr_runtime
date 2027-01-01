cmake_minimum_required(VERSION 3.16)

# --- Hard guard: the build tree must live OUTSIDE the source tree ------------
# Same layout guard as zero-coupling-signal-router. CMake 3.16 compatible
# (file(TO_CMAKE_PATH), no cmake_path): in-source / in-repo build directories
# are refused at configure time so the source tree stays free of build output.
#
# Build layout: <build-root>/<repo>/<preset>. The guard default <build-root>
# is <checkout-parent>/build/zcsr, so the default tree is
# <checkout-parent>/build/zcsr/<repo>/<preset>.
# 中文对照：硬性守卫：build tree 必须位于 source tree 之外。与 zero-coupling-signal-router 相同的
# layout guard；兼容 CMake 3.16（file(TO_CMAKE_PATH)，不用 cmake_path）：configure 时拒绝
# in-source/in-repo build 目录，使 source tree 不混入 build output。Build layout 为
# <build-root>/<repo>/<preset>；守卫默认 <build-root> 是 <checkout-parent>/build/zcsr，默认树为
# <checkout-parent>/build/zcsr/<repo>/<preset>.
if(CMAKE_BINARY_DIR)
  file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}" _zcsr_guard_src)
  file(TO_CMAKE_PATH "${CMAKE_BINARY_DIR}" _zcsr_guard_bin)
  if(WIN32)
    string(TOLOWER "${_zcsr_guard_src}" _zcsr_guard_src_cmp)
    string(TOLOWER "${_zcsr_guard_bin}" _zcsr_guard_bin_cmp)
  else()
    set(_zcsr_guard_src_cmp "${_zcsr_guard_src}")
    set(_zcsr_guard_bin_cmp "${_zcsr_guard_bin}")
  endif()
  string(LENGTH "${_zcsr_guard_src_cmp}" _zcsr_guard_src_len)
  string(SUBSTRING "${_zcsr_guard_bin_cmp}" 0 ${_zcsr_guard_src_len}
         _zcsr_guard_bin_head)
  set(_zcsr_guard_in_repo FALSE)
  if(_zcsr_guard_bin_cmp STREQUAL _zcsr_guard_src_cmp)
    set(_zcsr_guard_in_repo TRUE)
  elseif(_zcsr_guard_bin_head STREQUAL _zcsr_guard_src_cmp)
    string(SUBSTRING "${_zcsr_guard_bin_cmp}" ${_zcsr_guard_src_len} 1
           _zcsr_guard_sep)
    if(_zcsr_guard_sep STREQUAL "/" OR _zcsr_guard_sep STREQUAL "\\")
      set(_zcsr_guard_in_repo TRUE)
    endif()
  endif()
  if(_zcsr_guard_in_repo)
    get_filename_component(_zcsr_repo_name "${CMAKE_CURRENT_SOURCE_DIR}" NAME)
    get_filename_component(_zcsr_default_build_root
      "${CMAKE_CURRENT_SOURCE_DIR}/../../build" ABSOLUTE)
    message(FATAL_ERROR
      "In-repo build directory refused by ZCSR build-layout guard.\n"
      "  CMAKE_SOURCE_DIR = ${CMAKE_SOURCE_DIR}\n"
      "  CMAKE_BINARY_DIR = ${CMAKE_BINARY_DIR}\n"
      "\n"
      "Build trees must live outside the source tree; the checkout must stay clean.\n"
      "Use any absolute out-of-tree build directory. The portable default is:\n"
      "  ${_zcsr_default_build_root}/zcsr/${_zcsr_repo_name}/<preset>\n"
      "\n"
      "Example:\n"
      "  cmake -S . -B \"${_zcsr_default_build_root}/zcsr/${_zcsr_repo_name}/win-msvc\"\n"
      "  cmake -S . -B \"${_zcsr_default_build_root}/zcsr/${_zcsr_repo_name}/linux-gcc\"\n"
      "\n"
      "Pass -B explicitly (or set ZCSR_BUILD_ROOT in your own wrapper) to use\n"
      "another out-of-tree root.\n")
  endif()
  unset(_zcsr_repo_name)
  unset(_zcsr_default_build_root)
  unset(_zcsr_guard_src)
  unset(_zcsr_guard_bin)
  unset(_zcsr_guard_src_cmp)
  unset(_zcsr_guard_bin_cmp)
  unset(_zcsr_guard_src_len)
  unset(_zcsr_guard_bin_head)
  unset(_zcsr_guard_sep)
  unset(_zcsr_guard_in_repo)
endif()

project(zcsr_runtime VERSION 1.0.0 LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/utf-8)
endif()

# Runtime is an engine-family library, not part of zcsr core.
# Point these at the real repos; defaults use the engine repo root.
# 中文：Runtime 是 engine-family library，不是 zcsr core 的一部分。把这些指向真实仓库；默认使用
# engine repo root。
set(ZCSR_ENGINE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../zero-coupling-signal-router" CACHE PATH "zcsr engine repo")
set(ZCSR_UIM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../UIM" CACHE PATH "UIM repo")

option(ZCSR_RUNTIME_BUILD_PLAYER "Build the standalone runtime player package" ON)
option(ZCSR_RUNTIME_WITH_SETTINGS_PAGE "Build the independent setting page manager overlay" OFF)

# --- Install / export package -------------------------------------------------

enable_testing()
if(NOT TARGET zcsr_glrender)
  add_subdirectory(${ZCSR_ENGINE_DIR} "${CMAKE_CURRENT_BINARY_DIR}/zcsr_engine")
endif()
# Page Container (UIM zcsr_ui_page_manager) is a base runtime dependency: it is
# always built and linked by the runtime shell and the player. The
# ZCSR_RUNTIME_WITH_SETTINGS_PAGE option only toggles the optional settings
# overlay assembly; it must NOT gate the page container itself
# (DEC-PAGE-CONTAINER-STAY-UIM).
# 中文：Page Container（UIM zcsr_ui_page_manager）是 runtime 基础依赖：始终构建并由 shell/player
# 链接。ZCSR_RUNTIME_WITH_SETTINGS_PAGE 只切换可选 settings overlay 装配，不门控 page container 本身。
set(ZCSR_UIM_WITH_PAGE_MANAGER ON
    CACHE BOOL "Build the UIM page container target" FORCE)
if(NOT TARGET zcsr_uim)
  add_subdirectory(${ZCSR_UIM_DIR} "${CMAKE_CURRENT_BINARY_DIR}/zcsr_uim")
endif()

add_subdirectory(zcsr_task_scheduler)
add_subdirectory(zcsr_frame_loop)
add_subdirectory(zcsr_runtime_shell)
add_subdirectory(zcsr_runtime_config)
# Samples link the zcsr_tools domain packs as adapters. Build the required pack
# targets here from the sibling tools repo when they are not already provided
# by a parent build (tools still never depends on UIM). Tests are not
# registered from tools into runtime's suite.
set(ZCSR_TOOLS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../zcsr_tools" CACHE PATH "zcsr tools repo")
if(NOT DEFINED BUILD_TESTING OR BUILD_TESTING)
  if(NOT TARGET zcsr_card)
    add_library(zcsr_rng STATIC ${ZCSR_TOOLS_DIR}/common/zcsr_rng/src/rng.c)
    target_include_directories(zcsr_rng PUBLIC ${ZCSR_TOOLS_DIR}/common/zcsr_rng/include)
    add_library(zcsr_game_two_dimensional STATIC
      ${ZCSR_TOOLS_DIR}/common/zcsr_game_two_dimensional/src/game_two_dimensional.c)
    target_include_directories(zcsr_game_two_dimensional PUBLIC
      ${ZCSR_TOOLS_DIR}/common/zcsr_game_two_dimensional/include)
    add_library(zcsr_card STATIC ${ZCSR_TOOLS_DIR}/card/zcsr_card/src/card.c)
    target_include_directories(zcsr_card PUBLIC ${ZCSR_TOOLS_DIR}/card/zcsr_card/include)
    target_link_libraries(zcsr_card PUBLIC zcsr_rng)
    add_library(zcsr_competitive_3d STATIC
      ${ZCSR_TOOLS_DIR}/competitive_3d/zcsr_competitive_3d/src/competitive_3d.c)
    target_include_directories(zcsr_competitive_3d PUBLIC
      ${ZCSR_TOOLS_DIR}/competitive_3d/zcsr_competitive_3d/include)
    add_library(zcsr_tower_defense STATIC
      ${ZCSR_TOOLS_DIR}/tower_defense/zcsr_tower_defense/src/tower_defense.c)
    target_include_directories(zcsr_tower_defense PUBLIC
      ${ZCSR_TOOLS_DIR}/tower_defense/zcsr_tower_defense/include)
    target_link_libraries(zcsr_tower_defense PUBLIC zcsr_game_two_dimensional)
    foreach(ow_pack IN ITEMS quest dialogue inventory party interaction)
      add_library(zcsr_open_world_${ow_pack} STATIC
        ${ZCSR_TOOLS_DIR}/open_world/zcsr_open_world_${ow_pack}/src/open_world_${ow_pack}.c)
      target_include_directories(zcsr_open_world_${ow_pack} PUBLIC
        ${ZCSR_TOOLS_DIR}/open_world/zcsr_open_world_${ow_pack}/include)
    endforeach()
  endif()
  add_subdirectory(samples)
endif()

# --- Install / export package -------------------------------------------------
install(TARGETS zcsr_task_scheduler zcsr_frame_loop zcsr_runtime_shell
  EXPORT zcsr_runtimeTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES
  zcsr_task_scheduler/include/zcsr_task_scheduler.h
  zcsr_frame_loop/include/zcsr_frame_loop.h
  zcsr_runtime_shell/include/zcsr_runtime_shell.h
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT zcsr_runtimeTargets
  FILE zcsr_runtimeTargets.cmake
  NAMESPACE zcsr::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/zcsr_runtime)
configure_package_config_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/zcsr_runtimeConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/zcsr_runtimeConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/zcsr_runtime)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/zcsr_runtimeConfigVersion.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/zcsr_runtimeConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/zcsr_runtimeConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/zcsr_runtime)

add_executable(zcsr_runtime_core_test tests/test_frame_loop.c)
target_link_libraries(zcsr_runtime_core_test PRIVATE zcsr_frame_loop zcsr_task_scheduler)
add_test(NAME zcsr_runtime_core_test COMMAND zcsr_runtime_core_test)
set_tests_properties(zcsr_runtime_core_test PROPERTIES
    LABELS "module;runtime;fast")

add_executable(zcsr_runtime_shell_autoquit_test tests/test_runtime_shell_autoquit.c)
target_link_libraries(zcsr_runtime_shell_autoquit_test PRIVATE zcsr_runtime_shell)
add_test(NAME zcsr_runtime_shell_autoquit COMMAND zcsr_runtime_shell_autoquit_test)
set_tests_properties(zcsr_runtime_shell_autoquit PROPERTIES TIMEOUT 30
    LABELS "module;runtime;fast")

# Headless Host session registry test: no window/GL surface required.
# 中文：无头 Host session 注册表测试：不需要窗口/GL 表面。
add_executable(zcsr_runtime_shell_sessions_test tests/test_runtime_shell_sessions.c)
target_link_libraries(zcsr_runtime_shell_sessions_test PRIVATE zcsr_runtime_shell)
add_test(NAME zcsr_runtime_shell_sessions COMMAND zcsr_runtime_shell_sessions_test)
set_tests_properties(zcsr_runtime_shell_sessions PROPERTIES TIMEOUT 30
    LABELS "module;runtime;fast")

# Headless layout I/O + DPI supply test: unified revision round-trip, view DPI
# supply at 125%/150%, input point/delta scaling. No window/GL surface.
# 中文：无头布局 I/O 与 DPI 供给测试：统一修订值往返、视图 125%/150% DPI 供给、输入点位/位移
# 换算；不需要窗口/GL 表面。
# Headless hot-reload transaction: atomic commit CONFLICT / ACCEPTED / REJECTED,
# revision guard, retire-release drain, and the external-reload flag.
# 中文：无头热重载事务：原子提交 CONFLICT/ACCEPTED/REJECTED、revision 校验、退役释放排空与
# 外部重载通知标志。
add_executable(zcsr_runtime_shell_reload_test tests/test_runtime_shell_reload.c)
target_link_libraries(zcsr_runtime_shell_reload_test PRIVATE
    zcsr_runtime_shell zcsr_uim_project zcsr_uim_page_view zcsr_uim zcsr_assets)
add_test(NAME zcsr_runtime_shell_reload COMMAND zcsr_runtime_shell_reload_test)
set_tests_properties(zcsr_runtime_shell_reload PROPERTIES TIMEOUT 30
    LABELS "module;runtime;fast")

add_executable(zcsr_runtime_layout_io_test tests/test_runtime_layout_io.c)
target_link_libraries(zcsr_runtime_layout_io_test PRIVATE
    zcsr_uim_project zcsr_uim_page_view zcsr_uim zcsr_assets)
add_test(NAME zcsr_runtime_layout_io COMMAND zcsr_runtime_layout_io_test)
set_tests_properties(zcsr_runtime_layout_io PROPERTIES TIMEOUT 30
    LABELS "module;runtime;fast")

# Headless on-disk hot-reload end-to-end: atomic commit revision guard, in-place
# swap, retire-release drain, view retired queue OK.
# 中文：无头写盘热重载端到端：原子提交 revision 校验、就地换绑、退役释放排空、视图退役队列 OK。
add_executable(zcsr_runtime_rebind_e2e_test tests/test_runtime_rebind_e2e.c)
target_link_libraries(zcsr_runtime_rebind_e2e_test PRIVATE
    zcsr_runtime_shell zcsr_uim_project zcsr_uim_page_view zcsr_uim zcsr_assets)
add_test(NAME zcsr_runtime_rebind_e2e COMMAND zcsr_runtime_rebind_e2e_test)
set_tests_properties(zcsr_runtime_rebind_e2e PROPERTIES TIMEOUT 30
    LABELS "module;runtime;fast")

# Headless reload controller guards: invalid fixture keeps old document, watcher
# debounce/dedup/rescan, valid v2 in-place commit. 中文：无头重载控制器守卫：非法档保旧、
# 监视防抖/去重/重扫、合法 v2 就地提交。
add_executable(zcsr_runtime_reload_guards_test tests/test_runtime_reload_guards.c
    ${CMAKE_CURRENT_SOURCE_DIR}/player/player_reload.c)
target_include_directories(zcsr_runtime_reload_guards_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/player)
target_link_libraries(zcsr_runtime_reload_guards_test PRIVATE
    zcsr_runtime_shell zcsr_uim_project zcsr_uim_page_view zcsr_uim zcsr_assets)
add_test(NAME zcsr_runtime_reload_guards COMMAND zcsr_runtime_reload_guards_test)
set_tests_properties(zcsr_runtime_reload_guards PROPERTIES TIMEOUT 30
    LABELS "module;runtime;fast")

# Headless view retired-texture fence seam: fence-ordered one-shot release, pending
# count monotonic, repeated drain no repeat. 中文：无头视图退役纹理 fence seam：按 fence 顺序一次性
# 释放、计数单调、重复 drain 不重复释放。
add_executable(zcsr_runtime_view_retired_test tests/test_runtime_view_retired.c)
target_link_libraries(zcsr_runtime_view_retired_test PRIVATE
    zcsr_uim_page_view zcsr_uim zcsr_assets)
add_test(NAME zcsr_runtime_view_retired COMMAND zcsr_runtime_view_retired_test)
set_tests_properties(zcsr_runtime_view_retired PROPERTIES TIMEOUT 30
    LABELS "module;runtime;fast")

if(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
  # Shell-level v2 document-driven settings overlay routing: S/R/Esc/Tab/arrows
  # are queued into the shell's zcsr_input ring, and the Apply stage dispatches
  # through the real on_apply callback to the engine APIs.
  # 中文：shell 级 v2 文档驱动设置 overlay 路由：S/R/Esc/Tab/箭头排入 shell 的 zcsr_input ring，
  # Apply 阶段经真实 on_apply 回调分派到 engine API。
  add_executable(zcsr_runtime_shell_settings_v2_test tests/test_runtime_shell_settings_v2.c)
  target_compile_definitions(zcsr_runtime_shell_settings_v2_test PRIVATE
      ZCSR_RUNTIME_WITH_SETTINGS_PAGE=1)
  target_link_libraries(zcsr_runtime_shell_settings_v2_test PRIVATE zcsr_runtime_shell)
  add_test(NAME zcsr_runtime_shell_settings_v2 COMMAND zcsr_runtime_shell_settings_v2_test)
  set_tests_properties(zcsr_runtime_shell_settings_v2 PROPERTIES TIMEOUT 30
      LABELS "module;runtime;fast")
endif()

if(ZCSR_RUNTIME_BUILD_PLAYER)
  add_subdirectory(player)
  # Guard: the page container is a base runtime dependency and is always linked,
  # even when the optional settings overlay is OFF. Fail configure if the link
  # ever drops out (DEC-PAGE-CONTAINER-STAY-UIM).
  # 中文：守卫：page container 是 runtime 基础依赖，可选 settings overlay OFF 时也始终链接；
  # 链接一旦退出则配置期失败。
  get_target_property(_zcsr_player_link_libs zcsr_player LINK_LIBRARIES)
  if(NOT _zcsr_player_link_libs MATCHES "zcsr_ui_page_manager")
    message(FATAL_ERROR
      "zcsr_player must link the zcsr_ui_page_manager base runtime dependency")
  endif()
endif()
