# PowerPC diagnostic application for the discovery bridge.
add_application(AFPBrowserDiagnostics diag.c)
target_include_directories(AFPBrowserDiagnostics PRIVATE "${AFP_COMMON_DIR}")
target_compile_options(AFPBrowserDiagnostics PRIVATE
    -std=gnu99 -Wall -Wextra -Werror)
