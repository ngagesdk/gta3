# GTA3.app - the launcher that puts the game in the N-Gage menu (gta3_launcher.cpp)
# and gta3.sis, the package of launcher and game program for
# !:\System\Apps\GTA3\ (the game data is copied there separately).
#
#   gta3_launcher  gta3.app (Avkon application DLL), gta3.rsc
#   gta3.mbm       menu icon from res/images/logo_1024.png (ngage-png2mbm, 42x29 + 44x44)
#   gta3.aif       application information: caption and icon
#   gta3_sis       gta3.sis (only where the SDK's makesis is available)

# Replace with a UID allocated for the project before a public release.
set(GTA3_LAUNCHER_UID3 0x10005686 CACHE STRING "UID3 of gta3.app (and of the SIS package)")

set(_src ${CMAKE_CURRENT_SOURCE_DIR}/gta3_launcher.cpp)
add_executable(gta3_launcher ${_src})
set_target_properties(gta3_launcher PROPERTIES OUTPUT_NAME gta3)
# CAknApplication, CAknDocument, CAknAppUi: the Symbian GCC2 C++ ABI
ngage_gcc2_sources(${_src})
ngage_app(gta3_launcher UID3 ${GTA3_LAUNCHER_UID3})
target_compile_definitions(gta3_launcher PRIVATE GTA3_LAUNCHER_UID3=${GTA3_LAUNCHER_UID3})
ngage_resource(gta3_launcher ${CMAKE_CURRENT_SOURCE_DIR}/gta3.rss UID2 0x100039CE UID3 ${GTA3_LAUNCHER_UID3})
target_link_libraries(gta3_launcher PRIVATE avkon eikcore cone apparc ws32 efsrv euser)

# Menu icon: one PNG scaled to both icon sizes by the toolchain (writes
# launcher/gta3.mbm next to gta3.aifspec, where genaif reads it).
build_mbm(${CMAKE_CURRENT_SOURCE_DIR} gta3 ../res/images/logo_1024.png FIT 42x29 44x44)
build_aif(${CMAKE_CURRENT_SOURCE_DIR} gta3 ${GTA3_LAUNCHER_UID3})

# The installation package: launcher + gta3.exe (the game target, top level)
file(TO_NATIVE_PATH "${CMAKE_CURRENT_BINARY_DIR}/gta3.app" GTA3_PKG_APP)
file(TO_NATIVE_PATH "${CMAKE_CURRENT_BINARY_DIR}/gta3.rsc" GTA3_PKG_RSC)
file(TO_NATIVE_PATH "${CMAKE_CURRENT_BINARY_DIR}/gta3.aif" GTA3_PKG_AIF)
file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}/gta3.exe" GTA3_PKG_EXE)
# The CPU clock driver (Options > Performance > CPU clock), when launcher/pulse/
# has it: Pulse's PLD01 driver renamed so it never clashes with an installed
# Pulse (launcher/pulse/README.md). Without it the game uses Pulse's own driver.
set(GTA3_PKG_CLOCK_DRIVER "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/pulse/ngclk.ldd" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/pulse/ngck.dll")
  file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/pulse/ngclk.ldd" _ldd)
  file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/pulse/ngck.dll" _dll)
  set(GTA3_PKG_CLOCK_DRIVER "\"${_ldd}\"-\"!:\\System\\Libs\\ngclk.ldd\"\n\"${_dll}\"-\"!:\\System\\Libs\\ngck.dll\"\n")
endif()
configure_file(gta3.pkg.in "${CMAKE_CURRENT_BINARY_DIR}/gta3.pkg" @ONLY NEWLINE_STYLE CRLF)
if(CMAKE_HOST_WIN32 AND EXISTS "${_NGAGE_TOOLS_DIR}/makesis.exe")
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gta3.sis"
    COMMAND "${_NGAGE_TOOLS_DIR}/makesis.exe" gta3.pkg gta3.sis
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    DEPENDS gta3 gta3_launcher gta3.aif "${CMAKE_CURRENT_BINARY_DIR}/gta3.pkg"
    VERBATIM)
  add_custom_target(gta3_sis ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/gta3.sis")
endif()
