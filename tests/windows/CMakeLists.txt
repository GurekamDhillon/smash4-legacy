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

option(CHECK_SCHEDULER "Run the synthetic scheduler checks on Windows x64" OFF)
option(CHECK_ROLLBACK "Include synthetic frame logs and rollback comparisons" OFF)
option(CHECK_OS "Include synthetic display, input and storage checks" OFF)
option(CHECK_CORE "Run the standalone OS services fixture" OFF)
if(CHECK_SCHEDULER)
  set(rt "${CMAKE_CURRENT_SOURCE_DIR}/../../runtime")
  set(sched "${CMAKE_CURRENT_SOURCE_DIR}/../sched")
  set(fiber "${CMAKE_CURRENT_BINARY_DIR}/fiber_switch.obj")
  # Match the explicitly selected Clang target, if any.
  set(fiber_target "")
  if(CMAKE_CXX_COMPILER_TARGET)
    set(fiber_target "--target=${CMAKE_CXX_COMPILER_TARGET}")
  endif()
  add_custom_command(OUTPUT "${fiber}"
    COMMAND "${CMAKE_CXX_COMPILER}" ${fiber_target} -c "${rt}/sched/fiber_switch.S" -o "${fiber}"
    DEPENDS "${rt}/sched/fiber_switch.S" VERBATIM)
  add_library(scheduler STATIC
    "${rt}/ppc/ppc_runtime.cpp" "${rt}/ppc/dispatch.cpp"
    "${rt}/sched/scheduler.cpp" "${rt}/sched/sync.cpp" "${fiber}"
    "${rt}/state/save.cpp" "${rt}/platform/pages.cpp")
  target_compile_features(scheduler PUBLIC cxx_std_20)
  target_include_directories(scheduler PUBLIC "${rt}/ppc")
  target_compile_options(scheduler PUBLIC -ffp-contract=off -fno-strict-aliasing)
  add_executable(scheduler_rules "${sched}/rules_test.cpp")
  target_link_libraries(scheduler_rules PRIVATE scheduler)
  if(CHECK_ROLLBACK)
    set(gen "${CMAKE_CURRENT_BINARY_DIR}/gen")
    file(STRINGS "${gen}/sources.txt" fixture_sources)
    list(TRANSFORM fixture_sources PREPEND "${gen}/")
    add_executable(scheduler_replay "${sched}/game_test.cpp" ${fixture_sources})
    target_include_directories(scheduler_replay PRIVATE "${gen}")
    target_link_libraries(scheduler_replay PRIVATE scheduler)
  endif()
  if(CHECK_OS OR CHECK_CORE)
    enable_language(C)
    target_compile_definitions(scheduler PUBLIC S4_CHECK_RETURNS S4_BLOCKS_KEPT=5)
    add_library(system_test STATIC
      "${rt}/os/threads.cpp" "${rt}/os/memory.cpp" "${rt}/os/system.cpp"
      "${rt}/os/files.cpp" "${rt}/os/gx2.cpp" "${rt}/os/pads.cpp"
      "${rt}/os/sound.cpp" "${rt}/os/network.cpp" "${rt}/os/online.cpp" "${rt}/os/misc.cpp"
      "${rt}/gfx/surface.cpp" "${rt}/files/content.cpp" "${rt}/files/disk.cpp"
      "${rt}/../third_party/zstd/zstddeclib.c")
    target_link_libraries(system_test PUBLIC scheduler)
    set(cases "")
    if(CHECK_OS)
      list(APPEND cases screen files)
    endif()
    if(CHECK_CORE)
      list(APPEND cases core)
    endif()
    foreach(case IN LISTS cases)
      set(gen "${CMAKE_CURRENT_BINARY_DIR}/${case}/gen")
      file(STRINGS "${gen}/sources.txt" fixture_sources)
      list(TRANSFORM fixture_sources PREPEND "${gen}/")
      add_executable(${case}_check "${sched}/../os/host.cpp" "${rt}/os/os.cpp" ${fixture_sources})
      target_include_directories(${case}_check PRIVATE "${gen}")
      target_link_libraries(${case}_check PRIVATE system_test)
      if(case STREQUAL "screen")
        add_executable(video_check "${sched}/../os/video_contract.cpp" "${rt}/os/os.cpp" ${fixture_sources})
        target_include_directories(video_check PRIVATE "${gen}")
        target_link_libraries(video_check PRIVATE system_test)
        add_executable(video_group_check "${sched}/../os/video_group.cpp")
      endif()
    endforeach()
  endif()
endif()
