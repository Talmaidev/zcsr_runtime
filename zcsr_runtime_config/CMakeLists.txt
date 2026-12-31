cmake_minimum_required(VERSION 3.16)

add_library(zcsr_runtime_config STATIC src/runtime_config.c)
target_include_directories(zcsr_runtime_config PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_include_directories(zcsr_runtime_config PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../UIM/include>)
target_compile_features(zcsr_runtime_config PUBLIC c_std_17)

if(BUILD_TESTING OR CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  add_executable(test_runtime_config tests/test_runtime_config.c)
  target_link_libraries(test_runtime_config PRIVATE zcsr_runtime_config)
  add_test(NAME runtime_config COMMAND test_runtime_config)
  set_tests_properties(runtime_config PROPERTIES TIMEOUT 20
      WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
endif()
