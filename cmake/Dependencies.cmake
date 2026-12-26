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

# Where slang comes from (approved 2026-12-02, docs/notes/slang-fork-proposal.md):
# upstream, or the fork kurochan001/slang while bug-fix patches wait for
# upstream. docs/notes/slang-patches.md lists every patch. With no patch, the
# repository is upstream's and the pin equals the upstream base.
#
# Upstream master of 2026-12-17 (93c005b9) plus 79 patches. The maintainer
# holds 76 reports and keeps patches 4 and 48 after upstream declined them.
# Patch 49 now covers only clocking block access through virtual interface
# expressions. See docs/notes/slang-patches.md for the history of each patch.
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
set(KIRIMASIM_SLANG_UPSTREAM_BASE 93c005b97e2b1b1898c65fb9f6259ca58bbbde87)
set(KIRIMASIM_SLANG_PIN fb260a86c2ed4f496b68a028ddaedd6a0220b91a)
FetchContent_Declare(
    slang
    GIT_REPOSITORY ${KIRIMASIM_SLANG_REPOSITORY}
    GIT_TAG ${KIRIMASIM_SLANG_PIN} # kirimasim-93c005b9-12
)
# A build directory keeps the local copy that it was once given: say so when
# that copy is no longer the pin.
if(FETCHCONTENT_SOURCE_DIR_SLANG)
    execute_process(
        COMMAND git -C ${FETCHCONTENT_SOURCE_DIR_SLANG} rev-parse HEAD
        OUTPUT_VARIABLE KIRIMASIM_SLANG_LOCAL OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(NOT KIRIMASIM_SLANG_LOCAL STREQUAL KIRIMASIM_SLANG_PIN)
        message(WARNING "slang comes from FETCHCONTENT_SOURCE_DIR_SLANG, at "
            "'${KIRIMASIM_SLANG_LOCAL}', which is not the pin ${KIRIMASIM_SLANG_PIN}")
    endif()
endif()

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
