# GTA III for the Nokia N-Gage.
#
#   cmake -G Ninja -S projects/gta3/ngage -B build-gta3 \
#         -DCMAKE_TOOLCHAIN_FILE=$NGAGESDK/cmake/ngage-toolchain.cmake
#   cmake --build build-gta3
#
# Targets
#   gta3_fx      fixed-point core + math layer (static lib, integer only)
#   gta3_render  geometry front end for CNRenderer (transform/cull/clip/project)
#   gta3fxcheck  on-device self test/benchmark, writes E:\gta3fx.txt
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
endif()

add_library(gta3_fx STATIC
  ${GTA3_ROOT}/src/ngage/fx/fx_math.cpp
  ${GTA3_ROOT}/src/ngage/fx/fx_scan.cpp
  ${GTA3_ROOT}/src/ngage/fx/fx_luts.cpp
  ${GTA3_ROOT}/src/ngage/math/Vector.cpp
  ${GTA3_ROOT}/src/ngage/math/Matrix.cpp
  ${GTA3_ROOT}/src/ngage/math/Quaternion.cpp)
# src/ngage/math must come BEFORE src/liberty/math so it shadows the
# original maths.h/Vector.h/Matrix.h/... for every engine translation unit.
target_include_directories(gta3_fx PUBLIC
  ${GTA3_ROOT}/src/ngage/math
  ${GTA3_ROOT}/src/ngage/fx)
target_compile_options(gta3_fx PRIVATE ${GTA3_FX_FLAGS})
target_compile_definitions(gta3_fx PUBLIC NGAGE GTA_NGAGE)

# Geometry front end for CNRenderer: transform, cull, clip, project (integer only).
add_library(gta3_render STATIC ${GTA3_ROOT}/src/ngage/render/fx_render.cpp)
target_include_directories(gta3_render PUBLIC ${GTA3_ROOT}/src/ngage/render)
target_link_libraries(gta3_render PUBLIC gta3_fx)
target_compile_options(gta3_render PRIVATE ${GTA3_FX_FLAGS})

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
  add_library(gta3_host_renderer STATIC ${GTA3_ROOT}/src/host/nrenderer.cpp)
  target_include_directories(gta3_host_renderer PUBLIC ${GTA3_ROOT}/src/host)
  target_link_libraries(gta3_host_renderer PUBLIC gta3_render)
  foreach(t test_fx test_math test_render test_host_renderer)
    add_executable(${t} ${GTA3_ROOT}/tests/ngage/${t}.cpp)
    target_link_libraries(${t} PRIVATE gta3_host_renderer gta3_render gta3_fx)
    target_compile_definitions(${t} PRIVATE NGAGE_FX_CHECK $<$<BOOL:${MSVC}>:_USE_MATH_DEFINES>)
    add_test(NAME ${t} COMMAND ${t})
  endforeach()
  target_compile_definitions(gta3_fx PUBLIC NGAGE_FX_CHECK)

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
