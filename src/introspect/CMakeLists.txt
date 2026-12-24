# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

add_library(kirimasim_introspect STATIC builder.cpp flow.cpp render.cpp schematic.cpp)
target_include_directories(kirimasim_introspect PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(kirimasim_introspect PRIVATE kirimasim_sir slang::slang)
