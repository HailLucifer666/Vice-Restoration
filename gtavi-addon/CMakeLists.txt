cmake_minimum_required(VERSION 3.20)
project(gtavi_restoration LANGUAGES CXX)

# ---------------------------------------------------------------------------
# GTA VI Restoration Addon — a Kerosene addon (.asi) for GTA VI under Larp.
#
# Build:  cmake\build.bat   (sets up MSVC + the minimal Windows SDK, then this)
#
# This machine has no Windows SDK, so the compiler environment comes from
# cmake\toolchain-env.bat. Never invoke CMake directly without it.
# ---------------------------------------------------------------------------

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT MSVC)
    message(FATAL_ERROR "This project targets MSVC (x64). Run cmake\\build.bat.")
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_compile_options(/W4 /permissive- /utf-8 /EHsc)
add_compile_definitions(
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
    UNICODE
    _UNICODE
)

# ---- Paths ----------------------------------------------------------------
set(VICEHOOK_DIR  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/vicehook")
set(VICEHOOK_INC  "${VICEHOOK_DIR}/inc")
set(KEROSENE_INC  "${CMAKE_CURRENT_SOURCE_DIR}/include")
set(VICEHOOK_IMPLIB "${CMAKE_BINARY_DIR}/ViceHook.lib")

# ---- Import library for ViceHook.dll --------------------------------------
# The SDK ships a .def, not a .lib, so we build the import library ourselves.
add_custom_command(
    OUTPUT  "${VICEHOOK_IMPLIB}"
    # No manual quotes here: VERBATIM quotes arguments that contain spaces, and
    # adding our own produced a doubly-escaped path that lib.exe could not open.
    COMMAND "${CMAKE_AR}" /nologo
            /def:${VICEHOOK_DIR}/ViceHook.def
            /machine:x64
            /out:${VICEHOOK_IMPLIB}
    DEPENDS "${VICEHOOK_DIR}/ViceHook.def"
    COMMENT "Building ViceHook.lib import library"
    VERBATIM
)
add_custom_target(vicehook_implib DEPENDS "${VICEHOOK_IMPLIB}")

# ---------------------------------------------------------------------------
# restoration_core — portable behaviour.
#
# Nothing in here may call ViceHook: this is the layer the tests drive directly,
# and the reason a red-then-green test is possible at all. Kerosene is allowed
# only through its function-pointer table (src/wiring.cpp), which the fake table
# in tests/fake_kerosene.h implements exactly.
# ---------------------------------------------------------------------------
add_library(restoration_core STATIC
    src/addon_core.cpp
    src/data/leonida_data.cpp
    src/data/vehicle_catalogue.cpp
    src/data/model_catalog.cpp
    src/features/arsenal.cpp
    src/features/blackjack.cpp
    src/features/car_theft.cpp
    src/features/clock.cpp
    src/features/garage.cpp
    src/features/restoration.cpp
    src/features/stocks.cpp
    src/features/wallet.cpp
    src/features/wanted.cpp
    src/kerosene/delivery.cpp
    src/kerosene/pages.cpp
    src/kerosene/persistence.cpp
    src/wiring.cpp
)
target_include_directories(restoration_core PUBLIC
    "${KEROSENE_INC}"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

# ---------------------------------------------------------------------------
# GTAVI-Restoration.asi — the addon Kerosene loads.
#
# Only this target may touch ViceHook. Keep it thin: adapt the ports, no logic.
# ---------------------------------------------------------------------------
add_library(gtavi_restoration SHARED
    src/addon.cpp
    src/game/vicehook_game.cpp
)
target_link_libraries(gtavi_restoration PRIVATE restoration_core)
target_include_directories(gtavi_restoration PRIVATE "${VICEHOOK_INC}")
target_link_libraries(gtavi_restoration PRIVATE "${VICEHOOK_IMPLIB}")
add_dependencies(gtavi_restoration vicehook_implib)

set_target_properties(gtavi_restoration PROPERTIES
    OUTPUT_NAME "GTAVI-Restoration"
    PREFIX ""
    SUFFIX ".asi"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
)

# ---------------------------------------------------------------------------
# gtavi_tests — headless behavioural tests. No game, no Kerosene, no ViceHook.
# ---------------------------------------------------------------------------
add_executable(gtavi_tests
    tests/test_main.cpp
    tests/fake_kerosene.cpp
)
target_link_libraries(gtavi_tests PRIVATE restoration_core)
target_include_directories(gtavi_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
# One test reads src/addon.cpp to prove the real persistence and economy objects
# are installed rather than stubs. That guard only works with the source path.
target_compile_definitions(gtavi_tests PRIVATE GTAVI_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(gtavi_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
)
