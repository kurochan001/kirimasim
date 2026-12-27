# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# sir: SIR definitions, verifier and text format. Depends on nothing.
add_library(kirimasim_sir STATIC activation.cpp bin_value.cpp class_observation.cpp classes.cpp code_coverage.cpp constraints.cpp dpi.cpp frame_layout.cpp module_path.cpp monitor_reads.cpp nba.cpp pattern.cpp process_policy.cpp property_program.cpp records.cpp rename.cpp strength.cpp systasks.cpp text.cpp text_v1.cpp timescale.cpp timing_check.cpp types.cpp verified.cpp verify.cpp verify_syscall.cpp version.cpp violations.cpp)
# `kirimasim lib-create` links this archive into shared libraries
# (LIB_EXPORT_SPEC.md 1, embedding M1 proposal 3).
set_target_properties(kirimasim_sir PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(kirimasim_sir PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
