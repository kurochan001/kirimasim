# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# embed: the library that `kirimasim lib-create` makes (LIB_EXPORT_SPEC.md):
# its C entries over the model, and their generator.
# May depend on: sir, kernel, vm.
add_library(kirimasim_embed STATIC core.cpp)
target_include_directories(kirimasim_embed PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(kirimasim_embed PUBLIC kirimasim_sir kirimasim_kernel kirimasim_vm)
