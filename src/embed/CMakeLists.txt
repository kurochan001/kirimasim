# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# embed: the library that `kirimasim lib-create` makes (LIB_EXPORT_SPEC.md):
# its C entries over the model, and their generator.
# May depend on: sir, kernel, vm.
set(KIRIMA_ENTRY_ABI_HEADER ${CMAKE_CURRENT_SOURCE_DIR}/include/kirimasim/embed/entry_abi.h)
file(READ ${KIRIMA_ENTRY_ABI_HEADER} KIRIMA_ENTRY_ABI_TEXT)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${KIRIMA_ENTRY_ABI_HEADER})
configure_file(entry_abi_text.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/entry_abi_text.h @ONLY)

add_library(kirimasim_embed STATIC binding.cpp check.cpp core.cpp entry_abi.cpp generate.cpp)
# `kirimasim lib-create` links this archive into shared libraries
# (LIB_EXPORT_SPEC.md 1, embedding M1 proposal 3).
set_target_properties(kirimasim_embed PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(kirimasim_embed PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(kirimasim_embed PUBLIC kirimasim_sir kirimasim_kernel kirimasim_vm)
