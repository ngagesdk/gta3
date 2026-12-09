# GTA III for the Nokia N-Gage.
#
#   cmake -G Ninja -S projects/gta3/ngage -B build-gta3 \
#         -DCMAKE_TOOLCHAIN_FILE=$NGAGESDK/cmake/ngage-toolchain.cmake
#   cmake --build build-gta3
#
# Targets
#   gta3_fx      fixed-point core + math layer (static lib, integer only)
#   gta3_render  geometry front end for CNRenderer (transform/cull/clip/project)
#   gta3_assets  baked N-Gage asset readers (tools/ngage/bake formats)
#   gta3_audio   sound core: IMA ADPCM, mixer, on-demand sound bank
#   gta3_ngaudio audio output on CMdaAudioOutputStream (device only)
#   gta3_ngshell application shell: window, keys, active-scheduler frames (device only)
#   gta3_librw   librw in fixed point + the N-Gage backend (RW_NGAGE)
#   gta3_nr_target  rd::RasterTarget on CNRenderer (device only)
#   gta3fxcheck  on-device self test/benchmark, writes E:\gta3fx.txt
#   gta3_rw_preview  PC: baked DFF/TXD through librw + backend -> PPM
#   gta3_host    PC SDL benchmark scene (not the game)
#   gta3         the game (NGAGE_GTA3_GAME=ON; needs the ported librw)
cmake_minimum_required(VERSION 3.16)

# The engine is C++20; GCC 2.9x (the toolchain's default C++ backend) cannot
# compile it. The toolchain picks the C++ compiler while project() runs, so
# the backend must be chosen BEFORE project(). Only code that derives from
# Symbian classes stays on GCC2 (ngage_gcc2_sources).
set(NGAGE_CXX_BACKEND clang CACHE STRING "C++ compiler backend: gcc2 or clang" FORCE)

project(gta3_ngage C CXX)

if(NGAGESDK AND CMAKE_CXX_COMPILER MATCHES "g\\+\\+2")
  message(FATAL_ERROR
    "C++ is still being compiled by GCC2 (${CMAKE_CXX_COMPILER}). This build "
    "directory was configured before the clang backend was selected: delete it "
    "(or at least CMakeCache.txt and CMakeFiles/) and configure again.")
endif()

set(GTA3_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
option(NGAGE_GTA3_GAME "Build the game target (requires the fixed-point librw port)" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# No floats anywhere: any soft-float promotion is an error, as is a
# run-time float reaching fx::Real (consteval constructor).
if(MSVC)
  set(GTA3_FX_FLAGS)
else()
  set(GTA3_FX_FLAGS -Werror=double-promotion -fno-exceptions -fno-rtti -fno-threadsafe-statics)
endif()
if(NGAGESDK)
  list(APPEND GTA3_FX_FLAGS -marm -Os)   # ARM state for SMULL/UMULL; the driver already sets armv4t/arm920t
  # The same semantics as the PC build: the GTA code type-puns and lets
  # fixed-point values wrap; clang's optimiser may assume neither happens.
  list(APPEND GTA3_FX_FLAGS -fno-strict-aliasing -fwrapv)
endif()
# Hot code built for speed: -Os keeps clang from inlining the fixed-point
# operators on ARM, so maths, transform/clip and drawing pay a call per
# multiply. Placed after GTA3_FX_FLAGS, -O2 overrides -Os. The top-level
# CMakeLists.txt applies the same to the engine's collision, physics and
# animation files.
option(GTA3_OPT_HOT "-O2 for the hot code (fixed-point maths, renderer, collision, physics)" ON)
set(GTA3_HOT_FLAGS)
if(NGAGESDK AND GTA3_OPT_HOT)
  set(GTA3_HOT_FLAGS -O2)
endif()

add_library(gta3_fx STATIC
  ${GTA3_ROOT}/src/ngage/fx/fx_math.cpp
  ${GTA3_ROOT}/src/ngage/fx/fx_scan.cpp
  ${GTA3_ROOT}/src/ngage/fx/fx_luts.cpp
  ${GTA3_ROOT}/src/ngage/math/Vector.cpp
  ${GTA3_ROOT}/src/ngage/math/Matrix.cpp
  ${GTA3_ROOT}/src/ngage/math/Quaternion.cpp
  # RwMatrix fallbacks without librw (the game links librw's; see rwfx_types.h)
  ${GTA3_ROOT}/src/ngage/math/rwfx_plain.cpp
  # snprintf/vsnprintf for the device (ESTLIB has none); ng_ names on the PC for the test
  ${GTA3_ROOT}/src/ngage/platform/ngstdio.c)
# src/ngage/math must come BEFORE src/liberty/math so it shadows the
# original maths.h/Vector.h/Matrix.h/... for every engine translation unit.
target_include_directories(gta3_fx PUBLIC
  ${GTA3_ROOT}/src/ngage/math
  ${GTA3_ROOT}/src/ngage/fx
  ${GTA3_ROOT}/src/ngage/platform)
target_compile_options(gta3_fx PRIVATE ${GTA3_FX_FLAGS} ${GTA3_HOT_FLAGS})
target_compile_definitions(gta3_fx PUBLIC NGAGE GTA_NGAGE)

# Geometry front end for CNRenderer: transform, cull, clip, project (integer only).
# soft_raster.cpp: the game's own triangle rasteriser (replaces CNRenderer's
# drawing with GTA3_SOFT_RASTER), soft_span_arm.cpp its ARM span loops.
add_library(gta3_render STATIC ${GTA3_ROOT}/src/ngage/render/fx_render.cpp ${GTA3_ROOT}/src/ngage/render/nr_target.cpp
  ${GTA3_ROOT}/src/ngage/render/soft_raster.cpp ${GTA3_ROOT}/src/ngage/render/soft_span_arm.cpp)
target_include_directories(gta3_render PUBLIC ${GTA3_ROOT}/src/ngage/render)
target_link_libraries(gta3_render PUBLIC gta3_fx)
target_compile_options(gta3_render PRIVATE ${GTA3_FX_FLAGS} ${GTA3_HOT_FLAGS})
if(NGAGESDK)
  # the per-pixel and per-triangle loops: always for speed, whatever GTA3_OPT_HOT says
  set_source_files_properties(${GTA3_ROOT}/src/ngage/render/soft_raster.cpp PROPERTIES COMPILE_OPTIONS -O2)
endif()
option(GTA3_SOFT_RASTER "Draw with the game's own rasteriser (soft_raster.cpp) instead of CNRenderer" ON)

# Readers for the baked N-Gage asset formats (src/ngage/assets/ngasset.h):
# used by the librw backend on the device and by the host tools and tests.
add_library(gta3_assets STATIC ${GTA3_ROOT}/src/ngage/assets/ngasset_read.cpp)
target_include_directories(gta3_assets PUBLIC ${GTA3_ROOT}/src/ngage/assets)
target_compile_options(gta3_assets PRIVATE ${GTA3_FX_FLAGS})

# Sound core (integer only): IMA ADPCM codec, mixer, on-demand sound bank.
# Used by src/liberty/audio/sampman_ngage.cpp on the device and the PC.
add_library(gta3_audio STATIC
  ${GTA3_ROOT}/src/ngage/audio/ima_adpcm.cpp
  ${GTA3_ROOT}/src/ngage/audio/mixer.cpp
  ${GTA3_ROOT}/src/ngage/audio/sfx_cache.cpp)
target_include_directories(gta3_audio PUBLIC ${GTA3_ROOT}/src/ngage/audio ${GTA3_ROOT}/src/ngage/assets)
target_compile_options(gta3_audio PRIVATE ${GTA3_FX_FLAGS})

# librw in fixed point (float32 = fx::Real) with the N-Gage backend
# (vendor/librw/src/ngage/rwngage.cpp): native texture/geometry/skin readers on
# gta3_assets, drawing through gta3_render into an rd::RasterTarget
# (src/ngage/render/nr_target.h). The same library on the device and the PC.
file(GLOB GTA3_LIBRW_SOURCES ${GTA3_ROOT}/vendor/librw/src/*.cpp)
list(FILTER GTA3_LIBRW_SOURCES EXCLUDE REGEX "/(png|bmp|tga|fontchange)\\.cpp$")
add_library(gta3_librw STATIC ${GTA3_LIBRW_SOURCES} ${GTA3_ROOT}/vendor/librw/src/ngage/rwngage.cpp)
# fakerw/rwcore.h: rwfx_types.h takes RwV3d/RwMatrix from librw when LIBRW is set
target_include_directories(gta3_librw PUBLIC
  ${GTA3_ROOT}/vendor/librw ${GTA3_ROOT}/vendor/librw/src ${GTA3_ROOT}/src/liberty/fakerw)
target_compile_definitions(gta3_librw PUBLIC LIBRW RW_NGAGE)
# The 3D scene rasterised at half height (176x104) and each line doubled before
# the HUD is drawn (rwngage.cpp, ngage_scene_begin/end): about half the fill cost
# of the world, at half the vertical resolution.
option(GTA3_LINE_DOUBLE "Render the 3D scene at half height and double each line" ON)
if(GTA3_LINE_DOUBLE)
  target_compile_definitions(gta3_librw PRIVATE NGAGE_LINE_DOUBLE)
endif()
if(NGAGESDK)
  # minimal C++ std headers: the toolchain builds C++ with -nostdinc++
  target_include_directories(gta3_librw BEFORE PRIVATE ${GTA3_ROOT}/src/ngage/cxxstd)
  # __FILE__ in error messages relative to the project (not the build machine's paths)
  target_compile_options(gta3_librw PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-fmacro-prefix-map=${GTA3_ROOT}/=>")
endif()
target_link_libraries(gta3_librw PUBLIC gta3_render gta3_assets gta3_fx)
target_compile_options(gta3_librw PRIVATE ${GTA3_FX_FLAGS})
if(GTA3_HOT_FLAGS)
  # the backend's per-mesh drawing and skinning
  set_source_files_properties(${GTA3_ROOT}/vendor/librw/src/ngage/rwngage.cpp PROPERTIES COMPILE_OPTIONS "${GTA3_HOT_FLAGS}")
endif()
if(NOT MSVC)
  # librw combines allocation hints and plugin ids (MEMDUR_* | ID_*, two enums) by
  # design in every allocation; C++20 deprecates enum|enum arithmetic
  target_compile_options(gta3_librw PRIVATE -Wno-deprecated-enum-enum-conversion)
endif()

# Device builds regenerate the LUTs; host builds use the checked-in source so
# local changes to it are not overwritten by an ordinary host build.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND AND NGAGESDK)
  add_custom_command(
    OUTPUT ${GTA3_ROOT}/src/ngage/fx/fx_luts.cpp
    COMMAND ${Python3_EXECUTABLE} ${GTA3_ROOT}/tools/ngage/gen_fx_luts.py ${GTA3_ROOT}/src/ngage/fx/fx_luts.cpp
    DEPENDS ${GTA3_ROOT}/tools/ngage/gen_fx_luts.py
    COMMENT "Generating fixed-point lookup tables")
endif()

if(NGAGESDK)
  # C++ never includes SDK libc headers (they typedef wchar_t); libc calls go through fxcheck_io.c
  add_executable(gta3fxcheck
    ${GTA3_ROOT}/src/ngage/platform/fxcheck_main.cpp
    ${GTA3_ROOT}/src/ngage/platform/fxcheck_io.c)
  # ESTLIB = the Symbian C library (stdio, clock); EUSER is linked by ngage_exe.
  target_link_libraries(gta3fxcheck PRIVATE gta3_render gta3_fx ${EPOC_LIB}/estlib.lib ${EPOC_LIB}/euser.lib)

  # rd::RasterTarget on CNRenderer (PC counterpart: src/host/nr_target_host.cpp).
  # nr_glue.cpp calls the GCC2-ABI CNRenderer class.
  add_library(gta3_nr_target STATIC
    ${GTA3_ROOT}/src/ngage/render/nr_target_ngage.cpp
    ${GTA3_ROOT}/bench/nrenderer/nr_glue.cpp)
  target_include_directories(gta3_nr_target PUBLIC ${GTA3_ROOT}/bench/nrenderer)
  target_link_libraries(gta3_nr_target PUBLIC gta3_render NRenderer)
  # GTA3_FX_FLAGS only on the clang-compiled file: GCC2 does not know them
  # cxxstd (placement <new>) also only there: the toolchain builds C++ with -nostdinc++
  set_source_files_properties(${GTA3_ROOT}/src/ngage/render/nr_target_ngage.cpp PROPERTIES
    COMPILE_OPTIONS "${GTA3_FX_FLAGS}"
    INCLUDE_DIRECTORIES ${GTA3_ROOT}/src/ngage/cxxstd)
  if(GTA3_SOFT_RASTER)
    target_compile_definitions(gta3_nr_target PRIVATE NGAGE_SOFT_RASTER)
  endif()
  if(COMMAND ngage_gcc2_sources)
    ngage_gcc2_sources(${GTA3_ROOT}/bench/nrenderer/nr_glue.cpp)
  endif()

  # ngaudio.h on CMdaAudioOutputStream (PC counterpart: src/host/ngaudio_sdl.cpp).
  # Its callbacks are active-object events: the game loop must run inside the
  # active scheduler.
  add_library(gta3_ngaudio STATIC ${GTA3_ROOT}/src/ngage/platform/ngaudio_symbian.cpp)
  target_include_directories(gta3_ngaudio PUBLIC ${GTA3_ROOT}/src/ngage/audio)
  target_link_libraries(gta3_ngaudio PUBLIC mediaclientaudiostream euser)
  if(COMMAND ngage_gcc2_sources)
    ngage_gcc2_sources(${GTA3_ROOT}/src/ngage/platform/ngaudio_symbian.cpp)
  endif()

  # Application shell (ngshell.h): window, key events as an active object,
  # one game frame per CIdle tick (PC counterpart: src/host/ngshell_sdl.cpp).
  add_library(gta3_ngshell STATIC ${GTA3_ROOT}/src/ngage/platform/ngshell_symbian.cpp)
  target_include_directories(gta3_ngshell PUBLIC ${GTA3_ROOT}/src/ngage/platform)
  target_link_libraries(gta3_ngshell PUBLIC cone ws32 efsrv euser)
  if(COMMAND ngage_gcc2_sources)
    ngage_gcc2_sources(${GTA3_ROOT}/src/ngage/platform/ngshell_symbian.cpp)
  endif()
  target_compile_options(gta3fxcheck PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${GTA3_FX_FLAGS}>)
  ngage_exe(gta3fxcheck UID3 0x10005681 STACK 0x4000 HEAP 0x1000 0x100000)
endif()

if(NGAGE_GTA3_GAME)
  message(FATAL_ERROR
    "The game target needs: (1) librw ported to fixed point with the RwV3d/RwMatrix "
    "layouts in src/ngage/math/rwfx_types.h and an NRenderer backend, "
    "(2) the remaining float sites in src/liberty converted (tools/ngage/float_audit.py), "
    "(3) the Symbian platform layer in src/ngage/platform. See docs/NGAGE_PORT.md.")
endif()

# Host tests (any desktop compiler):  cmake -S projects/gta3/ngage -B build-host
if(NOT NGAGESDK)
  enable_testing()
  add_library(gta3_host_renderer STATIC ${GTA3_ROOT}/src/host/nrenderer.cpp ${GTA3_ROOT}/src/host/nr_target_host.cpp)
  target_include_directories(gta3_host_renderer PUBLIC ${GTA3_ROOT}/src/host)
  target_link_libraries(gta3_host_renderer PUBLIC gta3_render)
  foreach(t test_fx test_math test_render test_host_renderer test_soft_raster test_arena test_regions test_assets test_audio_codec test_ngstdio)
    add_executable(${t} ${GTA3_ROOT}/tests/ngage/${t}.cpp)
    target_link_libraries(${t} PRIVATE gta3_host_renderer gta3_render gta3_assets gta3_audio gta3_fx)
    target_compile_definitions(${t} PRIVATE NGAGE_FX_CHECK $<$<BOOL:${MSVC}>:_USE_MATH_DEFINES>)
    add_test(NAME ${t} COMMAND ${t})
  endforeach()
  target_compile_definitions(gta3_fx PUBLIC NGAGE_FX_CHECK)

  # Baked-asset preview: renders an N-Gage DFF + TXD (tools/ngage/bake output)
  # through gta3_render and the host NRenderer into a PPM image.
  add_executable(gta3_asset_preview ${GTA3_ROOT}/src/host/asset_preview.cpp)
  target_link_libraries(gta3_asset_preview PRIVATE gta3_host_renderer gta3_render gta3_assets gta3_fx)
  target_compile_definitions(gta3_asset_preview PRIVATE $<$<BOOL:${MSVC}>:_USE_MATH_DEFINES>)

  # The same baked assets loaded through librw itself (fixed point, RW_NGAGE
  # backend) and drawn through rd::RasterTarget: the device's code path on the PC.
  add_executable(gta3_rw_preview ${GTA3_ROOT}/src/host/rw_preview.cpp)
  target_link_libraries(gta3_rw_preview PRIVATE gta3_librw gta3_host_renderer gta3_render gta3_assets gta3_fx)
  target_compile_definitions(gta3_rw_preview PRIVATE $<$<BOOL:${MSVC}>:_USE_MATH_DEFINES>)

  add_executable(test_native_texture ${GTA3_ROOT}/tests/ngage/test_native_texture.cpp)
  target_link_libraries(test_native_texture PRIVATE gta3_librw gta3_host_renderer)
  add_test(NAME test_native_texture COMMAND test_native_texture)
  add_executable(test_native_geometry ${GTA3_ROOT}/tests/ngage/test_native_geometry.cpp)
  target_link_libraries(test_native_geometry PRIVATE gta3_librw gta3_host_renderer)
  add_test(NAME test_native_geometry COMMAND test_native_geometry)

  # Platform layer without a window or sound device (CI, scripted runs):
  # ngshell_headless (NGSHELL_FRAMES / NGSHELL_KEYS / NGSHELL_PPM) and
  # ngaudio_wav (mixer output to NGAUDIO_WAV).
  add_library(gta3_host_headless STATIC ${GTA3_ROOT}/src/host/ngshell_headless.cpp ${GTA3_ROOT}/src/host/ngaudio_wav.cpp)
  target_include_directories(gta3_host_headless PUBLIC ${GTA3_ROOT}/src/ngage/platform ${GTA3_ROOT}/src/ngage/audio)

  # bench/shelltest on the headless layer (the device build is bench/shelltest/CMakeLists.txt)
  add_executable(gta3_shelltest_headless ${GTA3_ROOT}/bench/shelltest/shelltest.cpp)
  target_link_libraries(gta3_shelltest_headless PRIVATE gta3_host_headless gta3_host_renderer gta3_audio gta3_render gta3_fx)
  target_compile_definitions(gta3_shelltest_headless PRIVATE GTA_NGAGE_HOST)
  add_test(NAME shelltest_headless COMMAND gta3_shelltest_headless)
  set_tests_properties(shelltest_headless PROPERTIES ENVIRONMENT "NGSHELL_FRAMES=60;NGSHELL_KEYS=10:1,20:5,30:0,50:b")

  option(GTA3_HOST_SDL "Build the SDL3 host benchmark runner" OFF)
  if(GTA3_HOST_SDL)
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "Build shared SDL")
    set(SDL_STATIC ON CACHE BOOL "Build static SDL")
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "Build SDL test library")
    FetchContent_Declare(SDL3
      GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
      GIT_TAG 7f3ae3d57459e59943a4ecfefc8f6277ec6bf540)
    FetchContent_MakeAvailable(SDL3)
    add_executable(gta3_host ${GTA3_ROOT}/src/host/main.cpp ${GTA3_ROOT}/bench/common/city.c)
    target_include_directories(gta3_host PRIVATE ${GTA3_ROOT}/bench/common)
    target_link_libraries(gta3_host PRIVATE gta3_host_renderer SDL3::SDL3)

    # ngshell.h on SDL3 (PC counterpart of src/ngage/platform/ngshell_symbian.cpp)
    add_library(gta3_host_shell STATIC ${GTA3_ROOT}/src/host/ngshell_sdl.cpp)
    target_include_directories(gta3_host_shell PUBLIC ${GTA3_ROOT}/src/ngage/platform)
    target_link_libraries(gta3_host_shell PUBLIC SDL3::SDL3)

    # ngaudio.h on SDL3 (PC counterpart of src/ngage/platform/ngaudio_symbian.cpp)
    add_library(gta3_host_audio STATIC ${GTA3_ROOT}/src/host/ngaudio_sdl.cpp)
    target_include_directories(gta3_host_audio PUBLIC ${GTA3_ROOT}/src/ngage/audio)
    target_link_libraries(gta3_host_audio PUBLIC SDL3::SDL3)

    # bench/shelltest in an SDL window with sound (run from a folder holding audio/)
    add_executable(gta3_shelltest ${GTA3_ROOT}/bench/shelltest/shelltest.cpp)
    target_link_libraries(gta3_shelltest PRIVATE gta3_host_shell gta3_host_audio gta3_host_renderer gta3_audio gta3_render gta3_fx)
    target_compile_definitions(gta3_shelltest PRIVATE GTA_NGAGE_HOST)
    add_test(NAME host_benchmark_smoke
      COMMAND ${CMAKE_COMMAND} -DHOST_EXE=$<TARGET_FILE:gta3_host>
              -P ${GTA3_ROOT}/tests/ngage/test_host_benchmark.cmake)
  endif()

  if(Python3_FOUND)
    add_custom_target(float_audit_strict
      COMMAND ${Python3_EXECUTABLE} ${GTA3_ROOT}/tools/ngage/float_audit.py strict ${GTA3_ROOT}/src/ngage
      WORKING_DIRECTORY ${GTA3_ROOT})
  endif()
endif()
