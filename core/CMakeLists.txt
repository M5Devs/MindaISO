# libmindaiso - the reusable engine.
#
# Dual-licensed layout (FFmpeg-style):
#   * mindaiso_core_objs : LGPL-3.0-or-later. Status, detection, the handler
#     registry, the public API and libarchive-backed listing/extraction.
#   * mindaiso_gpl_objs  : GPL-3.0-or-later. The refactored format converters
#     and the libisofs editor. Compiled only when MINDA_ENABLE_GPL=ON.
#
# With -DMINDA_ENABLE_GPL=OFF the resulting library contains no GPL code and is
# cleanly usable under LGPL-3.0-or-later.
#
# Architecture: no exit(), no stdout/stderr printing, no global mutable state.
# All fallible entry points return minda_status_t.

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
find_package(LibArchive REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)

find_package(LibLZMA QUIET)
if(NOT LibLZMA_FOUND)
    find_library(MINDA_LZMA_LIBRARY NAMES lzma)
    find_path(MINDA_LZMA_INCLUDE_DIR NAMES lzma.h)
endif()

if(MINDA_ENABLE_GPL)
    find_path(MINDA_ISOFS_INCLUDE_DIR NAMES libisofs/libisofs.h)
    find_library(MINDA_ISOFS_LIBRARY NAMES isofs)
    if(NOT MINDA_ISOFS_INCLUDE_DIR OR NOT MINDA_ISOFS_LIBRARY)
        message(FATAL_ERROR
            "libisofs not found. Install libisofs-dev or configure with "
            "-DMINDA_ENABLE_GPL=OFF for an LGPL-only build.")
    endif()
    if(NOT LibLZMA_FOUND AND NOT MINDA_LZMA_LIBRARY)
        message(FATAL_ERROR
            "liblzma not found. Install liblzma-dev or configure with "
            "-DMINDA_ENABLE_GPL=OFF for an LGPL-only build.")
    endif()
endif()

# ---------------------------------------------------------------------------
# LGPL core
# ---------------------------------------------------------------------------
set(MINDAISO_CORE_SOURCES
    src/mindaiso_status.c
    src/mindaiso_detect.c
    src/minda_util.c
    src/minda_io.c
    src/minda_registry.c
    src/mindaiso_api.c
    src/iso/archive.c
    src/iso/iso_probe.c
    src/floppy/floppy.c
    src/floppy/fatfs/ff.c
    src/floppy/fatfs/ffunicode.c
)

if(MSVC)
    set_source_files_properties(
        src/floppy/fatfs/ff.c src/floppy/fatfs/ffunicode.c
        PROPERTIES COMPILE_OPTIONS "/w")
else()
    set_source_files_properties(
        src/floppy/fatfs/ff.c src/floppy/fatfs/ffunicode.c
        PROPERTIES COMPILE_OPTIONS "-w")
endif()

add_library(mindaiso_core_objs OBJECT ${MINDAISO_CORE_SOURCES})
target_include_directories(mindaiso_core_objs
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
            ${CMAKE_CURRENT_SOURCE_DIR}/src/floppy
            ${CMAKE_CURRENT_SOURCE_DIR}/src/floppy/fatfs
)
target_compile_definitions(mindaiso_core_objs PRIVATE MINDAISO_BUILDING_LIBRARY)
if(TARGET LibArchive::LibArchive)
    target_link_libraries(mindaiso_core_objs PRIVATE LibArchive::LibArchive)
endif()
if(LibArchive_INCLUDE_DIRS)
    target_include_directories(mindaiso_core_objs PRIVATE
        ${LibArchive_INCLUDE_DIRS})
endif()
if(MINDAISO_BUILD_SHARED)
    target_compile_definitions(mindaiso_core_objs PRIVATE MINDAISO_SHARED)
    set_target_properties(mindaiso_core_objs PROPERTIES C_VISIBILITY_PRESET hidden)
endif()
if(MINDA_ENABLE_GPL)
    target_compile_definitions(mindaiso_core_objs PRIVATE MINDA_ENABLE_GPL)
endif()
if(NOT WIN32)
    target_compile_definitions(mindaiso_core_objs PRIVATE
        _FILE_OFFSET_BITS=64
        _POSIX_C_SOURCE=200809L)
endif()
mindaiso_apply_common_flags(mindaiso_core_objs)

# ---------------------------------------------------------------------------
# GPL module
# ---------------------------------------------------------------------------
if(MINDA_ENABLE_GPL)
    set(MINDAISO_GPL_SOURCES
        src/gpl/converters/convert_common.c
        src/gpl/converters/bincue.c
        src/gpl/converters/nrg.c
        src/gpl/converters/mdf.c
        src/gpl/converters/cdi.c
        src/gpl/converters/daa.c
        src/gpl/converters/uif.c
        src/gpl/iso/isofs_edit.c
        src/gpl/iso/eltorito.c
    )
    add_library(mindaiso_gpl_objs OBJECT ${MINDAISO_GPL_SOURCES})
    target_include_directories(mindaiso_gpl_objs
        PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
                ${CMAKE_CURRENT_SOURCE_DIR}/src/gpl/converters
                ${MINDA_ISOFS_INCLUDE_DIR}
    )
    target_compile_definitions(mindaiso_gpl_objs PRIVATE
        MINDAISO_BUILDING_LIBRARY MINDA_ENABLE_GPL)
    if(MINDAISO_BUILD_SHARED)
        target_compile_definitions(mindaiso_gpl_objs PRIVATE MINDAISO_SHARED)
        set_target_properties(mindaiso_gpl_objs PROPERTIES C_VISIBILITY_PRESET hidden)
    endif()
    if(NOT WIN32)
        target_compile_definitions(mindaiso_gpl_objs PRIVATE
            _FILE_OFFSET_BITS=64
            _POSIX_C_SOURCE=200809L)
    endif()
    mindaiso_apply_common_flags(mindaiso_gpl_objs)
endif()

# ---------------------------------------------------------------------------
# Final library
# ---------------------------------------------------------------------------
set(MINDAISO_LIB_OBJECTS $<TARGET_OBJECTS:mindaiso_core_objs>)
if(MINDA_ENABLE_GPL)
    list(APPEND MINDAISO_LIB_OBJECTS $<TARGET_OBJECTS:mindaiso_gpl_objs>)
endif()

if(MINDAISO_BUILD_SHARED)
    add_library(mindaiso_lib SHARED ${MINDAISO_LIB_OBJECTS})
    target_compile_definitions(mindaiso_lib INTERFACE MINDAISO_SHARED)
else()
    add_library(mindaiso_lib STATIC ${MINDAISO_LIB_OBJECTS})
endif()
add_library(mindaiso::mindaiso ALIAS mindaiso_lib)

target_include_directories(mindaiso_lib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
if(MINDA_ENABLE_GPL)
    target_compile_definitions(mindaiso_lib INTERFACE MINDA_ENABLE_GPL)
endif()

set_target_properties(mindaiso_lib PROPERTIES
    C_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    VERSION ${PROJECT_VERSION}
    SOVERSION ${MINDAISO_ABI_VERSION}
    OUTPUT_NAME mindaiso
    EXPORT_NAME mindaiso
)

target_link_libraries(mindaiso_lib PRIVATE LibArchive::LibArchive Threads::Threads ZLIB::ZLIB)
if(MINDA_ENABLE_GPL)
    target_link_libraries(mindaiso_lib PRIVATE ${MINDA_ISOFS_LIBRARY})
    if(LibLZMA_FOUND)
        target_link_libraries(mindaiso_lib PRIVATE LibLZMA::LibLZMA)
    else()
        target_include_directories(mindaiso_gpl_objs PRIVATE
            ${MINDA_LZMA_INCLUDE_DIR})
        target_link_libraries(mindaiso_lib PRIVATE ${MINDA_LZMA_LIBRARY})
    endif()
endif()

# Install rules.
install(TARGETS mindaiso_lib
        EXPORT mindaisoTargets
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT mindaisoTargets
        NAMESPACE mindaiso::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/mindaiso)
