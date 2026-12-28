# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# front: drives slang and lowers its elaboration result to SIR.
# May depend on: slang, sir.
add_library(kirimasim_front STATIC front.cpp lower_code_coverage.cpp lower_fsm.cpp fsm_pragmas.cpp lower_coverage.cpp lower_declared_bins.cpp lower_block_event.cpp lower_covergroup_inheritance.cpp lower_cross.cpp coverage_real.cpp foreign.cpp lower_foreign.cpp object_model.cpp lower_vpi_value.cpp lower_class.cpp lower.cpp lower_nba.cpp lower_capture.cpp lower_dump.cpp lower_expr.cpp lower_select.cpp lower_stream.cpp lower_stream_range.cpp lower_random.cpp lower_scope_random.cpp constraint_words.cpp lower_constraint_call.cpp lower_constraint_names.cpp lower_made_method.cpp lower_object_stream.cpp lower_assign.cpp
    lower_scan.cpp lower_dump_ports.cpp lower_job_queue.cpp lower_logic_array.cpp lower_memory_file.cpp lower_place.cpp lower_system.cpp lower_stmt.cpp lower_randsequence.cpp
    lower_struct.cpp lower_strength.cpp lower_strength_format.cpp lower_module_path.cpp lower_timing_check.cpp lower_gate_delay.cpp lower_net_array.cpp lower_net_ports.cpp lower_forced_ports.cpp lower_nettype.cpp lower_interconnect.cpp lower_clocking.cpp lower_sampled.cpp lower_predicate_function.cpp lower_assertion.cpp lower_joined_writes.cpp lower_interface.cpp lower_sub.cpp lower_dpi.cpp lower_container.cpp lower_key.cpp lower_array.cpp lower_elements.cpp lower_bitstream.cpp lower_match.cpp lower_missing.cpp lower_union.cpp lower_pattern.cpp stack.cpp type_name.cpp query_checks.cpp compilation_order.cpp subroutine_effects.cpp constructor_checks.cpp virtual_methods.cpp extern_methods.cpp driver_checks.cpp lower_query.cpp text_diagnostics.cpp)
target_include_directories(kirimasim_front PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(kirimasim_front PUBLIC kirimasim_sir PRIVATE slang::slang)
