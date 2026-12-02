# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# solver_adapter: the replaceable port for constraint solvers (CLAUDE.md). The
# P5.3 prototype solves with Z3 (cmake/Z3Dependency.cmake); only this library
# links it, and the kernel will see only its C++ interface.
add_library(kirimasim_solver_adapter STATIC z3_bitvector.cpp)
target_include_directories(kirimasim_solver_adapter PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(kirimasim_solver_adapter PRIVATE libz3)
