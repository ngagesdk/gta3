# gta3nrbench - Nokia NRenderer rendering benchmark for the GTA III port.
#   cmake -G Ninja -S projects/gta3/bench/nrenderer -B build-nrbench \
#         -DCMAKE_TOOLCHAIN_FILE=$NGAGESDK/cmake/ngage-toolchain.cmake
# Writes E:\gta3nr.txt.
cmake_minimum_required(VERSION 3.10)
project(gta3nrbench C CXX)

if(NOT NGAGESDK)
  message(FATAL_ERROR "Configure with the N-Gage toolchain file.")
endif()

add_executable(gta3nrbench main.c ../common/city.c nr_glue.cpp ngage_window.cpp)
target_include_directories(gta3nrbench PRIVATE ../common .)
set_property(TARGET gta3nrbench PROPERTY C_STANDARD 99)
if(COMMAND ngage_gcc2_sources)
  # CNRenderer and the window are GCC2-ABI SDK classes
  ngage_gcc2_sources(nr_glue.cpp ngage_window.cpp)
endif()
target_compile_options(gta3nrbench PRIVATE $<$<COMPILE_LANGUAGE:C>:-O2 -marm>)

# NRenderer: the toolchain converts the SDK's static NRenderer.lib at setup time.
target_link_libraries(gta3nrbench PRIVATE NRenderer fbscli bitgdi ws32 cone euser ${EPOC_LIB}/estlib.lib)
target_link_options(gta3nrbench PRIVATE "SHELL:-s UID1=0x1000007a" "SHELL:-s UID2=0x100039ce" "SHELL:-s UID3=0x10005683")
ngage_exe(gta3nrbench UID3 0x10005683 STACK 0x8000 HEAP 0x1000 0x400000)
