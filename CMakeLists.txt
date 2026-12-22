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
if(ZCSR_RUNTIME_BUILD_PLAYER OR ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
  if(NOT TARGET zcsr_uim)
    # Page manager is only built when this runtime explicitly opts into the
    # settings page. Runtime's default configuration has no page manager source
    # in its build graph at all unless a parent build requested it.
    # 中文：仅当 runtime 显式选择 settings page 时才构建 page manager。runtime 默认配置的 build graph
    # 中完全没有 page manager source，除非父构建请求它。
    if(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
      set(ZCSR_UIM_WITH_PAGE_MANAGER ON
          CACHE BOOL "Build the optional UIM page manager target" FORCE)
    elseif(NOT DEFINED ZCSR_UIM_WITH_PAGE_MANAGER)
      set(ZCSR_UIM_WITH_PAGE_MANAGER OFF
          CACHE BOOL "Build the optional UIM page manager target" FORCE)
    endif()
    add_subdirectory(${ZCSR_UIM_DIR} "${CMAKE_CURRENT_BINARY_DIR}/zcsr_uim")
  endif()
endif()

add_subdirectory(zcsr_task_scheduler)
add_subdirectory(zcsr_frame_loop)
add_subdirectory(zcsr_runtime_shell)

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

if(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
  # Shell-level settings keyboard routing: S/R/Esc/Tab/arrows are queued into
  # the shell's zcsr_input ring, not passed directly to the page handler.
  # 中文：shell 级 settings keyboard routing：S/R/Esc/Tab/箭头排入 shell 的 zcsr_input ring，不直接
  # 传给 page handler。
  add_executable(zcsr_runtime_shell_settings_keys_test tests/test_runtime_shell_settings_keys.c)
  target_compile_definitions(zcsr_runtime_shell_settings_keys_test PRIVATE
      ZCSR_RUNTIME_WITH_SETTINGS_PAGE=1)
  target_link_libraries(zcsr_runtime_shell_settings_keys_test PRIVATE zcsr_runtime_shell)
  add_test(NAME zcsr_runtime_shell_settings_keys COMMAND zcsr_runtime_shell_settings_keys_test)
  set_tests_properties(zcsr_runtime_shell_settings_keys PROPERTIES TIMEOUT 30
      LABELS "module;runtime;fast")
endif()

if(ZCSR_RUNTIME_BUILD_PLAYER)
  add_subdirectory(player)
endif()
