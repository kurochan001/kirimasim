# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# kernel: the execution kernel shared by every execution tier.
# Depends on no other kirimasim library; FST is a private external dependency.
# Public headers remain C++20 and do not expose the external C API.
add_library(kirimasim_kernel STATIC severity.cpp execution.cpp execution_abi.cpp model_abi.cpp run_policy.cpp run_policy_abi.cpp place_abi.cpp foreign_abi.cpp text_abi.cpp net_abi.cpp observation_abi.cpp abi.cpp services.cpp task_abi.cpp signal_abi.cpp event_abi.cpp object_abi.cpp container_abi.cpp presentation_abi.cpp scalar_task_abi.cpp value_abi.cpp io_abi.cpp process_abi.cpp reference_abi.cpp model_references.cpp model_resources.cpp activation.cpp assertion.cpp clocking.cpp clock_domain.cpp island_pool.cpp level.cpp counters.cpp coverage.cpp coverage_clock.cpp dump.cpp dump_ports.cpp files.cpp format.cpp heap.cpp associative.cpp objects.cpp managed_event.cpp managed_event_runtime.cpp memfile.cpp module_path.cpp timing_check.cpp negative_timing.cpp gate_delay.cpp load_point.cpp sdf_reader.cpp sdf_annotate.cpp nba.cpp nba_event.cpp pattern.cpp free_variables.cpp property_engine.cpp random.cpp job_queues.cpp logic_array.cpp scan.cpp sim.cpp stack.cpp
    store.cpp net_write.cpp dpi_array.cpp dpi_array_access.cpp dpi_scopes.cpp dpi_task.cpp vpi.cpp vpi_value.cpp vpi_array.cpp vpi_api.cpp vpi_model.cpp vpi_running.cpp vpi_class.cpp vpi_container.cpp vpi_connect.cpp vpi_delay.cpp vpi_coverage.cpp vpi_expression.cpp vpi_aggregate.cpp vpi_interconnect.cpp vpi_assertion.cpp vpi_statement.cpp strength_network.cpp strength_drivers.cpp strength_wait.cpp strength_display.cpp strength_store.cpp strength_publication.cpp strings.cpp udp.cpp wide.cpp)
target_sources(kirimasim_kernel PRIVATE expression_coverage.cpp fsm_coverage.cpp coverage_access.cpp coverage_load.cpp)
# `kirimasim lib-create` links this archive into shared libraries
# (LIB_EXPORT_SPEC.md 1, embedding M1 proposal 3).
set_target_properties(kirimasim_kernel PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(KIRIMASIM_DPI_FIBER)
    target_sources(kirimasim_kernel PRIVATE dpi_fiber.S)
    set_source_files_properties(dpi_task.cpp PROPERTIES COMPILE_DEFINITIONS KIRIMASIM_DPI_FIBER=1)
endif()
target_include_directories(kirimasim_kernel PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(kirimasim_kernel PRIVATE
    KIRIMASIM_DEEP_CHECKS=$<BOOL:${KIRIMASIM_DEEP_CHECKS}>)
target_link_libraries(kirimasim_kernel PRIVATE kirimasim::fstapi)
