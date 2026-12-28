# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# driver: the kirimasim executable (command line, build cache, tier choice).
# May depend on every library.
string(SUBSTRING "${KIRIMASIM_SLANG_PIN}" 0 8 slang_pin_short)
configure_file(build_info.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/build_info.h @ONLY)

# The installed executable can build a native module on its own. Embed the
# transitive headers of generated code and fingerprint the full public ABI.
set(kernel_headers "${CMAKE_CURRENT_SOURCE_DIR}/../kernel/include/kirimasim/kernel")
file(GLOB public_headers CONFIGURE_DEPENDS "${kernel_headers}/*.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${public_headers})
set(header_hashes "")
foreach(header IN LISTS public_headers)
    get_filename_component(name "${header}" NAME)
    file(SHA256 "${header}" digest)
    string(APPEND header_hashes "${name}:${digest}\n")
endforeach()
string(SHA256 public_digest "${header_hashes}")
set(embedded_headers "")
foreach(name IN ITEMS abi.h code_coverage_abi.h waiting_task_abi.h violation_abi.h model_abi.h shared_body_abi.h process_abi.h severity_abi.h io_abi.h value_abi.h signal_abi.h event_abi.h resource_abi.h scalar_task_abi.h w4.h w4ops.h bits.h udp.h)
    file(READ "${kernel_headers}/${name}" content)
    string(APPEND embedded_headers "{\"${name}\", R\"KHDR(${content})KHDR\"},\n")
endforeach()
configure_file(native_headers.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/native_headers.h @ONLY)

# lib-create links kirimasim's own archives into each library (LIB_EXPORT_SPEC.md
# 1), so it builds with the compilers that built them and the flags that
# choose their C++ runtime and sanitizers. The archive paths are known only
# at generation time.
string(TOUPPER "${CMAKE_BUILD_TYPE}" lib_build_type)
separate_arguments(lib_flags UNIX_COMMAND
    "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${lib_build_type}} ${CMAKE_SHARED_LINKER_FLAGS}")
list(FILTER lib_flags INCLUDE REGEX "^(-fsanitize|-fno-sanitize|-stdlib=|--gcc-toolchain=|--target=)")
list(REMOVE_DUPLICATES lib_flags)
if(CMAKE_OSX_SYSROOT)
    list(APPEND lib_flags -isysroot "${CMAKE_OSX_SYSROOT}")
endif()
# A library keeps only its entries global (LIB_EXPORT_SPEC.md 1). GCC gives
# inline variables and the static data of templates the binding
# STB_GNU_UNIQUE: objcopy left such symbols global in lib<name>.a (GCC 13 in
# CI, 2026-12-07), and the dynamic linker joins them across libraries loaded
# with RTLD_LOCAL. So the archives that a library holds, and the generated
# code that lib-create compiles with these flags, are compiled without it.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    foreach(target IN ITEMS kirimasim_embed kirimasim_vm kirimasim_sir kirimasim_kernel)
        target_compile_options(${target} PRIVATE -fno-gnu-unique)
    endforeach()
    list(APPEND lib_flags -fno-gnu-unique)
endif()
set(lib_flags_text "")
foreach(flag IN LISTS lib_flags)
    string(APPEND lib_flags_text "\"${flag}\", ")
endforeach()
set(lib_archives_text "")
foreach(target IN ITEMS kirimasim_embed kirimasim_vm kirimasim_sir kirimasim_kernel kirimasim_fstapi)
    string(APPEND lib_archives_text "\"$<TARGET_FILE:${target}>\", ")
endforeach()
set(lib_system_text "\"$<TARGET_FILE:ZLIB::ZLIB>\", \"$<TARGET_FILE:BZip2::BZip2>\", ")
if(NOT APPLE)
    string(APPEND lib_system_text "\"-lpthread\", \"-ldl\", \"-lm\", ")
endif()
set(lib_objcopy "")
if(CMAKE_OBJCOPY)
    set(lib_objcopy "${CMAKE_OBJCOPY}")
endif()
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../kernel/include/svdpi.h" lib_svdpi_text)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/../kernel/include/svdpi.h")
configure_file(lib_toolchain.h.in ${CMAKE_CURRENT_BINARY_DIR}/lib_toolchain.h.gen @ONLY)
file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/lib_toolchain.h
    INPUT ${CMAKE_CURRENT_BINARY_DIR}/lib_toolchain.h.gen)

add_executable(kirimasim main.cpp result.cpp wave_capture.cpp coverage_file.cpp json_reader.cpp native_model.cpp race_files.cpp race_trace.cpp stop_dialogue.cpp tier_report.cpp vpi_loader.cpp dpi_loader.cpp lib_create.cpp child_process.cpp)
set_target_properties(kirimasim PROPERTIES ENABLE_EXPORTS ON)
# DPI-C libraries and VPI plugins call these functions, and nothing in the
# executable does, so ThinLTO on macOS removes them unless the linker is told
# to export them (docs/notes/release-pgo-proposal.md, section 2).
if(APPLE AND KIRIMASIM_PROFILE_USE)
    target_link_options(kirimasim PRIVATE
        "LINKER:-exported_symbol,_main"
        "LINKER:-exported_symbol,_sv[A-Z]*"
        "LINKER:-exported_symbol,_vpi_*")
endif()
target_link_libraries(kirimasim PRIVATE ${CMAKE_DL_LIBS})
target_include_directories(kirimasim PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
# sir and analysis come in through front, vm and codegen.
target_link_libraries(kirimasim PRIVATE
    kirimasim_front
    kirimasim_introspect
    kirimasim_vm
    kirimasim_codegen
    kirimasim_embed
    kirimasim_kernel)

# The constraint solver of randomize() beyond K7's bound (P5.3), in a build
# with KIRIMASIM_WITH_Z3.
if(KIRIMASIM_WITH_Z3)
    target_link_libraries(kirimasim PRIVATE kirimasim_solver_adapter)
    target_compile_definitions(kirimasim PRIVATE KIRIMASIM_WITH_Z3=1)
endif()

# libffi is private to the driver. The VM sees only the call interface.
if(KIRIMASIM_WITH_DPI)
    target_sources(kirimasim PRIVATE dpi_call.cpp dpi_export_adapter.cpp uvm_dpi.cpp uvm_hdl.cpp)
    target_link_libraries(kirimasim PRIVATE kirimasim_ffi)
    target_compile_definitions(kirimasim PRIVATE KIRIMASIM_WITH_DPI=1)
endif()

# A separate executable: the simulator does not need the tables that it writes.
add_executable(unr-targets unr_targets.cpp)
target_link_libraries(unr-targets PRIVATE kirimasim_targets)
