# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

option(KIRIMASIM_WITH_DPI "Build the foreign function call interface for DPI-C" ON)
if(NOT KIRIMASIM_WITH_DPI)
    return()
endif()

# The official release of commit ddd2fe13ee32da9b41fbcc68e03bf2854b25d1c5
# contains configure. No autotools regeneration or system libffi is needed.
FetchContent_Declare(libffi
    URL https://github.com/libffi/libffi/releases/download/v3.8.2/libffi-3.8.2.tar.gz
    URL_HASH SHA256=a699fda2b090c4b46cb79cf60c4dacfce480eb05742c0de66acf3af174a47f92
    SOURCE_SUBDIR kirimasim-cmake-wrapper)
FetchContent_MakeAvailable(libffi)
include(ExternalProject)
find_program(KIRIMASIM_MAKE NAMES gmake make REQUIRED)
set(ffi_prefix "${CMAKE_BINARY_DIR}/dpi-ffi")
set(ffi_archive "${ffi_prefix}/lib/libffi.a")
file(MAKE_DIRECTORY "${ffi_prefix}/include")
string(TOUPPER "${CMAKE_BUILD_TYPE}" ffi_config)
set(ffi_flags "${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${ffi_config}}")
if(CMAKE_SYSROOT)
    string(APPEND ffi_flags " --sysroot=\"${CMAKE_SYSROOT}\"")
elseif(APPLE AND CMAKE_OSX_SYSROOT)
    string(APPEND ffi_flags " -isysroot \"${CMAKE_OSX_SYSROOT}\"")
endif()
foreach(arch IN LISTS CMAKE_OSX_ARCHITECTURES)
    string(APPEND ffi_flags " -arch ${arch}")
endforeach()
if(CMAKE_OSX_DEPLOYMENT_TARGET)
    string(APPEND ffi_flags " -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")
endif()
if(CMAKE_C_COMPILER_TARGET)
    string(APPEND ffi_flags " --target=${CMAKE_C_COMPILER_TARGET}")
endif()
set(ffi_host)
if(CMAKE_CROSSCOMPILING)
    if(CMAKE_C_COMPILER_TARGET)
        set(ffi_host "--host=${CMAKE_C_COMPILER_TARGET}")
    elseif(APPLE)
        set(ffi_host "--host=${CMAKE_SYSTEM_PROCESSOR}-apple-darwin")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(ffi_host "--host=${CMAKE_SYSTEM_PROCESSOR}-linux-gnu")
    endif()
endif()

ExternalProject_Add(kirimasim_build_ffi
    SOURCE_DIR "${libffi_SOURCE_DIR}"
    BINARY_DIR "${CMAKE_BINARY_DIR}/dpi-ffi-build"
    DOWNLOAD_COMMAND "" UPDATE_COMMAND ""
    CONFIGURE_COMMAND ${CMAKE_COMMAND} -E env "CC=${CMAKE_C_COMPILER}" "CFLAGS=${ffi_flags}"
        "AR=${CMAKE_AR}" "RANLIB=${CMAKE_RANLIB}"
        <SOURCE_DIR>/configure "--prefix=${ffi_prefix}" "--libdir=${ffi_prefix}/lib"
        --disable-shared --enable-static --disable-docs --with-pic ${ffi_host}
    BUILD_COMMAND ${KIRIMASIM_MAKE}
    INSTALL_COMMAND ${KIRIMASIM_MAKE} install
    INSTALL_BYPRODUCTS "${ffi_archive}" "${ffi_prefix}/include/ffi.h" "${ffi_prefix}/include/ffitarget.h")
add_library(kirimasim_ffi STATIC IMPORTED GLOBAL)
set_target_properties(kirimasim_ffi PROPERTIES IMPORTED_LOCATION "${ffi_archive}"
    INTERFACE_INCLUDE_DIRECTORIES "${ffi_prefix}/include")
add_dependencies(kirimasim_ffi kirimasim_build_ffi)
