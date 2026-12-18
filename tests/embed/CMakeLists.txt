# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# The exit test of embedding M1: libraries of two designs in one C host,
# compared with a direct run. The host takes the build's sanitizers.
string(TOUPPER "${CMAKE_BUILD_TYPE}" embed_build_type)
add_test(NAME embed/exit
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_exit_test.py
        --kirimasim $<TARGET_FILE:kirimasim>
        --cc ${CMAKE_C_COMPILER}
        --include ${PROJECT_SOURCE_DIR}/src/kernel/include
        "--flags=${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${embed_build_type}}")
set_tests_properties(embed/exit PROPERTIES LABELS Cli TIMEOUT 600)

# The names of a library under several roots, compared with direct runs
# that have the design there (LIB_EXPORT_SPEC.md 4, rule 8).
add_test(NAME embed/names
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_names_test.py
        --kirimasim $<TARGET_FILE:kirimasim>
        --cc ${CMAKE_C_COMPILER}
        --include ${PROJECT_SOURCE_DIR}/src/kernel/include
        "--flags=${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${embed_build_type}}")
set_tests_properties(embed/names PROPERTIES LABELS Cli TIMEOUT 600)

# The matrix of LIB_EXPORT_SPEC.md 7 with kirimasim as the host: each design
# under its testbench directly, and as a library under its wrapper (M2).
add_test(NAME embed/wrapper_matrix
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_wrapper_matrix.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(embed/wrapper_matrix PROPERTIES LABELS Cli TIMEOUT 1200)

# The same matrix with Verilator as the host (M3), where CMake finds it; the
# test is skipped without it. In a build with sanitizers the host links their
# runtimes (verilator_host.py).
find_program(KIRIMASIM_VERILATOR NAMES verilator)
add_test(NAME embed/wrapper_matrix_verilator
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_wrapper_matrix.py
        --kirimasim $<TARGET_FILE:kirimasim> --host=verilator
        --verilator=${KIRIMASIM_VERILATOR}
        --cxx ${CMAKE_CXX_COMPILER}
        "--flags=${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${embed_build_type}}")
set_tests_properties(embed/wrapper_matrix_verilator PROPERTIES
    LABELS Cli SKIP_RETURN_CODE 77 TIMEOUT 1800)

# The waveform matrix of M4 (WAVEFORM.md 8): the files of two instances of a
# library against direct runs that dump each instance, under both tiers of
# kirimasim and, where CMake finds it, Verilator.
add_test(NAME embed/wave_matrix
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_wave_matrix.py
        --kirimasim $<TARGET_FILE:kirimasim>
        --fst-decoder $<TARGET_FILE:kirimasim_fst_dependency>
        --verilator=${KIRIMASIM_VERILATOR}
        --cxx ${CMAKE_CXX_COMPILER}
        "--flags=${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${embed_build_type}}")
set_tests_properties(embed/wave_matrix PROPERTIES LABELS Cli TIMEOUT 1200)
