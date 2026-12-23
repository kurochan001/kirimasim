# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# Profile-guided builds (docs/notes/release-pgo-proposal.md). Two builds make
# a release executable: one with KIRIMASIM_PROFILE_GENERATE, whose runs
# tools/record_profile.py merges into a file, and one that reads the file
# through KIRIMASIM_PROFILE_USE and optimizes across files with ThinLTO. A
# profile fits one compiler and one state of the sources, so it is made in
# each release build and never committed.
#
# Include this before the dependencies: slang runs in every simulation too.
option(KIRIMASIM_PROFILE_GENERATE "Build executables that record a profile while they run" OFF)
set(KIRIMASIM_PROFILE_USE "" CACHE FILEPATH
    "Profile of tools/record_profile.py to optimize with, together with ThinLTO")

if(KIRIMASIM_PROFILE_GENERATE AND KIRIMASIM_PROFILE_USE)
    message(FATAL_ERROR "KIRIMASIM_PROFILE_GENERATE and KIRIMASIM_PROFILE_USE are two builds")
endif()
if((KIRIMASIM_PROFILE_GENERATE OR KIRIMASIM_PROFILE_USE) AND
   NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "The profile options need Clang, not ${CMAKE_CXX_COMPILER_ID}")
endif()

if(KIRIMASIM_PROFILE_GENERATE)
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-fprofile-instr-generate>")
    add_link_options(-fprofile-instr-generate)
elseif(KIRIMASIM_PROFILE_USE)
    if(NOT EXISTS "${KIRIMASIM_PROFILE_USE}")
        message(FATAL_ERROR "KIRIMASIM_PROFILE_USE: no file ${KIRIMASIM_PROFILE_USE}")
    endif()
    # Code that no recorded run reached is normal, and so is a file built
    # here but not for the recording (the tests).
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-flto=thin;-fprofile-instr-use=${KIRIMASIM_PROFILE_USE};-Wno-profile-instr-unprofiled;-Wno-profile-instr-out-of-date>")
    add_link_options(-flto=thin)
endif()
