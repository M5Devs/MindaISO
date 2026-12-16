cmake_minimum_required(VERSION 3.20)

project(MindaISO
    VERSION 0.1.0
    DESCRIPTION "Cross-platform disc image Swiss Army knife (ISO/BIN-CUE/DAA/UIF/NRG/MDF/CDI)"
    HOMEPAGE_URL "https://github.com/mindaiso/mindaiso"
    LANGUAGES C CXX)

# Must match MINDAISO_ABI_VERSION in core/include/mindaiso.h.
set(MINDAISO_ABI_VERSION 1 CACHE STRING "Shared library ABI version")

# ---------------------------------------------------------------------------
# Global configuration
# ---------------------------------------------------------------------------
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(GNUInstallDirs)
include(CMakeDependentOption)

# Default to a Release build for single-config generators.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
        Debug Release RelWithDebInfo MinSizeRel)
endif()

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(MINDAISO_BUILD_CLI   "Build the mindaiso frontend"        ON)
option(MINDAISO_BUILD_TESTS "Build the unit test suite"              ON)
option(MINDAISO_BUILD_GUI   "Build the Qt6/Qt5 GUI frontend"        OFF)

option(MINDAISO_ENABLE_SANITIZERS
       "Build with AddressSanitizer + UndefinedBehaviorSanitizer"    OFF)
option(MINDAISO_WERROR      "Treat compiler warnings as errors"      OFF)
option(MINDAISO_BUILD_SHARED "Build libmindaiso as a shared library" OFF)

# Dual-licensing: ON compiles the GPL converters + libisofs editor. OFF builds
# an LGPL-only library (ISO + libarchive; no DAA/UIF/NRG/MDF/CDI/editing).
option(MINDA_ENABLE_GPL     "Build the GPL-licensed format converters and ISO editor" ON)

# Prefer system libraries when present; otherwise use the vendored
# third_party/ copies (added as sub-projects).
option(MINDAISO_USE_SYSTEM_LIBARCHIVE "Use a system libarchive instead of third_party/" ON)
option(MINDAISO_USE_SYSTEM_LIBISOFS    "Use a system libisofs instead of third_party/"    ON)

# ---------------------------------------------------------------------------
# Language standards
# ---------------------------------------------------------------------------
set(CMAKE_C_STANDARD          11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS        OFF)

set(CMAKE_CXX_STANDARD          20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS        OFF)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Export compile_commands.json for tooling (clangd, etc.).
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---------------------------------------------------------------------------
# Shared helpers: warning set + sanitizer flags
# ---------------------------------------------------------------------------
include(CompilerWarnings)
include(Sanitizers)

# Applied by every target via mindaiso_apply_common_flags(<target>).
function(mindaiso_apply_common_flags target)
    target_compile_options(${target} PRIVATE ${MINDAISO_WARNING_FLAGS})
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${target} PRIVATE
            $<$<COMPILE_LANGUAGE:CXX>:-Wuseless-cast>)
    endif()
    if(MSVC)
        target_compile_definitions(${target} PRIVATE
            _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
    endif()
    if(MINDAISO_WERROR)
        if(MSVC)
            target_compile_options(${target} PRIVATE /WX)
        else()
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
    if(MINDAISO_ENABLE_SANITIZERS)
        mindaiso_enable_sanitizers(${target})
    endif()
endfunction()

# ---------------------------------------------------------------------------
# Sub-projects
# ---------------------------------------------------------------------------
add_subdirectory(core)

if(MINDAISO_BUILD_CLI)
    add_subdirectory(cli)
endif()

if(MINDAISO_BUILD_GUI)
    find_package(QT NAMES Qt6 Qt5 QUIET COMPONENTS Widgets)
    find_package(Qt6 QUIET COMPONENTS Widgets)
    find_package(Qt5 QUIET COMPONENTS Widgets)
    if(Qt6_FOUND)
        set(QT_VERSION_MAJOR 6)
        set(QT_VERSION ${Qt6_VERSION})
    elseif(Qt5_FOUND)
        set(QT_VERSION_MAJOR 5)
        set(QT_VERSION ${Qt5_VERSION})
    else()
        message(WARNING
            "MindaISO: neither Qt6 nor Qt5 Widgets was found. Install "
            "qt6-base-dev (or qtbase5-dev), or set CMAKE_PREFIX_PATH, and "
            "reconfigure. Disabling the GUI for this build; CLI-only builds "
            "are unaffected.")
        set(MINDAISO_BUILD_GUI OFF)
    endif()
endif()

if(MINDAISO_BUILD_GUI)
    add_subdirectory(gui)
endif()

if(MINDAISO_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------
# Summary
# ---------------------------------------------------------------------------
message(STATUS "")
message(STATUS "MindaISO ${PROJECT_VERSION} configuration")
message(STATUS "  Build type ......... ${CMAKE_BUILD_TYPE}")
message(STATUS "  C / C++ standard ... C${CMAKE_C_STANDARD} / C++${CMAKE_CXX_STANDARD}")
message(STATUS "  CLI ................ ${MINDAISO_BUILD_CLI}")
message(STATUS "  Tests .............. ${MINDAISO_BUILD_TESTS}")
if(MINDAISO_BUILD_GUI)
    message(STATUS "  GUI ................ ON (Qt ${QT_VERSION})")
else()
    message(STATUS "  GUI ................ OFF")
endif()
message(STATUS "  Sanitizers ......... ${MINDAISO_ENABLE_SANITIZERS}")
message(STATUS "  Warnings as errors . ${MINDAISO_WERROR}")
message(STATUS "  Shared library ..... ${MINDAISO_BUILD_SHARED}")
message(STATUS "  GPL module ......... ${MINDA_ENABLE_GPL}")
message(STATUS "  System libarchive .. ${MINDAISO_USE_SYSTEM_LIBARCHIVE}")
message(STATUS "  System libisofs .... ${MINDAISO_USE_SYSTEM_LIBISOFS}")
message(STATUS "")
