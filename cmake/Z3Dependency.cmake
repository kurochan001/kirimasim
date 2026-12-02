# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# Z3, the constraint solver of the P5.3 prototype behind solver_adapter
# (approved 2026-12-02, docs/notes/p5-solver-comparison.md). It is built only
# with -DKIRIMASIM_WITH_Z3=ON until randomize() uses it, when the default turns
# on (approved 2026-12-02); CI has a job that builds it meanwhile.
#
# Pinned to z3-5.3.3. Built through Z3's own CMake with Z3_USE_LIB_GMP off, so
# that Z3 uses its own big integers and links no LGPL library: without the
# define that its CMake gives, src/util/mpz.h would choose GMP on systems
# other than Windows. Static, so that the executable needs no libz3 at run
# time. As a subproject Z3 builds no executable, tests or examples.
option(KIRIMASIM_WITH_Z3 "Build solver_adapter with Z3 (P5.3)" OFF)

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
endfunction()

if(KIRIMASIM_WITH_Z3)
    kirimasim_fetch_z3()
endif()
