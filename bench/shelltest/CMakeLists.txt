# gta3shelltest - device test of the game's platform layer: ngshell (window,
# keys, active-scheduler frames), ngaudio (CMdaAudioOutputStream, low-latency
# scheme), the sound core (bank cache + mixer) and the CNRenderer target.
#   cmake -G Ninja -S projects/gta3/bench/shelltest -B build-shelltest \
#         -DCMAKE_TOOLCHAIN_FILE=$NGAGESDK/cmake/ngage-toolchain.cmake
# Needs the baked audio (tools/ngage/bake/bake_audio.py) in E:\gta3\audio.
# Writes E:\gta3shell.txt. PC builds: ngage/CMakeLists.txt (headless test, SDL).
cmake_minimum_required(VERSION 3.16)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  # standalone: pick the clang backend before project() (the top-level
  # CMakeLists.txt, which also includes this directory, does it itself)
  set(NGAGE_CXX_BACKEND clang CACHE STRING "C++ compiler backend: gcc2 or clang" FORCE)
endif()
project(gta3shelltest C CXX)
if(NOT NGAGESDK)
  message(FATAL_ERROR "Configure with the N-Gage toolchain file.")
endif()
set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
set(CMAKE_CXX_STANDARD 20)
add_executable(gta3shelltest
  shelltest.cpp
  ${ROOT}/src/ngage/platform/ngshell_symbian.cpp
  ${ROOT}/src/ngage/platform/ngaudio_symbian.cpp
  ${ROOT}/src/ngage/render/nr_target.cpp
  ${ROOT}/src/ngage/render/nr_target_ngage.cpp
  ${ROOT}/bench/nrenderer/nr_glue.cpp
  ${ROOT}/src/ngage/audio/ima_adpcm.cpp
  ${ROOT}/src/ngage/audio/mixer.cpp
  ${ROOT}/src/ngage/audio/sfx_cache.cpp)
target_include_directories(gta3shelltest PRIVATE
  ${ROOT}/src/ngage/platform ${ROOT}/src/ngage/audio ${ROOT}/src/ngage/assets
  ${ROOT}/src/ngage/render ${ROOT}/src/ngage/math ${ROOT}/src/ngage/fx ${ROOT}/bench/nrenderer)
target_compile_definitions(gta3shelltest PRIVATE NGAGE GTA_NGAGE)
if(COMMAND ngage_gcc2_sources)
  # Symbian classes (CCoeEnv, CActive, CMdaAudioOutputStream, CNRenderer)
  ngage_gcc2_sources(${ROOT}/src/ngage/platform/ngshell_symbian.cpp
                     ${ROOT}/src/ngage/platform/ngaudio_symbian.cpp
                     ${ROOT}/bench/nrenderer/nr_glue.cpp)
endif()
set_source_files_properties(shelltest.cpp ${ROOT}/src/ngage/audio/ima_adpcm.cpp ${ROOT}/src/ngage/audio/mixer.cpp
  ${ROOT}/src/ngage/audio/sfx_cache.cpp ${ROOT}/src/ngage/render/nr_target.cpp ${ROOT}/src/ngage/render/nr_target_ngage.cpp
  PROPERTIES COMPILE_OPTIONS "-marm;-Os;-fno-exceptions;-fno-rtti;-fno-threadsafe-statics;-Werror=double-promotion")
# hal: HAL::Get(EModel) in ngshell_symbian.cpp (CPU clock table)
target_link_libraries(gta3shelltest PRIVATE NRenderer mediaclientaudiostream fbscli bitgdi ws32 cone efsrv euser hal ${EPOC_LIB}/estlib.lib)
target_link_options(gta3shelltest PRIVATE "SHELL:-s UID1=0x1000007a" "SHELL:-s UID2=0x100039ce" "SHELL:-s UID3=0x10005684")
ngage_exe(gta3shelltest UID3 0x10005684 STACK 0x8000 HEAP 0x1000 0x600000)
