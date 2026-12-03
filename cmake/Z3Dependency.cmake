# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# The solver for constrained randomization. Disable it with -DKIRIMASIM_WITH_Z3=OFF.
# The exact enumeration path is available in both configurations.
#
# Pinned to z3-5.3.3. Built through Z3's own CMake with Z3_USE_LIB_GMP off, so
# that Z3 uses its own big integers and links no LGPL library: without the
# define that its CMake gives, src/util/mpz.h would choose GMP on systems
# other than Windows. Static, so that the executable needs no libz3 at run
# time. As a subproject Z3 builds no executable, tests or examples.
option(KIRIMASIM_WITH_Z3 "Build solver_adapter with Z3 (P5.3)" ON)

function(kirimasim_fetch_z3)
    set(BUILD_SHARED_LIBS OFF)  # Z3's own option defaults to shared libraries.
    set(Z3_USE_LIB_GMP OFF CACHE BOOL "" FORCE)
    set(Z3_BUILD_PYTHON_BINDINGS OFF CACHE BOOL "" FORCE)
    set(Z3_BUILD_DOCUMENTATION OFF CACHE BOOL "" FORCE)
    set(Z3_INCLUDE_GIT_HASH OFF CACHE BOOL "" FORCE)
    set(Z3_INCLUDE_GIT_DESCRIBE OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        z3
        GIT_REPOSITORY https://github.com/Z3Prover/z3.git
        GIT_TAG 430d19e697e2ec9bad79ff210d41b4a7a5fcfa3e # z3-5.3.3 (2026-10-29)
        # Its headers are a dependency's: no warnings or lint of ours apply.
        SYSTEM
    )
    FetchContent_MakeAvailable(z3)

    # Z3 opens .z3-trace in the caller's directory at process startup when
    # _TRACE is set, even for kirimasim --version. Keep its debug assertions
    # and sanitizer flags while disabling this optional internal log.
    get_target_property(z3_definitions z3_internal_options INTERFACE_COMPILE_DEFINITIONS)
    list(REMOVE_ITEM z3_definitions "_TRACE" "$<$<CONFIG:Debug>:_TRACE>")
    set_property(TARGET z3_internal_options PROPERTY INTERFACE_COMPILE_DEFINITIONS "${z3_definitions}")
endfunction()

if(KIRIMASIM_WITH_Z3)
    kirimasim_fetch_z3()
endif()
