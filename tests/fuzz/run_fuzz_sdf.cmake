# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# The SDF files of the matrix as seeds: each once through the target, then
# a fixed number of mutated inputs from a fixed seed, so that a run is the
# same each time on one binary.
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/seeds" "${WORK_DIR}/corpus" "${WORK_DIR}/findings")
execute_process(COMMAND "${PYTHON}" "${GENERATOR}" --output "${WORK_DIR}/matrix"
        --seeds "${WORK_DIR}/seeds"
    RESULT_VARIABLE status)
if(NOT "${status}" STREQUAL "0")
    message(FATAL_ERROR "the SDF matrix did not generate: ${status}")
endif()
file(GLOB seeds "${WORK_DIR}/seeds/*")
execute_process(COMMAND "${FUZZ_BINARY}" "-artifact_prefix=${WORK_DIR}/findings/" ${seeds}
    RESULT_VARIABLE status)
if(NOT "${status}" STREQUAL "0")
    message(FATAL_ERROR "an SDF seed failed: ${status}")
endif()
execute_process(COMMAND "${FUZZ_BINARY}" -runs=50000 -seed=1 -max_len=4096
        "-artifact_prefix=${WORK_DIR}/findings/" "${WORK_DIR}/corpus" "${WORK_DIR}/seeds"
    RESULT_VARIABLE status)
if(NOT "${status}" STREQUAL "0")
    message(FATAL_ERROR "SDF fuzzing found an input: ${status}")
endif()
