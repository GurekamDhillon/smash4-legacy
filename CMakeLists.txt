# The engine, plus the game's code if it has been generated. Needs Clang. See tools/build_game.py, which does it all.
#
#   cmake -S . -B private/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
#         -DS4_GENERATED=<folder recomp.py wrote>
#
# Without S4_GENERATED it builds only the tools that read the player's own .wua.
# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)
project(smash4_legacy LANGUAGES C CXX)

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "This project is built with Clang. Pass -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++")
endif()
set(S4_GENERATED "" CACHE PATH "Folder written by recomp/recomp.py. Made from the game: keep it in private/")
set(S4_REVISION "unknown" CACHE STRING "Commit this was built from, for the frame log")
option(S4_CHECK_RETURNS "Stop at a function that returns to the wrong place. Slower; for finding mistakes" OFF)
option(S4_BOOT_BUILD "Fast first boot build. Compile only generated units without optimization" OFF)
option(S4_SOURCE_SLOTS "Use the checked native scalar slot implementation" OFF)
option(S4_PROFILE_SLICES "Instrument fiber timings for local diagnostics" OFF)
set(S4_PAGE_DIGEST_MODE "FULL" CACHE STRING "State hashes: FULL, VERIFY, CACHED or Windows WATCH / WATCH_VERIFY")
set_property(CACHE S4_PAGE_DIGEST_MODE PROPERTY STRINGS FULL VERIFY CACHED WATCH WATCH_VERIFY)
if(NOT S4_PAGE_DIGEST_MODE MATCHES "^(FULL|VERIFY|CACHED|WATCH|WATCH_VERIFY)$")
  message(FATAL_ERROR "Unknown S4_PAGE_DIGEST_MODE")
endif()
if(S4_PAGE_DIGEST_MODE MATCHES "^WATCH" AND NOT WIN32)
  message(FATAL_ERROR "WATCH modes require Windows write tracking")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(rt "${CMAKE_CURRENT_SOURCE_DIR}/runtime")

# Every player must get the same floats: never fast-math, never fused by the compiler.
set(exact -O3 -ffp-contract=off -fno-strict-aliasing)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
  list(APPEND exact -march=x86-64-v3)
endif()

add_library(zstd_reader STATIC third_party/zstd/zstddeclib.c)
add_library(content STATIC "${rt}/files/content.cpp")
target_link_libraries(content PUBLIC zstd_reader)
# This shared runtime unit sits outside the generated-game target loop.
target_compile_options(content PRIVATE -ffp-contract=off)
add_executable(wua_get tools/wua_get.cpp)
target_link_libraries(wua_get PRIVATE content)
add_executable(content_inventory EXCLUDE_FROM_ALL tools/content_inventory.cpp)   # for tools/local_checks.py
target_link_libraries(content_inventory PRIVATE zstd_reader)
if(WIN32)
  target_link_libraries(wua_get PRIVATE shell32)
  target_link_libraries(content_inventory PRIVATE shell32)
endif()

if(S4_GENERATED)
  file(STRINGS "${S4_GENERATED}/sources.txt" generated)
  list(TRANSFORM generated PREPEND "${S4_GENERATED}/")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${S4_GENERATED}/sources.txt")
  if(S4_SOURCE_SLOTS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(port "${CMAKE_CURRENT_SOURCE_DIR}/sourceport")
    set(overlay "${CMAKE_CURRENT_BINARY_DIR}/sourcepilot")
    set(original "${S4_GENERATED}/code_0002.cpp")
    if(NOT original IN_LIST generated)
      message(FATAL_ERROR "The checked slot unit is missing from this generated program")
    endif()
    add_custom_command(OUTPUT "${overlay}/code_0002.cpp" "${overlay}/compare.cpp"
      COMMAND "${Python3_EXECUTABLE}" "${port}/prepare.py" --generated "${S4_GENERATED}" --out "${overlay}"
      DEPENDS "${original}" "${S4_GENERATED}/report.json" "${port}/prepare.py" VERBATIM)
    list(REMOVE_ITEM generated "${original}")
    list(APPEND generated "${overlay}/code_0002.cpp")
    set_source_files_properties("${overlay}/code_0002.cpp" PROPERTIES INCLUDE_DIRECTORIES "${port}")
    add_executable(source_slot_check EXCLUDE_FROM_ALL "${overlay}/compare.cpp")
    target_include_directories(source_slot_check PRIVATE "${rt}/ppc" "${port}" tests/sourceport)
    target_compile_options(source_slot_check PRIVATE ${exact})
    if(S4_BOOT_BUILD)
      target_compile_options(source_slot_check PRIVATE -O0)
    endif()
    if(S4_CHECK_RETURNS)
      target_compile_definitions(source_slot_check PRIVATE S4_CHECK_RETURNS)
    endif()
    add_custom_command(OUTPUT "${overlay}/passed"
      COMMAND source_slot_check
      COMMAND "${CMAKE_COMMAND}" -E touch "${overlay}/passed"
      DEPENDS source_slot_check VERBATIM)
    add_custom_target(check_source_slots DEPENDS "${overlay}/passed")
  endif()

  set(fiber "${CMAKE_CURRENT_BINARY_DIR}/fiber_switch${CMAKE_CXX_OUTPUT_EXTENSION}")
  add_custom_command(OUTPUT "${fiber}"
    COMMAND "${CMAKE_CXX_COMPILER}" -c "${rt}/sched/fiber_switch.S" -o "${fiber}"
    DEPENDS "${rt}/sched/fiber_switch.S" VERBATIM)
  file(GLOB engine CONFIGURE_DEPENDS "${rt}/os/*.cpp" "${rt}/sched/*.cpp" "${rt}/state/*.cpp" "${rt}/platform/*.cpp"
    "${rt}/ppc/*.cpp" "${rt}/gfx/*.cpp" "${rt}/files/disk.cpp")

  # An object library: a static one of this size is slow to make and serves nothing
  add_library(game_code OBJECT ${generated})
  if(S4_SOURCE_SLOTS)
    add_dependencies(game_code check_source_slots)
  endif()
  add_library(engine OBJECT ${engine} "${rt}/driver/driver.cpp" "${rt}/driver/script.cpp")
  add_executable(headless "${rt}/driver/headless.cpp" "${fiber}" $<TARGET_OBJECTS:engine> $<TARGET_OBJECTS:game_code>)
  # Not part of the usual build: tools/play.py asks for it
  add_executable(play EXCLUDE_FROM_ALL "${rt}/driver/play.cpp" "${fiber}" $<TARGET_OBJECTS:engine> $<TARGET_OBJECTS:game_code>)
  set(programs headless play)
  # Tests that use runtime/driver/driver.h: every tests/rollback/*.cpp is a program of its own
  file(GLOB rollback CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/rollback/*.cpp")
  foreach(source ${rollback})
    get_filename_component(name "${source}" NAME_WE)
    add_executable(${name} "${source}" "${fiber}" $<TARGET_OBJECTS:engine> $<TARGET_OBJECTS:game_code>)
    list(APPEND programs ${name})
  endforeach()
  foreach(t game_code engine ${programs})
    target_include_directories(${t} PRIVATE "${rt}/ppc" "${S4_GENERATED}")
    target_compile_options(${t} PRIVATE ${exact} -Wno-unused-label)
    if(S4_CHECK_RETURNS)
      target_compile_definitions(${t} PRIVATE S4_CHECK_RETURNS)
    endif()
  endforeach()
  string(REPLACE ";" " " shown "${exact}")
  option(S4_LOCAL_HOT_UNITS "Tune five profiled generated units to this CPU for local experiments" OFF)
  if(S4_LOCAL_HOT_UNITS)
    if(S4_BOOT_BUILD OR CMAKE_CROSSCOMPILING OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR
       NOT (CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64" OR
            CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64|X86_64)$"))
      message(FATAL_ERROR "Local CPU comparison requires a native x86-64 optimized build")
    endif()
    # Specific to the current private generator layout. Keep all FP rules
    # and return checks unchanged. Never label this build as portable.
    foreach(unit 0819 0820 0829 0831 0837)
      set(hot "${S4_GENERATED}/code_${unit}.cpp")
      if(NOT hot IN_LIST generated)
        message(FATAL_ERROR "Missing profiled unit ${unit}. Disable S4_LOCAL_HOT_UNITS for other layouts.")
      endif()
      set_property(SOURCE "${hot}" APPEND PROPERTY COMPILE_OPTIONS -march=native)
    endforeach()
    string(APPEND shown " local-hot-units")
    string(APPEND S4_REVISION "-localcpu")
  endif()
  target_compile_definitions(correction_cost PRIVATE
    S4_REVISION="${S4_REVISION}" S4_COST_DIGEST_MODE="${S4_PAGE_DIGEST_MODE}")
  if(S4_PROFILE_SLICES)
    set_property(SOURCE "${rt}/sched/scheduler.cpp" APPEND PROPERTY COMPILE_DEFINITIONS S4_PROFILE_SLICES)
    target_compile_definitions(correction_cost PRIVATE S4_PROFILE_SLICES)
    string(APPEND shown " profiled-slices")
  endif()
  # Change only the state implementation. Rebuilding the generated title
  # would change the experiment and unnecessarily invalidate every unit.
  if(S4_PAGE_DIGEST_MODE MATCHES "^WATCH")
    set_property(SOURCE "${rt}/state/save.cpp" APPEND PROPERTY COMPILE_DEFINITIONS S4_WATCH_PAGE_DIGESTS)
    string(APPEND shown " page-digests-watch")
    if(S4_PAGE_DIGEST_MODE STREQUAL "WATCH_VERIFY")
      set_property(SOURCE "${rt}/state/save.cpp" APPEND PROPERTY COMPILE_DEFINITIONS S4_VERIFY_PAGE_DIGESTS)
      string(APPEND shown "-verify")
    endif()
  elseif(S4_PAGE_DIGEST_MODE STREQUAL "VERIFY")
    set_property(SOURCE "${rt}/state/save.cpp" APPEND PROPERTY COMPILE_DEFINITIONS S4_VERIFY_PAGE_DIGESTS)
    string(APPEND shown " page-digests-verify")
  elseif(S4_PAGE_DIGEST_MODE STREQUAL "CACHED")
    set_property(SOURCE "${rt}/state/save.cpp" APPEND PROPERTY COMPILE_DEFINITIONS S4_CACHE_PAGE_DIGESTS)
    string(APPEND shown " page-digests-cached")
  endif()
  if(S4_SOURCE_SLOTS)
    string(APPEND shown " source-slots")
  endif()
  if(S4_BOOT_BUILD)
    # A first full boot needs every instruction and the real return checks.
    # Keep the system layer optimized and distinguish this from a timing build.
    target_compile_options(game_code PRIVATE -O0)
    target_precompile_headers(game_code PRIVATE "${rt}/ppc/ppc.h")
    string(APPEND shown " generated-code-O0")
  endif()
  if(S4_CHECK_RETURNS)
    string(APPEND shown " -DS4_CHECK_RETURNS")
  endif()
  set_source_files_properties("${rt}/driver/headless.cpp" "tests/rollback/peer_trial.cpp"
    "tests/rollback/rollback_trial.cpp" PROPERTIES COMPILE_DEFINITIONS
    "S4_REVISION=\"${S4_REVISION}\";S4_BUILD=\"clang ${CMAKE_CXX_COMPILER_VERSION} ${shown}\"")
  foreach(t ${programs})
    target_link_libraries(${t} PRIVATE content)
    if(WIN32)
      target_link_libraries(${t} PRIVATE shell32)
    endif()
  endforeach()
endif()
