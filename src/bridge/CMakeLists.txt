# PowerPC CFM discovery bridge: AFP Browser's exports plus mDNSResponder's
# core, Mac OS 9 platform layer, and DNS-SD client shim, as one fragment.
set(MDNS_SOURCE_DIR "${PROJECT_SOURCE_DIR}/../submodules/mDNSResponder"
    CACHE PATH "mDNSResponder fork (the submodules/mDNSResponder submodule)")
set(_mdns "${MDNS_SOURCE_DIR}")
set(_port "${_mdns}/mDNSMacOS9/retro68")
if(NOT EXISTS "${_mdns}/mDNSShared/dns_sd.h" OR NOT EXISTS "${_port}/prefix.h")
    message(FATAL_ERROR
        "mDNSResponder source missing: run 'git submodule update --init'")
endif()

get_filename_component(_bin "${CMAKE_C_COMPILER}" DIRECTORY)
get_filename_component(_toolchain "${_bin}" DIRECTORY)
set(_universal "${_toolchain}/universal")
if(NOT EXISTS "${_toolchain}/powerpc-apple-macos/include/OpenTransport.h")
    message(FATAL_ERROR
        "The PowerPC target is not using Universal Interfaces: run "
        "scripts/import-mpw-interfaces.sh, then scripts/select-interfaces.sh")
endif()

set(_mdns_sources
    "${_mdns}/mDNSCore/mDNS.c"
    "${_mdns}/mDNSCore/DNSCommon.c"
    "${_mdns}/mDNSCore/uDNS.c"
    "${_mdns}/mDNSCore/DNSDigest.c"
    "${_mdns}/mDNSShared/dnssd_clientlib.c"
    "${_mdns}/mDNSShared/dnssd_clientshim.c"
    "${_mdns}/mDNSMacOS9/mDNSMacOS9.c"
    "${_mdns}/mDNSMacOS9/mDNSLibrary.c"
    "${_port}/retro68_cfm_runtime.c"
    mdns_verify.c
    mdns_resolve.c)
set(_bridge_sources bridge.c browse.c resolve.c service_table.c mac_roman.c)

add_library(AFPBridge SHARED ${_bridge_sources} ${_mdns_sources})
target_include_directories(AFPBridge PRIVATE
    "${AFP_COMMON_DIR}"
    "${_mdns}/mDNSCore"
    "${_mdns}/mDNSShared"
    "${_mdns}/mDNSMacOS9")
# The port's prefix replaces the CodeWarrior target prefix for Apple's code.
set_source_files_properties(${_mdns_sources} PROPERTIES COMPILE_OPTIONS
    "-include;${_port}/prefix.h;-Wno-unknown-pragmas")
set_source_files_properties(${_bridge_sources} PROPERTIES COMPILE_OPTIONS
    "-std=gnu99;-Wall;-Wextra;-Werror")
target_compile_options(AFPBridge PRIVATE -Os)
target_link_libraries(AFPBridge PRIVATE
    "${_universal}/libppc/libOpenTransportExtnPPC.a"
    "${_universal}/libppc/libOpenTptInternetLib.a"
    "${_universal}/libppc/libOpenTransportLib.a"
    "${_universal}/libppc/libTextCommon.a"
    "${_universal}/libppc/libUnicodeConverter.a"
    "${_universal}/libppc/libInterfaceLib.a")
# mDNS_CFMTerm is reached only through the PEF termination vector, so
# keep the linker from discarding it (and anything else unexported).
set(_exports "${CMAKE_CURRENT_SOURCE_DIR}/exports.txt")
set_target_properties(AFPBridge PROPERTIES
    LINK_FLAGS "-Wl,-bE:${_exports} -Wl,-emDNS_CFMInit -Wl,-bnogc"
    LINK_DEPENDS "${_exports}")

# MakePEF leaves the init/term vectors unset and orders the export hash
# table differently from CFM; fix both.
add_custom_command(
    OUTPUT AFPBridge.pef
    COMMAND "${MAKE_PEF}" "$<TARGET_FILE:AFPBridge>" -o AFPBridge.raw.pef
    COMMAND python3 "${_port}/set_cfm_hooks.py"
            "$<TARGET_FILE:AFPBridge>" AFPBridge.raw.pef "${CMAKE_NM}"
    COMMAND python3 "${PROJECT_SOURCE_DIR}/../scripts/rehash-pef-exports.py"
            AFPBridge.raw.pef AFPBridge.pef
    DEPENDS AFPBridge "${_port}/set_cfm_hooks.py"
            "${PROJECT_SOURCE_DIR}/../scripts/rehash-pef-exports.py")
add_custom_target(AFPBridgePEF ALL DEPENDS AFPBridge.pef)
