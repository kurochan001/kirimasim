# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# vm: tier 1, bytecode generation and interpretation.
# May depend on: sir, kernel, and the interface of solver_adapter.
add_library(kirimasim_vm STATIC vm.cpp native_check.cpp activation_environment.cpp scoped_reference.cpp
    heap_plan.cpp object_values.cpp constraint_problem.cpp)
target_include_directories(kirimasim_vm PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(kirimasim_vm PUBLIC kirimasim_sir kirimasim_kernel kirimasim_solver_interface)
