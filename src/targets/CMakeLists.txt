# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# The version in each table names this source and the slang pin.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS producer.cpp)
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/producer.cpp" generator_hash)
add_library(kirimasim_targets STATIC producer.cpp)
target_include_directories(kirimasim_targets PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(kirimasim_targets PRIVATE
    GENERATOR_HASH="${generator_hash}" SLANG_PIN="${KIRIMASIM_SLANG_PIN}")
# analysis: the SHA-256 of the design.
target_link_libraries(kirimasim_targets PRIVATE slang::slang kirimasim_analysis)
