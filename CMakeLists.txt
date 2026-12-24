cmake_minimum_required(VERSION 3.16)
project(legacy-ios-win-gui LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_FLAGS_RELEASE "-O2")

# Shared backend sources (UI-agnostic + safe decoys).
set(CORE_SRC src/core.cpp src/jit.cpp src/i18n.cpp src/decoys.cpp src/selftest.cpp)

set(WIN_LIBS setupapi comctl32 comdlg32 shell32 ole32 gdi32 user32 dwmapi uxtheme)

# Statically link the C++ runtime so the exe needs no MinGW DLLs.
set(STATIC_LINK -static -static-libgcc -static-libstdc++)

# ---- GUI application (WIN32 subsystem) ----
add_executable(legacy-ios-win-gui WIN32
    src/main.cpp src/ui.cpp ${CORE_SRC} src/resource.rc)
target_include_directories(legacy-ios-win-gui PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(legacy-ios-win-gui PRIVATE ${WIN_LIBS})
# Our resource.rc carries the real manifest (comctl6 + DPI), so drop the
# toolchain's bare default manifest to avoid an .rsrc merge conflict.
target_link_options(legacy-ios-win-gui PRIVATE ${STATIC_LINK}
    -specs=${CMAKE_SOURCE_DIR}/cmake/nomanifest.specs)

# ---- Console self-test runner ----
add_executable(lik-selftest
    src/selftest_main.cpp ${CORE_SRC})
target_link_libraries(lik-selftest PRIVATE ${WIN_LIBS})
target_link_options(lik-selftest PRIVATE ${STATIC_LINK})

# The resource compiler does not report the manifest as a dependency.
set_source_files_properties(src/resource.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/src/app.manifest")
