cmake_minimum_required(VERSION 3.20)
project(windows_check LANGUAGES CXX)

if(NOT WIN32 OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
   OR NOT CMAKE_CXX_COMPILER_VERSION MATCHES "^23[.]")
  message(FATAL_ERROR "This Windows check requires Clang 23")
endif()

add_executable(toolchain_check smoke.cpp)
target_compile_features(toolchain_check PRIVATE cxx_std_20)
target_compile_options(toolchain_check PRIVATE -ffp-contract=off)
target_link_libraries(toolchain_check PRIVATE kernel32)
