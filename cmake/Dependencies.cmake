# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# External dependencies, fetched with FetchContent and pinned to commit SHAs.
#
# No git submodules are used. Every dependency is pinned to a full commit SHA
# so that a configure always sees the same sources.
#
# To try a local patch to slang (for example, one you intend to send
# upstream), point FetchContent at your own clone instead of the pinned SHA:
#
#   cmake --preset dev -DFETCHCONTENT_SOURCE_DIR_SLANG=/path/to/your/slang
#
# The same mechanism works for GoogleTest via FETCHCONTENT_SOURCE_DIR_GOOGLETEST.

include(FetchContent)

option(KIRIMASIM_WITH_Z3 "Build solver_adapter with Z3 (P5.3)" ON)
if(APPLE AND KIRIMASIM_WITH_Z3)
    # Z3's static destructors can allocate Darwin TLS after mimalloc has
    # shut down its process-wide malloc zone. Leave system malloc in place.
    set(MI_OVERRIDE OFF)
endif()

# Where slang comes from (approved 2026-12-02, docs/notes/slang-fork-proposal.md):
# upstream, or the fork kurochan001/slang while bug-fix patches wait for
# upstream. docs/notes/slang-patches.md lists every patch. With no patch, the
# repository is upstream's and the pin equals the upstream base.
#
# The fork adds the matching integral type hash fix (slang issue 2175).
# This pin includes the signed packed-array selection fix (slang issue 2131)
# and the global time precision fix (slang issue 2141).
# The nightly job slang-main tests the upstream default branch.
# GIT_SHALLOW is not used because a shallow clone cannot check out an
# arbitrary SHA.
set(SLANG_INCLUDE_TESTS OFF CACHE BOOL "" FORCE)
set(SLANG_INCLUDE_TOOLS OFF CACHE BOOL "" FORCE)
set(SLANG_INCLUDE_INSTALL OFF CACHE BOOL "" FORCE)
# Always the pinned dependencies of slang, never a copy that happens to be
# installed on the machine (slang's FIND_PACKAGE_ARGS would prefer one).
set(FETCHCONTENT_TRY_FIND_PACKAGE_MODE NEVER)
set(KIRIMASIM_SLANG_REPOSITORY https://github.com/kurochan001/slang.git)
# The upstream commit that the pin is, or that its patches sit on.
set(KIRIMASIM_SLANG_UPSTREAM_BASE 8970e0b1e3a9a142817e62079ea3c3b22ac3def0)
set(KIRIMASIM_SLANG_PIN 1340a98f4ff8bf99fbde96724772d7c2caace103)
FetchContent_Declare(
    slang
    GIT_REPOSITORY ${KIRIMASIM_SLANG_REPOSITORY}
    GIT_TAG ${KIRIMASIM_SLANG_PIN} # kirimasim-8970e0b1-1
)

# GoogleTest v1.18.0 (released 2026-08-10). Used only by the unit tests.
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG 063de7e9578f82b369302001269680b4b1553359 # v1.18.0
)

FetchContent_MakeAvailable(slang googletest)

# FST library preparation requested 2026-10-26; waveform output remains separate.
include(${CMAKE_CURRENT_LIST_DIR}/FstDependency.cmake)

# Z3 for solver_adapter (P5.3), only with KIRIMASIM_WITH_Z3.
include(${CMAKE_CURRENT_LIST_DIR}/Z3Dependency.cmake)

# Host call interface for DPI-C imported functions.
include(${CMAKE_CURRENT_LIST_DIR}/DpiDependency.cmake)
