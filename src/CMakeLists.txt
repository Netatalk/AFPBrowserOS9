# AFP Browser. Configure once per architecture with Retro68's toolchain
# files; scripts/build.sh does both and packages the RDEV.
cmake_minimum_required(VERSION 3.13)
project(AFPBrowser C)

set(AFP_COMMON_DIR "${CMAKE_CURRENT_SOURCE_DIR}/common")

if(CMAKE_SYSTEM_NAME STREQUAL "Retro68")
    add_subdirectory(pack)
elseif(CMAKE_SYSTEM_NAME STREQUAL "RetroPPC")
    add_subdirectory(bridge)
    add_subdirectory(diag)
else()
    message(FATAL_ERROR "Use Retro68's 68K or classic PowerPC toolchain file")
endif()
