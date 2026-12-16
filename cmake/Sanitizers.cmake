# Sanitizers.cmake
#
# mindaiso_enable_sanitizers(<target>)
#
# Applies AddressSanitizer + UndefinedBehaviorSanitizer to a target (compile
# and link). Supported on GCC and Clang across Linux/macOS. On MSVC the flag
# set is limited to /fsanitize=address when available.
#
# Usage (from the root CMakeLists.txt):
#   cmake -DMINDAISO_ENABLE_SANITIZERS=ON -DCMAKE_BUILD_TYPE=Debug ..

include(CheckCCompilerFlag)

function(mindaiso_enable_sanitizers target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /fsanitize=address)
        return()
    endif()

    set(_san_flags
        -fsanitize=address,undefined
        -fno-sanitize-recover=all
        -fno-omit-frame-pointer
        -g)

    target_compile_options(${target} PRIVATE ${_san_flags})
    target_link_options(${target} PRIVATE
        -fsanitize=address,undefined
        -fno-sanitize-recover=all)

    # Keep UBSan output readable and abort on first error.
    target_compile_definitions(${target} PRIVATE
        UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1)
endfunction()
