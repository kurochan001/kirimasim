# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# solver_adapter: the replaceable port for constraint solvers (CLAUDE.md). Its
# interface names no solver and is built in every configuration, so that the VM
# sees only it; the P5.3 prototype solves with Z3 (cmake/Z3Dependency.cmake),
# which only kirimasim_solver_adapter links, with KIRIMASIM_WITH_Z3.
add_library(kirimasim_solver_interface INTERFACE)
target_include_directories(kirimasim_solver_interface INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(KIRIMASIM_WITH_Z3)
    add_library(kirimasim_solver_adapter STATIC z3_bitvector.cpp)
    target_link_libraries(kirimasim_solver_adapter PUBLIC kirimasim_solver_interface PRIVATE libz3)
endif()
