# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# The tests of state and Contexts (RUNTIME_ABI.md 9.8; TEST_SUITE.md, list
# of required tests). Every preset runs them; the tsan preset runs only
# these (CMakePresets.json).
find_package(Threads REQUIRED)

add_executable(kirimasim_island_workers island_workers.cpp)
target_link_libraries(kirimasim_island_workers PRIVATE kirimasim_kernel Threads::Threads)
add_test(NAME context_island_workers COMMAND kirimasim_island_workers)
set_tests_properties(context_island_workers PROPERTIES LABELS Context)

# P7 G9. The complete check uses the two external inputs of the exit
# measurements. Without them, run the bundled members of the same set.
set(KIRIMASIM_G9_SUITE "" CACHE PATH "kirimasim-tests checkout for P7 G9")
set(KIRIMASIM_G9_IBEX "" CACHE PATH "P3 Ibex inputs with tb.sv and verilog/ for P7 G9")
set(name_table_inputs)
if(KIRIMASIM_G9_SUITE OR KIRIMASIM_G9_IBEX)
    if(NOT KIRIMASIM_G9_SUITE OR NOT KIRIMASIM_G9_IBEX)
        message(FATAL_ERROR "Set both KIRIMASIM_G9_SUITE and KIRIMASIM_G9_IBEX for P7 G9")
    endif()
    list(APPEND name_table_inputs --suite "${KIRIMASIM_G9_SUITE}" --ibex "${KIRIMASIM_G9_IBEX}")
endif()
add_executable(kirimasim_name_table name_table.cpp
    ${PROJECT_SOURCE_DIR}/src/driver/native_model.cpp
    ${PROJECT_SOURCE_DIR}/src/driver/child_process.cpp)
target_include_directories(kirimasim_name_table PRIVATE
    ${PROJECT_SOURCE_DIR}/src/front ${PROJECT_SOURCE_DIR}/src/driver
    ${PROJECT_BINARY_DIR}/src/driver/generated)
target_link_libraries(kirimasim_name_table PRIVATE kirimasim_front slang::slang
    kirimasim_vm kirimasim_codegen kirimasim_kernel ${CMAKE_DL_LIBS} Threads::Threads)
add_test(NAME context_name_table
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_name_table.py
        $<TARGET_FILE:kirimasim_name_table> ${CMAKE_CXX_COMPILER} ${name_table_inputs})
set_tests_properties(context_name_table PROPERTIES LABELS Context TIMEOUT 1200)

add_executable(kirimasim_context_tests context_test.cpp)
target_link_libraries(kirimasim_context_tests PRIVATE
    kirimasim_front kirimasim_vm kirimasim_kernel kirimasim_sir Threads::Threads)
target_compile_definitions(kirimasim_context_tests PRIVATE
    KIRIMASIM_CONTEXT_DESIGNS="${CMAKE_CURRENT_SOURCE_DIR}/designs")

foreach(mode sequential parallel churn)
    add_test(NAME context_${mode} COMMAND kirimasim_context_tests ${mode})
    set_tests_properties(context_${mode} PROPERTIES LABELS Context)
endforeach()
# front on several threads at once (RUNTIME_ABI.md 9.7); it fails under
# ThreadSanitizer while slang's Driver writes its colour flags (#32).
add_test(NAME front_parallel COMMAND kirimasim_context_tests front)
set_tests_properties(front_parallel PROPERTIES LABELS Context)

# The stop before the stack of the running thread runs out (RUNTIME_ABI.md
# 5): each case runs on a thread of the stack size it names.
add_executable(kirimasim_stack_tests stack_test.cpp)
target_link_libraries(kirimasim_stack_tests PRIVATE
    kirimasim_front kirimasim_vm kirimasim_kernel kirimasim_sir Threads::Threads)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/stack)
target_compile_definitions(kirimasim_stack_tests PRIVATE
    KIRIMASIM_STACK_DIR="${CMAKE_CURRENT_BINARY_DIR}/stack")
foreach(case front_small front_large function_small function_large task_small task_large
        guard_small guard_large deferred_small deferred_large default_thread
        class_static_unit_thread class_static_package_thread class_static_module_thread
        front_first guard_first class_static_first)
    add_test(NAME stack_${case} COMMAND kirimasim_stack_tests ${case})
    # Recursion 10000 deep is slow with the fake stacks of AddressSanitizer's
    # check of use after return (as in tests/suite/CMakeLists.txt).
    set_tests_properties(stack_${case} PROPERTIES LABELS Context
        ENVIRONMENT "ASAN_OPTIONS=detect_stack_use_after_return=0")
endforeach()

# Compile the model separately so an accidental C++ kernel call cannot link.
add_library(kirimasim_abi_model SHARED kernel_abi_model.cpp kernel_value_model.c kernel_severity_model.c kernel_io_model.c kernel_reference_model.c kernel_process_model.c kernel_scalar_task_model.c kernel_presentation_model.c kernel_container_model.c kernel_object_event_model.c kernel_signal_task_model.c kernel_observation_model.c kernel_net_model.c kernel_text_model.c kernel_foreign_model.c kernel_place_model.c)
target_include_directories(kirimasim_abi_model PRIVATE ${PROJECT_SOURCE_DIR}/src/kernel/include)
set_target_properties(kirimasim_abi_model PROPERTIES CXX_STANDARD 20 C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(kirimasim_abi_model PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions;-fno-rtti>)
endif()
add_library(kirimasim_abi_module MODULE kernel_module_fixture.cpp)
target_include_directories(kirimasim_abi_module PRIVATE ${PROJECT_SOURCE_DIR}/src/kernel/include)
set_target_properties(kirimasim_abi_module PROPERTIES CXX_STANDARD 20
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(kirimasim_abi_module PRIVATE -fno-exceptions -fno-rtti)
endif()
add_executable(kirimasim_abi_host kernel_abi_host.cpp kernel_module_check.cpp kernel_waiting_task_check.cpp kernel_value_check.cpp kernel_severity_check.cpp kernel_io_check.cpp kernel_reference_check.cpp kernel_process_check.cpp kernel_scalar_task_check.cpp kernel_container_check.cpp kernel_object_event_check.cpp kernel_signal_task_check.cpp kernel_foreign_check.cpp)
target_link_libraries(kirimasim_abi_host PRIVATE kirimasim_abi_model kirimasim_front kirimasim_vm kirimasim_analysis ${CMAKE_DL_LIBS})
add_dependencies(kirimasim_abi_host kirimasim_abi_module)
add_test(NAME context_kernel_abi COMMAND kirimasim_abi_host $<TARGET_FILE:kirimasim_abi_module>)
set_tests_properties(context_kernel_abi PROPERTIES LABELS Context
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/model)

add_executable(kirimasim_emitted_island emitted_island.cpp)
target_link_libraries(kirimasim_emitted_island PRIVATE kirimasim_front kirimasim_codegen
    kirimasim_vm ${CMAKE_DL_LIBS})
add_test(NAME context_emitted_island COMMAND Python3::Interpreter
    ${CMAKE_CURRENT_SOURCE_DIR}/run_emitted_island.py $<TARGET_FILE:kirimasim_emitted_island>
    ${CMAKE_CXX_COMPILER} ${PROJECT_SOURCE_DIR})
set_tests_properties(context_emitted_island PROPERTIES LABELS Context)
add_test(NAME context_parallel_islands COMMAND Python3::Interpreter
    ${CMAKE_CURRENT_SOURCE_DIR}/run_parallel_islands.py $<TARGET_FILE:kirimasim_emitted_island>
    ${CMAKE_CXX_COMPILER} ${PROJECT_SOURCE_DIR})
set_tests_properties(context_parallel_islands PROPERTIES LABELS Context)

if(KIRIMASIM_DPI_FIBER)
    add_executable(kirimasim_dpi_task_handoff dpi_task_handoff.cpp dpi_task_model.c)
    target_link_libraries(kirimasim_dpi_task_handoff PRIVATE kirimasim_kernel Threads::Threads)
    add_test(NAME context_dpi_task_handoff COMMAND kirimasim_dpi_task_handoff)
    set_tests_properties(context_dpi_task_handoff PROPERTIES LABELS Context)
endif()

if(KIRIMASIM_DPI_FIBER)
    add_executable(kirimasim_dpi_resume_thread dpi_resume_thread.cpp dpi_resume_model.c)
    target_link_libraries(kirimasim_dpi_resume_thread PRIVATE kirimasim_front kirimasim_vm Threads::Threads)
    add_test(NAME context_resume_thread COMMAND kirimasim_dpi_resume_thread)
    set_tests_properties(context_resume_thread PROPERTIES LABELS Context
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/model)
endif()

# Every executable of the Context tests, which the tsan preset builds and
# runs; a new test adds its executable here.
add_custom_target(kirimasim_context_all)
add_dependencies(kirimasim_context_all kirimasim_context_tests kirimasim_stack_tests
    kirimasim_island_workers kirimasim_name_table
    kirimasim_abi_host kirimasim_emitted_island)
if(KIRIMASIM_DPI_FIBER)
    add_dependencies(kirimasim_context_all kirimasim_dpi_task_handoff kirimasim_dpi_resume_thread)
endif()
