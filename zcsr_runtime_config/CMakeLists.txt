cmake_minimum_required(VERSION 3.16)

add_library(zcsr_runtime_config STATIC src/runtime_config.c)
target_include_directories(zcsr_runtime_config PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_include_directories(zcsr_runtime_config PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../UIM/include>)
target_compile_features(zcsr_runtime_config PUBLIC c_std_17)
if(UNIX AND NOT APPLE)
  # The public header pulls in UIM's header-only uim_theme_data.h, whose
  # uim_theme__parse_number calls pow(); libm is not implicit for C consumers
  # on Linux. Propagate it through the library like zcsr_editor_domain does.
  # 中文：公开头文件引入 UIM 头文件内联的 uim_theme_data.h（内部用 pow()），
  # Linux 下 C 消费者不会隐式链接 libm；随库传递 m，与 zcsr_editor_domain 做法一致。
  target_link_libraries(zcsr_runtime_config PUBLIC m)
endif()

if(BUILD_TESTING OR CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  add_executable(test_runtime_config tests/test_runtime_config.c)
  target_link_libraries(test_runtime_config PRIVATE zcsr_runtime_config)
  add_test(NAME runtime_config COMMAND test_runtime_config)
  set_tests_properties(runtime_config PROPERTIES TIMEOUT 20
      WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
endif()
