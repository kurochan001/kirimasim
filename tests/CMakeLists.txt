# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

find_package(Python3 3.12 REQUIRED COMPONENTS Interpreter)

add_subdirectory(unit)
add_subdirectory(context)
add_subdirectory(suite)
add_subdirectory(dump_sir)
add_subdirectory(cli)
add_subdirectory(embed)
add_subdirectory(perf_counts)
add_subdirectory(tools)

# The libFuzzer target, with the fuzz preset only (tests/fuzz/).
option(KIRIMASIM_FUZZ "Build the libFuzzer target (the fuzz preset)" OFF)
if(KIRIMASIM_FUZZ)
    add_subdirectory(fuzz)
endif()
