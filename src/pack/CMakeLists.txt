# Classic 68K Chooser package, linked as flat code for the 'PACK' -4096
# resource. src/rsrc/afp-browser.r prepends the Chooser package header.
add_executable(AFPBrowserPack pack.c session.c connect.c afpx_record.c)
set_target_properties(AFPBrowserPack PROPERTIES
    OUTPUT_NAME PACK.flt
    LINK_FLAGS "-Wl,--mac-flat -Wl,-eAFPCHOOSERPACKAGE -Wl,-gc-sections")
target_include_directories(AFPBrowserPack PRIVATE "${AFP_COMMON_DIR}")
# -ffixed-a5: Toolbox calls made from the package, including AppleShare's
# dialogs, need the Chooser's A5 world in A5 at every trap.
target_compile_options(AFPBrowserPack PRIVATE
    -std=gnu99 -Os -ffunction-sections -fdata-sections -ffixed-a5
    -Wall -Wextra -Werror)
