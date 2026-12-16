# Test suite. Built with ASan/UBSan when MINDAISO_ENABLE_SANITIZERS=ON.
#
# Catch2 v3 is preferred; if it is not installed we fetch a pinned release.
include(FetchContent)

find_package(Catch2 3 QUIET)
if(NOT Catch2_FOUND)
    message(STATUS "Catch2 v3 not found; fetching pinned release")
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.7.1
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(Catch2)
endif()

find_package(ZLIB REQUIRED)

add_executable(mindaiso_tests
    test_detect.cpp
    test_status.cpp
    test_floppy.cpp
)
target_link_libraries(mindaiso_tests PRIVATE
    mindaiso::mindaiso
    Catch2::Catch2WithMain
    ZLIB::ZLIB)
target_compile_features(mindaiso_tests PRIVATE cxx_std_20)
mindaiso_apply_common_flags(mindaiso_tests)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # GCC 14's -Wnull-dereference false-positives inside libstdc++ <streambuf>.
    target_compile_options(mindaiso_tests PRIVATE -Wno-null-dereference)
endif()

# Filesystem-level tests need the libisofs editor, so they only build when the
# GPL module is enabled. The test itself masters its fixtures with libisofs.
if(MINDA_ENABLE_GPL)
    target_sources(mindaiso_tests PRIVATE test_converters.cpp)
    find_library(MINDA_TEST_ISOFS_LIBRARY NAMES isofs)
    if(MINDA_TEST_ISOFS_LIBRARY)
        target_sources(mindaiso_tests PRIVATE test_iso_fs.cpp iso_master_helper.c)
        target_link_libraries(mindaiso_tests PRIVATE ${MINDA_TEST_ISOFS_LIBRARY})
    endif()
endif()

include(Catch)
catch_discover_tests(mindaiso_tests)

# Pure-C smoke test: proves the public header compiles and links as C11.
add_executable(mindaiso_c_api_test test_c_api.c)
target_link_libraries(mindaiso_c_api_test PRIVATE mindaiso::mindaiso)
mindaiso_apply_common_flags(mindaiso_c_api_test)
add_test(NAME c_api_smoke COMMAND mindaiso_c_api_test)
