cmake_minimum_required(VERSION 3.16)
project(zcsr_runtime_shell LANGUAGES C)

include(GNUInstallDirs)

add_library(zcsr_runtime_shell STATIC src/runtime_shell.c)

option(ZCSR_RUNTIME_WITH_SETTINGS_PAGE
       "Build the optional UIM Page Manager settings overlay into the runtime shell"
       OFF)

target_include_directories(zcsr_runtime_shell PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<BUILD_INTERFACE:${ZCSR_ENGINE_DIR}/include>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../zcsr_frame_loop/include>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../zcsr_task_scheduler/include>
  $<BUILD_INTERFACE:${ZCSR_UIM_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

# The shell owns the Host document-bound RuntimeSession registry, so it links
# the UIM session/document layer. The page container target is a base runtime
# dependency and is linked unconditionally; ZCSR_RUNTIME_WITH_SETTINGS_PAGE
# only gates the optional settings overlay source below.
# 中文：shell 持有 Host 文档绑定 RuntimeSession 注册表，因此链接 UIM session/document 层。
# page container 目标是常开基础依赖；ZCSR_RUNTIME_WITH_SETTINGS_PAGE 只门控下方可选 overlay 源码。
target_link_libraries(zcsr_runtime_shell PUBLIC
    zcsr_frame_loop
    zcsr_task_scheduler
    zcsr_ui
    zcsr_uim_page_view
    zcsr_glrender
    zcsr_platform
    zcsr_input
    zcsr_inputext
    zcsr_audio
    zcsr_audiomix
    zcsr_core
    zcsr_uim
    zcsr_ui_page_manager)

if(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
  target_include_directories(zcsr_runtime_shell PRIVATE
      ${ZCSR_UIM_DIR}/zcsr_ui_page_manager/include)
  target_compile_definitions(zcsr_runtime_shell PRIVATE
      ZCSR_RUNTIME_WITH_SETTINGS_PAGE=1)
endif()

if(MSVC)
  target_compile_options(zcsr_runtime_shell PRIVATE /W4 /WX)
endif()
