# GTA III for the Nokia N-Gage - top-level build.
#
#   With the preset (CMakePresets.json, needs NGAGESDK in the environment):
#     cmake --preset ngage
#     cmake --build out/build/ngage
#   or by hand:
#     cmake -G Ninja -S projects/gta3 -B build-gta3 \
#           -DCMAKE_TOOLCHAIN_FILE=$NGAGESDK/cmake/ngage-toolchain.cmake
#     cmake --build build-gta3
#
# Targets (N-Gage toolchain):
#   gta3_fx        fixed-point core + math layer          (ngage/)
#   gta3_render    geometry front end for NRenderer       (ngage/)
#   gta3fxcheck    on-device self test, E:\gta3fx.txt     (ngage/)
#   gta3_engine    the engine in fixed point (static lib)
#   gta3           the game: engine + skel/ngage + librw + platform layer; data in E:\gta3\
#   gta3nrbench    NRenderer benchmark, E:\gta3nr.txt      (bench/nrenderer)
#
# Without the toolchain file this configures host libraries and tests. The SDL
# benchmark runner is optional. The engine and the PC builds of the game
# (gta3_game_headless; gta3_game with GTA3_HOST_SDL) need -DGTA3_BUILD_ENGINE=ON;
# run them from a baked data folder (tools/ngage/bake/bake_all.py + bake_audio.py).
cmake_minimum_required(VERSION 3.16)

# The engine is C++20; the toolchain's default C++ backend (GCC 2.9x) cannot
# compile it. The toolchain picks the C++ compiler while project() runs, so the
# clang backend must be selected BEFORE project(). Code that derives from
# Symbian classes is compiled with GCC2 per file (ngage_gcc2_sources).
set(NGAGE_CXX_BACKEND clang CACHE STRING "C++ compiler backend: gcc2 or clang" FORCE)

project(gta3 C CXX)

set(GTA3_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")

# Draw-only switches: keep simulation and gameplay indicators running. ON
# (the default) leaves the effect to Options > Performance > Effects in game
# (NgPerf.h); OFF compiles its drawing out, whatever the menu says.
set(GTA3_RENDER_EFFECTS
  CLOUDS REFLECTIONS RAIN GLASS PARTICLES CORONAS SKIDMARKS AMBIENT
  SPECIAL_FX FOG MOTION_BLUR WATER_CANNONS)
foreach(effect IN LISTS GTA3_RENDER_EFFECTS)
  option(GTA3_RENDER_${effect} "Render ${effect} visual effects when Options > Performance > Effects asks for them" ON)
endforeach()

function(gta3_configure_render_effects target)
  foreach(effect IN LISTS GTA3_RENDER_EFFECTS)
    if(NOT GTA3_RENDER_${effect})
      target_compile_definitions(${target} PRIVATE NGAGE_NO_RENDER_${effect})
    endif()
  endforeach()
endfunction()

if(NOT NGAGESDK)
  message(STATUS "gta3: no N-Gage toolchain - configuring host libraries and tests (ngage/)")
  option(GTA3_BUILD_ENGINE "Build gta3_engine (converted engine files)" OFF)
  option(GTA3_AUTOSTART "Test builds: start a new game directly, without the menu" OFF)
  option(GTA3_PERF "Performance counter: frame time breakdown in the trace (the FPS counter is Options > Performance > FPS)" OFF)
  option(GTA3_TRACE "Diagnostic trace (trace.txt and assert.txt in the game folder on the device)" ON)
  option(GTA3_OSD "On-screen debug output: debug text and the build tag in the menu" ON)
  option(GTA3_SKIP_INTRO "Debug builds: a new game fails the intro mission at once and starts where failing it does" OFF)
  option(GTA3_CAM_FOLLOW_BEHIND "The camera swings behind the player on foot and in vehicles (the N-Gage has no right stick to turn it)" ON)
  option(GTA3_CAR_TOPDOWN "Default of Options > Performance > Car camera: TOP-DOWN (vehicles always use the top-down camera)" ON)
  option(GTA3_LIGHTNING "Lightning flashes in thunderstorms (white sky and light, flickering at low frame rates); off: rain and thunder only" OFF)
  set(GTA3_LOGIC_HZ 17 CACHE STRING "Game logic steps per second, drawing in between; 0: logic every frame; minimum 17")
  if(NOT GTA3_LOGIC_HZ MATCHES "^[0-9]+$")
    message(FATAL_ERROR "GTA3_LOGIC_HZ must be 0 or an integer of at least 17")
  elseif(GTA3_LOGIC_HZ GREATER 0 AND GTA3_LOGIC_HZ LESS 17)
    message(FATAL_ERROR "GTA3_LOGIC_HZ must be 0 or at least 17 to keep logic steps within 60 ms")
  endif()
  enable_testing()
  add_subdirectory(ngage)

  if(GTA3_BUILD_ENGINE)
    include(ngage/engine_sources.cmake)
    list(TRANSFORM GTA3_ENGINE_SOURCES PREPEND "${GTA3_ROOT}/")
    add_library(gta3_engine STATIC ${GTA3_ENGINE_SOURCES})
    gta3_configure_render_effects(gta3_engine)
    if(GTA3_PERF)
      target_compile_definitions(gta3_engine PUBLIC NGAGE_PERF)
    endif()
    if(NOT GTA3_TRACE)
      target_compile_definitions(gta3_engine PUBLIC NGAGE_NO_TRACE)
    endif()
    if(NOT GTA3_OSD)
      target_compile_definitions(gta3_engine PUBLIC NGAGE_NO_OSD)
    endif()
    if(GTA3_SKIP_INTRO)
      target_compile_definitions(gta3_engine PRIVATE NGAGE_SKIP_INTRO)
    endif()
    if(GTA3_CAM_FOLLOW_BEHIND)
      target_compile_definitions(gta3_engine PRIVATE NGAGE_CAM_FOLLOW_BEHIND)
    endif()
    if(GTA3_CAR_TOPDOWN)
      target_compile_definitions(gta3_engine PRIVATE NGAGE_CAR_TOPDOWN)
    endif()
    if(NOT GTA3_LIGHTNING)
      target_compile_definitions(gta3_engine PRIVATE NGAGE_NO_LIGHTNING)
    endif()
    if(GTA3_LOGIC_HZ GREATER 0)
      target_compile_definitions(gta3_engine PRIVATE NGAGE_LOGIC_HZ=${GTA3_LOGIC_HZ})
    endif()
    set_target_properties(gta3_engine PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS ON)

    set(_eng "${GTA3_ROOT}/src/liberty")
    target_include_directories(gta3_engine BEFORE PRIVATE
      ${GTA3_ROOT}/src/ngage/math
      ${GTA3_ROOT}/src/ngage/fx)
    target_include_directories(gta3_engine PRIVATE
      ${_eng}/animation ${_eng}/audio ${_eng}/buildings ${_eng}/collision ${_eng}/control
      ${_eng}/core ${_eng}/entities ${_eng}/extras ${_eng}/fakerw ${_eng}/math ${_eng}/modelinfo
      ${_eng}/objects ${_eng}/peds ${_eng}/renderer ${_eng}/rw ${_eng}/save ${_eng}/skel
      ${_eng}/text ${_eng}/vehicles ${_eng}/weapons
      ${GTA3_ROOT}/vendor/librw/src ${GTA3_ROOT}/vendor/librw ${GTA3_ROOT}/vendor/miniLZO
      ${GTA3_ROOT}/src/common ${GTA3_ROOT})
    target_compile_definitions(gta3_engine PRIVATE GTA_NGAGE NGAGE LIBRW RW_NGAGE)
    # gta3_audio: mixer/sound bank and ngaudio.h for audio/sampman_ngage.cpp
    target_link_libraries(gta3_engine PUBLIC gta3_audio gta3_fx)
    target_compile_definitions(gta3_engine PRIVATE GTA_NGAGE_HOST)

    # The game on the PC compatibility layer (same skeleton as the device):
    # gta3_game_headless (NGSHELL_FRAMES/NGSHELL_KEYS/NGSHELL_PPM, NGAUDIO_WAV)
    # and, with GTA3_HOST_SDL, gta3_game in an SDL3 window with sound.
    set(_skel ${_eng}/skel/ngage/ngage.cpp ${_eng}/skel/skeleton.cpp ${_eng}/skel/events.cpp
              ${_eng}/skel/crossplatform.cpp ${GTA3_ROOT}/vendor/miniLZO/minilzo.c
              ${GTA3_ROOT}/src/host/fx_overflow.cpp)
    set(_games gta3_game_headless)
    if(TARGET gta3_host_shell)
      list(APPEND _games gta3_game)
    endif()
    foreach(t ${_games})
      add_executable(${t} ${_skel})
      set_target_properties(${t} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS ON)
      target_include_directories(${t} PRIVATE $<TARGET_PROPERTY:gta3_engine,INCLUDE_DIRECTORIES>)
      target_compile_definitions(${t} PRIVATE $<TARGET_PROPERTY:gta3_engine,COMPILE_DEFINITIONS>)
      target_link_libraries(${t} PRIVATE gta3_engine gta3_librw gta3_host_renderer gta3_audio gta3_render gta3_assets gta3_fx)
      if(GTA3_AUTOSTART)
        target_compile_definitions(${t} PRIVATE NGAGE_AUTOSTART)
      endif()
    endforeach()
    target_link_libraries(gta3_game_headless PRIVATE gta3_host_headless)
    if(TARGET gta3_game)
      target_link_libraries(gta3_game PRIVATE gta3_host_shell gta3_host_audio)
    endif()
  endif()
  return()
endif()

if(CMAKE_CXX_COMPILER MATCHES "g\\+\\+2")
  message(FATAL_ERROR
    "C++ is still being compiled by GCC2 (${CMAKE_CXX_COMPILER}). This build directory was "
    "configured before the clang backend was selected: delete it and configure again.")
endif()

option(GTA3_BUILD_ENGINE     "Build gta3_engine (converted engine files)" ON)
option(GTA3_AUTOSTART        "Test builds: start a new game directly, without the menu" OFF)
option(GTA3_PERF             "Performance counter: frame time breakdown in trace.txt (game folder); the FPS counter is Options > Performance > FPS" OFF)
option(GTA3_TRACE            "Diagnostic trace: trace.txt and assert.txt in the game folder (E:\\System\\Apps\\GTA3)" ON)
option(GTA3_OSD              "On-screen debug output: debug text and the build tag in the menu" ON)
if(GTA3_PERF AND NOT GTA3_TRACE)
  message(STATUS "gta3: GTA3_PERF without GTA3_TRACE - the frame time breakdown is not written")
endif()
option(GTA3_SKIP_INTRO       "Debug builds: a new game fails the intro mission at once and starts where failing it does" OFF)
option(GTA3_CAM_FOLLOW_BEHIND "The camera swings behind the player on foot and in vehicles (the N-Gage has no right stick to turn it)" ON)
option(GTA3_CAR_TOPDOWN       "Default of Options > Performance > Car camera: TOP-DOWN (vehicles always use the top-down camera)" ON)
option(GTA3_LIGHTNING         "Lightning flashes in thunderstorms (white sky and light, flickering at low frame rates); off: rain and thunder only" OFF)
set(GTA3_LOGIC_HZ 17 CACHE STRING "Game logic steps per second, drawing in between; 0: logic every frame; minimum 17")
if(NOT GTA3_LOGIC_HZ MATCHES "^[0-9]+$")
  message(FATAL_ERROR "GTA3_LOGIC_HZ must be 0 or an integer of at least 17")
elseif(GTA3_LOGIC_HZ GREATER 0 AND GTA3_LOGIC_HZ LESS 17)
  message(FATAL_ERROR "GTA3_LOGIC_HZ must be 0 or at least 17 to keep logic steps within 60 ms")
endif()
option(GTA3_BUILD_BENCHMARKS "Build the NRenderer benchmark" ON)

# Fixed-point core, geometry front end, on-device self test
add_subdirectory(ngage)

if(GTA3_BUILD_BENCHMARKS)
  add_subdirectory(bench/nrenderer)
  add_subdirectory(bench/shelltest)
endif()

if(GTA3_BUILD_ENGINE)
  include(ngage/engine_sources.cmake)
  list(TRANSFORM GTA3_ENGINE_SOURCES PREPEND "${GTA3_ROOT}/")
  add_library(gta3_engine STATIC ${GTA3_ENGINE_SOURCES})
  gta3_configure_render_effects(gta3_engine)
  if(GTA3_PERF)
    target_compile_definitions(gta3_engine PUBLIC NGAGE_PERF)
  endif()
  # GTA3_TRACE / GTA3_OSD: release builds without debugging overhead
  if(NOT GTA3_TRACE)
    target_compile_definitions(gta3_engine PUBLIC NGAGE_NO_TRACE)
    target_compile_definitions(gta3_librw PRIVATE NGAGE_NO_TRACE)
  endif()
  if(NOT GTA3_OSD)
    target_compile_definitions(gta3_engine PUBLIC NGAGE_NO_OSD)
  endif()
  if(GTA3_SKIP_INTRO)
    target_compile_definitions(gta3_engine PRIVATE NGAGE_SKIP_INTRO)
  endif()
  if(GTA3_CAM_FOLLOW_BEHIND)
    target_compile_definitions(gta3_engine PRIVATE NGAGE_CAM_FOLLOW_BEHIND)
  endif()
  if(GTA3_CAR_TOPDOWN)
    target_compile_definitions(gta3_engine PRIVATE NGAGE_CAR_TOPDOWN)
  endif()
  if(NOT GTA3_LIGHTNING)
    target_compile_definitions(gta3_engine PRIVATE NGAGE_NO_LIGHTNING)
  endif()
  if(GTA3_LOGIC_HZ GREATER 0)
    target_compile_definitions(gta3_engine PRIVATE NGAGE_LOGIC_HZ=${GTA3_LOGIC_HZ})
  endif()
  set_target_properties(gta3_engine PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS ON)
  target_compile_options(gta3_engine PRIVATE -Wno-deprecated-anon-enum-enum-conversion -Wno-deprecated-enum-float-conversion)

  # Same include set as liberty/common.mk (Dreamcast build), with the N-Gage
  # math layer FIRST so it shadows src/liberty/math (gta3_fx exports it too).
  set(_eng "${GTA3_ROOT}/src/liberty")
  target_include_directories(gta3_engine BEFORE PRIVATE
    ${GTA3_ROOT}/src/ngage/math
    ${GTA3_ROOT}/src/ngage/fx
    # minimal C++ std headers: the toolchain builds C++ with -nostdinc++
    ${GTA3_ROOT}/src/ngage/cxxstd)
  target_include_directories(gta3_engine PRIVATE
    ${_eng}/animation ${_eng}/audio ${_eng}/buildings ${_eng}/collision ${_eng}/control
    ${_eng}/core ${_eng}/entities ${_eng}/extras ${_eng}/fakerw ${_eng}/math ${_eng}/modelinfo
    ${_eng}/objects ${_eng}/peds ${_eng}/renderer ${_eng}/rw ${_eng}/save ${_eng}/skel
    ${_eng}/text ${_eng}/vehicles ${_eng}/weapons
    ${GTA3_ROOT}/vendor/librw/src ${GTA3_ROOT}/vendor/librw ${GTA3_ROOT}/vendor/miniLZO
    ${GTA3_ROOT}/src/common ${GTA3_ROOT})
  target_compile_definitions(gta3_engine PRIVATE GTA_NGAGE NGAGE LIBRW RW_NGAGE)
  # No floats may reach generated code: soft-float promotion is an error, and a
  # run-time float reaching fx::Real is already a compile error (consteval).
  # ARM state for SMULL/UMULL; the driver adds -fno-exceptions/-fno-rtti for C++.
  # -fno-aligned-new: alignas(8) types (CMatrix, CColSphere, ...; from the Dreamcast
  # port) would otherwise need C++17 operator new(size_t, align_val_t), which the
  # device has no library for. The ARM920T needs no more than 4-byte alignment here.
  target_compile_options(gta3_engine PRIVATE -Werror=double-promotion -marm -Os
    "$<$<COMPILE_LANGUAGE:CXX>:-fno-aligned-new;-fmacro-prefix-map=${GTA3_ROOT}/=>")
  # the same semantics as the PC build (type punning, wrapping fixed point)
  target_compile_options(gta3_engine PRIVATE -fno-strict-aliasing -fwrapv)
  if(GTA3_OPT_HOT)
    # per-frame hot paths for speed (see GTA3_OPT_HOT in ngage/CMakeLists.txt)
    set_source_files_properties(
      ${_eng}/collision/Collision.cpp ${_eng}/collision/ColModel.cpp
      ${_eng}/entities/Physical.cpp ${_eng}/core/World.cpp
      ${_eng}/vehicles/Automobile.cpp ${_eng}/vehicles/Vehicle.cpp
      ${_eng}/animation/AnimBlendAssociation.cpp ${_eng}/animation/AnimBlendNode.cpp
      ${_eng}/animation/RpAnimBlend.cpp
      ${_eng}/renderer/Renderer.cpp ${_eng}/rw/VisibilityPlugins.cpp
      PROPERTIES COMPILE_OPTIONS -O2)
  endif()
  # gta3_audio: mixer/sound bank and ngaudio.h for audio/sampman_ngage.cpp
  target_link_libraries(gta3_engine PUBLIC gta3_audio gta3_fx)

  # The game. gta3.sis (launcher/) installs gta3.app and gta3.exe to
  # !:\System\Apps\GTA3\; copy out/ngage-data (bake_all.py + bake_audio.py)
  # into that folder. The skeleton changes to the folder gta3.exe runs from.
  add_executable(gta3
    ${_eng}/skel/ngage/ngage.cpp ${_eng}/skel/skeleton.cpp ${_eng}/skel/events.cpp
    ${_eng}/skel/crossplatform.cpp ${GTA3_ROOT}/vendor/miniLZO/minilzo.c)
  set_target_properties(gta3 PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS ON)
  target_include_directories(gta3 PRIVATE $<TARGET_PROPERTY:gta3_engine,INCLUDE_DIRECTORIES>)
  target_compile_definitions(gta3 PRIVATE $<TARGET_PROPERTY:gta3_engine,COMPILE_DEFINITIONS>)
  target_compile_options(gta3 PRIVATE -marm -Os
    "$<$<COMPILE_LANGUAGE:CXX>:-Werror=double-promotion;-fno-aligned-new;-fmacro-prefix-map=${GTA3_ROOT}/=>")
  target_link_libraries(gta3 PRIVATE gta3_engine gta3_librw gta3_audio gta3_ngaudio gta3_ngshell gta3_nr_target
    gta3_render gta3_assets gta3_fx NRenderer mediaclientaudiostream fbscli bitgdi ws32 cone euser ${EPOC_LIB}/estlib.lib)
  target_link_options(gta3 PRIVATE "SHELL:-s UID1=0x1000007a" "SHELL:-s UID2=0x100039ce" "SHELL:-s UID3=0x10005685")
  if(GTA3_AUTOSTART)
    target_compile_definitions(gta3 PRIVATE NGAGE_AUTOSTART)
  endif()
  ngage_exe(gta3 UID3 0x10005685 STACK 0x10000 HEAP 0x10000 0x900000)

  # gta3.app: the menu entry that starts gta3.exe, and gta3.sis
  add_subdirectory(launcher)
endif()
