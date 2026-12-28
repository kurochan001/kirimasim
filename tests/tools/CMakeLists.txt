# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

add_test(NAME tools/gen_hidden_virtual_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_hidden_virtual_matrix.py --check)
set_tests_properties(tools/gen_hidden_virtual_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_matching_specialization_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_matching_specialization_matrix.py --check)
set_tests_properties(tools/gen_matching_specialization_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_associative_element_type_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_element_type_matrix.py --check)
set_tests_properties(tools/gen_associative_element_type_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_missing_element_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_missing_element_matrix.py --check)
set_tests_properties(tools/gen_missing_element_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_missing_reference_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_missing_reference_matrix.py --check)
set_tests_properties(tools/gen_missing_reference_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_real_event_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_real_event_matrix.py --check)
set_tests_properties(tools/gen_real_event_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_string_event_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_string_event_matrix.py --check)
set_tests_properties(tools/gen_string_event_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_nba_control_type_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_nba_control_type_matrix.py --check)
set_tests_properties(tools/gen_nba_control_type_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_trigger_control_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_trigger_control_matrix.py --check)
set_tests_properties(tools/gen_trigger_control_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_random_hook_call_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_random_hook_call_matrix.py --check)
set_tests_properties(tools/gen_random_hook_call_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_implicit_event_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_implicit_event_matrix.py --check)
set_tests_properties(tools/gen_implicit_event_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_isunbounded_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_isunbounded_matrix.py --check)
set_tests_properties(tools/gen_isunbounded_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_random_interface_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_random_interface_matrix.py --check)
set_tests_properties(tools/gen_random_interface_matrix PROPERTIES LABELS Tools)

# The designs that the release build's profile is recorded with.
add_test(NAME tools/record_profile_designs
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/record_profile.py --check)
set_tests_properties(tools/record_profile_designs PROPERTIES LABELS Tools)
add_test(NAME tools/gen_random_named_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_random_named_matrix.py --check)
set_tests_properties(tools/gen_random_named_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/fuzz_corpus
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_fuzz_corpus.py)
set_tests_properties(tools/fuzz_corpus PROPERTIES LABELS Tools)

add_test(NAME tools/gen_class_implicit_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_class_implicit_matrix.py --check)
set_tests_properties(tools/gen_class_implicit_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_star_container_function_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_star_container_function_matrix.py --check)
set_tests_properties(tools/gen_star_container_function_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_class_task_cast_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_class_task_cast_matrix.py --check)
set_tests_properties(tools/gen_class_task_cast_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_partial_inout_port_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_partial_inout_port_matrix.py --check)
set_tests_properties(tools/gen_partial_inout_port_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_converting_port_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_converting_port_matrix.py --check)
set_tests_properties(tools/gen_converting_port_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_class_observer_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_class_observer_matrix.py --check)
set_tests_properties(tools/gen_class_observer_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_port_kind_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_port_kind_matrix.py --check)
set_tests_properties(tools/gen_port_kind_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_array_element_port_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_array_element_port_matrix.py --check)
set_tests_properties(tools/gen_array_element_port_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_override_initial_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_override_initial_matrix.py --check)
set_tests_properties(tools/gen_override_initial_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_value_row_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_value_row_matrix.py --check)
set_tests_properties(tools/gen_value_row_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_row_member_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_row_member_matrix.py --check)
set_tests_properties(tools/gen_row_member_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_element_mode_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_element_mode_matrix.py --check)
set_tests_properties(tools/gen_element_mode_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_static_random_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_static_random_matrix.py --check)
set_tests_properties(tools/gen_static_random_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_implicit_triggered_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_implicit_triggered_matrix.py --check)
set_tests_properties(tools/gen_implicit_triggered_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_sva_real_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sva_real_matrix.py --check)
set_tests_properties(tools/gen_sva_real_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_queue_append_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_queue_append_matrix.py --check)
set_tests_properties(tools/gen_queue_append_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_aggregate_nba_capture_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_aggregate_nba_capture_matrix.py --check)
set_tests_properties(tools/gen_aggregate_nba_capture_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_repeated_event_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_repeated_event_matrix.py --check)
set_tests_properties(tools/gen_repeated_event_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_container_sequence_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_container_sequence_matrix.py --check)
set_tests_properties(tools/gen_container_sequence_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_container_conditional_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_container_conditional_matrix.py --check)
set_tests_properties(tools/gen_container_conditional_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_dynamic_container_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_dynamic_container_matrix.py --check)
set_tests_properties(tools/gen_dynamic_container_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_named_event_wait_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_named_event_wait_matrix.py --check)
set_tests_properties(tools/gen_named_event_wait_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_nested_packed_target_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_nested_packed_target_matrix.py --check)
set_tests_properties(tools/gen_nested_packed_target_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_delayed_nba_stream_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_delayed_nba_stream_matrix.py --check)
set_tests_properties(tools/gen_delayed_nba_stream_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_delayed_nba_aggregate_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_delayed_nba_aggregate_matrix.py --check)
set_tests_properties(tools/gen_delayed_nba_aggregate_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_blocking_aggregate_timing_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_blocking_aggregate_timing_matrix.py --check)
set_tests_properties(tools/gen_blocking_aggregate_timing_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_wide_gate_side_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_wide_gate_side_matrix.py --check)
set_tests_properties(tools/gen_wide_gate_side_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_fork_declaration_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_fork_declaration_matrix.py --check)
set_tests_properties(tools/gen_fork_declaration_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_wide_udp_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_wide_udp_matrix.py --check)
set_tests_properties(tools/gen_wide_udp_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/fork_declaration_boundary
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_fork_declaration_boundary.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/fork_declaration_boundary PROPERTIES LABELS Tools)

add_test(NAME tools/delayed_gate_boundary
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_delayed_gate_boundary.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/delayed_gate_boundary PROPERTIES LABELS Tools)

add_test(NAME tools/gen_delayed_nba_target_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_delayed_nba_target_matrix.py --check)
set_tests_properties(tools/gen_delayed_nba_target_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_program_execution_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_program_execution_matrix.py --check)
set_tests_properties(tools/gen_program_execution_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/bounded_binary
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_bounded_binary.py)
set_tests_properties(tools/bounded_binary PROPERTIES LABELS Tools)

add_test(NAME tools/slang_patch_ledger
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_slang_patches.py)
set_tests_properties(tools/slang_patch_ledger PROPERTIES LABELS Tools)

add_test(NAME tools/local_ci_compilers
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_local_ci_compilers.py)
set_tests_properties(tools/local_ci_compilers PROPERTIES LABELS Tools)

add_test(NAME tools/gen_ref_memfile_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_ref_memfile_matrix.py --check)
set_tests_properties(tools/gen_ref_memfile_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_memory_place_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_memory_place_matrix.py --check)
set_tests_properties(tools/gen_memory_place_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_predicate_function_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_predicate_function_matrix.py --check)
set_tests_properties(tools/gen_predicate_function_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_sampled_operand_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sampled_operand_matrix.py --check)
set_tests_properties(tools/gen_sampled_operand_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_clock_term_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_clock_term_matrix.py --check)
set_tests_properties(tools/gen_clock_term_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_bounds_check_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_bounds_check_matrix.py --check)
set_tests_properties(tools/gen_bounds_check_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_runtime_string_format_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_runtime_string_format_matrix.py --check)
set_tests_properties(tools/gen_runtime_string_format_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_runtime_plusargs_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_runtime_plusargs_matrix.py --check)
set_tests_properties(tools/gen_runtime_plusargs_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_runtime_scan_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_runtime_scan_matrix.py --check)
set_tests_properties(tools/gen_runtime_scan_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_property_nba_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_property_nba_matrix.py --check)
set_tests_properties(tools/gen_property_nba_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_null_conditional_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_null_conditional_matrix.py --check)
set_tests_properties(tools/gen_null_conditional_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_scan_caller_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_scan_caller_matrix.py --check)
set_tests_properties(tools/gen_scan_caller_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_wide_unpack_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_wide_unpack_matrix.py --check)
set_tests_properties(tools/gen_wide_unpack_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_enum_step_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_enum_step_matrix.py --check)
set_tests_properties(tools/gen_enum_step_matrix PROPERTIES LABELS Tools)

# The judging tools must fail when they should (TEST_SUITE.md).
add_test(NAME tools/negative_controls
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_tool_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/negative_controls PROPERTIES LABELS Tools)

# Generated tests must match their generator (TEST_SUITE.md).
add_test(NAME tools/gen_for_omitted_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_for_omitted_matrix.py --check)
set_tests_properties(tools/gen_for_omitted_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_mintypmax_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_mintypmax_matrix.py --check)
set_tests_properties(tools/gen_mintypmax_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_net_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_net_matrix.py --check)
set_tests_properties(tools/gen_net_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_sign_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sign_matrix.py --check)
set_tests_properties(tools/gen_sign_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_assign_op_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_assign_op_matrix.py --check)
set_tests_properties(tools/gen_assign_op_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_resolution_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_resolution_matrix.py --check)
set_tests_properties(tools/gen_resolution_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_violation_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_violation_matrix.py --check)
set_tests_properties(tools/gen_violation_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_range_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_range_matrix.py --check)
set_tests_properties(tools/gen_range_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_select_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_select_matrix.py --check)
set_tests_properties(tools/gen_select_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_edge_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_edge_matrix.py --check)
set_tests_properties(tools/gen_edge_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_event_expression_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_event_expression_matrix.py --check)
set_tests_properties(tools/gen_event_expression_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_first_call_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_first_call_matrix.py --check)
set_tests_properties(tools/gen_first_call_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_iff_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_iff_matrix.py --check)
set_tests_properties(tools/gen_iff_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_package_call_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_package_call_matrix.py --check)
set_tests_properties(tools/gen_package_call_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_stream_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_stream_matrix.py --check)
set_tests_properties(tools/gen_stream_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_coverage_merge_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_coverage_merge_matrix.py --check)
set_tests_properties(tools/gen_coverage_merge_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_covergroup_inheritance_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_covergroup_inheritance_matrix.py
        --check)
set_tests_properties(tools/gen_covergroup_inheritance_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_object_stream_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_object_stream_matrix.py --check)
set_tests_properties(tools/gen_object_stream_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_stream_null_handle_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_stream_null_handle_matrix.py --check)
set_tests_properties(tools/gen_stream_null_handle_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_stream_recursive_class_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_stream_recursive_class_matrix.py --check)
set_tests_properties(tools/gen_stream_recursive_class_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_stream_union_member_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_stream_union_member_matrix.py --check)
set_tests_properties(tools/gen_stream_union_member_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_config_cell_package_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_config_cell_package_matrix.py --check)
set_tests_properties(tools/gen_config_cell_package_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_config_parameter_hierarchical_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_config_parameter_hierarchical_matrix.py --check)
set_tests_properties(tools/gen_config_parameter_hierarchical_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_config_reset_defparam_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_config_reset_defparam_matrix.py --check)
set_tests_properties(tools/gen_config_reset_defparam_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_config_use_named_parameters_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_config_use_named_parameters_matrix.py --check)
set_tests_properties(tools/gen_config_use_named_parameters_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_constant_call_static_initializer_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_constant_call_static_initializer_matrix.py --check)
set_tests_properties(tools/gen_constant_call_static_initializer_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_constant_function_nested_call_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_constant_function_nested_call_matrix.py --check)
set_tests_properties(tools/gen_constant_function_nested_call_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_directive_split_line_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_directive_split_line_matrix.py --check)
set_tests_properties(tools/gen_directive_split_line_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_force_mixed_assign_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_force_mixed_assign_matrix.py --check)
set_tests_properties(tools/gen_force_mixed_assign_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_force_element_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_force_element_matrix.py --check)
set_tests_properties(tools/gen_force_element_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_wildcard_handle_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_wildcard_handle_matrix.py --check)
set_tests_properties(tools/gen_wildcard_handle_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_generate_unselected_duplicate_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_generate_unselected_duplicate_matrix.py --check)
set_tests_properties(tools/gen_generate_unselected_duplicate_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_generic_interface_port_connection_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_generic_interface_port_connection_matrix.py --check)
set_tests_properties(tools/gen_generic_interface_port_connection_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_include_absolute_path_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_include_absolute_path_matrix.py --check)
set_tests_properties(tools/gen_include_absolute_path_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_include_trailing_text_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_include_trailing_text_matrix.py --check)
set_tests_properties(tools/gen_include_trailing_text_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_interface_handle_default_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_interface_handle_default_matrix.py --check)
set_tests_properties(tools/gen_interface_handle_default_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_interface_port_hierarchical_actual_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_interface_port_hierarchical_actual_matrix.py --check)
set_tests_properties(tools/gen_interface_port_hierarchical_actual_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_interface_expression_select_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_interface_expression_select_matrix.py --check)
set_tests_properties(tools/gen_interface_expression_select_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_line_directive_trailing_text_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_line_directive_trailing_text_matrix.py --check)
set_tests_properties(tools/gen_line_directive_trailing_text_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_modport_call_arguments_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_modport_call_arguments_matrix.py --check)
set_tests_properties(tools/gen_modport_call_arguments_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_modport_prototype_default_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_modport_prototype_default_matrix.py --check)
set_tests_properties(tools/gen_modport_prototype_default_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_scan_excess_arguments_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_scan_excess_arguments_matrix.py --check)
set_tests_properties(tools/gen_scan_excess_arguments_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_super_parameter_constant_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_super_parameter_constant_matrix.py --check)
set_tests_properties(tools/gen_super_parameter_constant_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_top_level_absent_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_top_level_absent_matrix.py --check)
set_tests_properties(tools/gen_top_level_absent_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_typename_dynamic_element_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_typename_dynamic_element_matrix.py --check)
set_tests_properties(tools/gen_typename_dynamic_element_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_string_conversion_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_string_conversion_matrix.py --check)
set_tests_properties(tools/gen_string_conversion_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_ref_wait_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_ref_wait_matrix.py --check)
set_tests_properties(tools/gen_ref_wait_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_static_call_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_static_call_matrix.py --check)
set_tests_properties(tools/gen_static_call_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_two_state_event_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_two_state_event_matrix.py --check)
set_tests_properties(tools/gen_two_state_event_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_two_state_sensitivity_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_two_state_sensitivity_matrix.py --check)
set_tests_properties(tools/gen_two_state_sensitivity_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_unary_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_unary_matrix.py --check)
set_tests_properties(tools/gen_unary_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_value_event_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_value_event_matrix.py --check)
set_tests_properties(tools/gen_value_event_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_value_argument_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_value_argument_matrix.py --check)
set_tests_properties(tools/gen_value_argument_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_default_init_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_default_init_matrix.py --check)
set_tests_properties(tools/gen_default_init_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_scope_name_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_scope_name_matrix.py --check)
set_tests_properties(tools/gen_scope_name_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_aggregate_compare_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_aggregate_compare_matrix.py --check)
set_tests_properties(tools/gen_aggregate_compare_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_aggregate_assign_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_aggregate_assign_matrix.py --check)
set_tests_properties(tools/gen_aggregate_assign_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_aggregate_init_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_aggregate_init_matrix.py --check)
set_tests_properties(tools/gen_aggregate_init_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_gate_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_gate_matrix.py --check)
set_tests_properties(tools/gen_gate_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_override_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_override_matrix.py --check)
set_tests_properties(tools/gen_override_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_fork_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_fork_matrix.py --check)
set_tests_properties(tools/gen_fork_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_argument_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_argument_matrix.py --check)
set_tests_properties(tools/gen_argument_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_udp_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_udp_matrix.py --check)
set_tests_properties(tools/gen_udp_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_udp_array_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_udp_array_matrix.py --check)
set_tests_properties(tools/gen_udp_array_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_udp_delay_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_udp_delay_matrix.py --check)
set_tests_properties(tools/gen_udp_delay_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_file_output_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_file_output_matrix.py --check)
set_tests_properties(tools/gen_file_output_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_file_close_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_file_close_matrix.py --check)
set_tests_properties(tools/gen_file_close_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_file_heap_monitor_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_file_heap_monitor_matrix.py --check)
set_tests_properties(tools/gen_file_heap_monitor_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_aggregate_bit_query_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_aggregate_bit_query_matrix.py --check)
set_tests_properties(tools/gen_aggregate_bit_query_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_container_record_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_container_record_matrix.py --check)
set_tests_properties(tools/gen_container_record_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_match_item_ref_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_match_item_ref_matrix.py --check)
set_tests_properties(tools/gen_match_item_ref_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_dynamic_bit_query_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_dynamic_bit_query_matrix.py --check)
set_tests_properties(tools/gen_dynamic_bit_query_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_multidim_fread_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_multidim_fread_matrix.py --check)
set_tests_properties(tools/gen_multidim_fread_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_file_not_open_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_file_not_open_matrix.py --check)
set_tests_properties(tools/gen_file_not_open_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/mutants_apply
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/mutants.py --check)
set_tests_properties(tools/mutants_apply PROPERTIES LABELS Tools)

add_test(NAME tools/gen_random_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_random_matrix.py --check)
set_tests_properties(tools/gen_random_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_dump_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_dump_matrix.py --check)
set_tests_properties(tools/gen_dump_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_dump_escaped_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_dump_escaped_matrix.py --check)
set_tests_properties(tools/gen_dump_escaped_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_pattern_default_subarray_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_pattern_default_subarray_matrix.py --check)
set_tests_properties(tools/gen_pattern_default_subarray_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_uwire_port_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_uwire_port_matrix.py --check)
set_tests_properties(tools/gen_uwire_port_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_vif_sensitivity_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_vif_sensitivity_matrix.py --check)
set_tests_properties(tools/gen_vif_sensitivity_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_vif_writer_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_vif_writer_matrix.py --check)
set_tests_properties(tools/gen_vif_writer_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_virtual_writer_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_virtual_writer_matrix.py --check)
set_tests_properties(tools/gen_virtual_writer_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_constraint_block_check_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_constraint_block_check_matrix.py --check)
set_tests_properties(tools/gen_constraint_block_check_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_standard_diagnostic_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_standard_diagnostic_matrix.py --check)
set_tests_properties(tools/gen_standard_diagnostic_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_always_no_wait_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_always_no_wait_matrix.py --check)
set_tests_properties(tools/gen_always_no_wait_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_class_handle_equality_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_class_handle_equality_matrix.py --check)
set_tests_properties(tools/gen_class_handle_equality_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_class_param_handle_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_class_param_handle_matrix.py --check)
set_tests_properties(tools/gen_class_param_handle_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_elab_severity_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_elab_severity_matrix.py --check)
set_tests_properties(tools/gen_elab_severity_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_port_collapse_delay_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_port_collapse_delay_matrix.py --check)
set_tests_properties(tools/gen_port_collapse_delay_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_foreach_holder_delete_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_foreach_holder_delete_matrix.py --check)
set_tests_properties(tools/gen_foreach_holder_delete_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_typename_anonymous_place_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_typename_anonymous_place_matrix.py --check)
set_tests_properties(tools/gen_typename_anonymous_place_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_fread_struct_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_fread_struct_matrix.py --check)
set_tests_properties(tools/gen_fread_struct_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_scalar_fread_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_scalar_fread_matrix.py --check)
set_tests_properties(tools/gen_scalar_fread_matrix PROPERTIES LABELS Tools)

# The counts of the READMEs: what the repository gives without a build.
add_test(NAME tools/readme_counts
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/readme_counts.py check)
set_tests_properties(tools/readme_counts PROPERTIES LABELS Tools)

add_test(NAME tools/gen_randcase_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_randcase_matrix.py --check)
set_tests_properties(tools/gen_randcase_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_urandom_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_urandom_matrix.py --check)
set_tests_properties(tools/gen_urandom_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_memory_enum_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_memory_enum_matrix.py --check)
set_tests_properties(tools/gen_memory_enum_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_memory_address_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_memory_address_matrix.py --check)
set_tests_properties(tools/gen_memory_address_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_memory_address_range_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_memory_address_range_matrix.py --check)
set_tests_properties(tools/gen_memory_address_range_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_defparam_untyped_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_defparam_untyped_matrix.py --check)
set_tests_properties(tools/gen_defparam_untyped_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_struct_net_input_port_matrix
    COMMAND Python3::Interpreter
        ${PROJECT_SOURCE_DIR}/tools/gen_struct_net_input_port_matrix.py --check)
set_tests_properties(tools/gen_struct_net_input_port_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_range_oob_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_range_oob_matrix.py --check)
set_tests_properties(tools/gen_range_oob_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_string_read_nul_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_string_read_nul_matrix.py --check)
set_tests_properties(tools/gen_string_read_nul_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_port_select_expression_matrix
    COMMAND Python3::Interpreter
        ${PROJECT_SOURCE_DIR}/tools/gen_port_select_expression_matrix.py --check)
set_tests_properties(tools/gen_port_select_expression_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_output_port_init_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_output_port_init_matrix.py --check)
set_tests_properties(tools/gen_output_port_init_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_format_limit_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_format_limit_matrix.py --check)
set_tests_properties(tools/gen_format_limit_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_strength_format_two_state_matrix
    COMMAND Python3::Interpreter
        ${PROJECT_SOURCE_DIR}/tools/gen_strength_format_two_state_matrix.py --check)
set_tests_properties(tools/gen_strength_format_two_state_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_untyped_kind_input_port_matrix
    COMMAND Python3::Interpreter
        ${PROJECT_SOURCE_DIR}/tools/gen_untyped_kind_input_port_matrix.py --check)
set_tests_properties(tools/gen_untyped_kind_input_port_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_cond_two_state_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_cond_two_state_matrix.py --check)
set_tests_properties(tools/gen_cond_two_state_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_struct_port_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_struct_port_matrix.py --check)
set_tests_properties(tools/gen_struct_port_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_memory_write_error_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_memory_write_error_matrix.py
        --check)
set_tests_properties(tools/gen_memory_write_error_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_generate_unselected_class_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_generate_unselected_class_matrix.py --check)
set_tests_properties(tools/gen_generate_unselected_class_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_void_cast_system_function_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_void_cast_system_function_matrix.py --check)
set_tests_properties(tools/gen_void_cast_system_function_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_constant_index_oob_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_constant_index_oob_matrix.py --check)
set_tests_properties(tools/gen_constant_index_oob_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_program_reactive_order_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_program_reactive_order_matrix.py --check)
set_tests_properties(tools/gen_program_reactive_order_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_deferred_flush_point_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_deferred_flush_point_matrix.py --check)
set_tests_properties(tools/gen_deferred_flush_point_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_conditional_implication_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_conditional_implication_matrix.py --check)
set_tests_properties(tools/gen_conditional_implication_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_defparam_last_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_defparam_last_matrix.py --check)
set_tests_properties(tools/gen_defparam_last_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_defparam_declared_sign_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_defparam_declared_sign_matrix.py --check)
set_tests_properties(tools/gen_defparam_declared_sign_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_unsized_xz_literal_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_unsized_xz_literal_matrix.py --check)
set_tests_properties(tools/gen_unsized_xz_literal_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_monitor_once_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_monitor_once_matrix.py --check)
set_tests_properties(tools/gen_monitor_once_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_memory_file_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_memory_file_matrix.py --check)
set_tests_properties(tools/gen_memory_file_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_time_query_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_time_query_matrix.py --check)
set_tests_properties(tools/gen_time_query_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_file_input_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_file_input_matrix.py --check)
set_tests_properties(tools/gen_file_input_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_delay_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_delay_matrix.py --check)
set_tests_properties(tools/gen_delay_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_alias_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_alias_matrix.py --check)
set_tests_properties(tools/gen_alias_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_driver_start_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_driver_start_matrix.py --check)
set_tests_properties(tools/gen_driver_start_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_wait_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_wait_matrix.py --check)
set_tests_properties(tools/gen_wait_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_delay_value_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_delay_value_matrix.py --check)
set_tests_properties(tools/gen_delay_value_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_step_delay_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_step_delay_matrix.py --check)
set_tests_properties(tools/gen_step_delay_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_gate_class_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_gate_class_matrix.py --check)
set_tests_properties(tools/gen_gate_class_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_param_array_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_param_array_matrix.py --check)
set_tests_properties(tools/gen_param_array_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_postponed_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_postponed_matrix.py --check)
set_tests_properties(tools/gen_postponed_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_disable_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_disable_matrix.py --check)
set_tests_properties(tools/gen_disable_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_deferred_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_deferred_matrix.py --check)
set_tests_properties(tools/gen_deferred_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_typename_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_typename_matrix.py --check)
set_tests_properties(tools/gen_typename_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_typename_anonymous_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_typename_anonymous_matrix.py --check)
set_tests_properties(tools/gen_typename_anonymous_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_aggregate_call_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_aggregate_call_matrix.py --check)
set_tests_properties(tools/gen_aggregate_call_matrix PROPERTIES LABELS Tools)

# The benchmark designs still run, and tools/bench.py still measures them
# (PERFORMANCE.md 5). A small count keeps it quick.
add_test(NAME tools/bench_smoke
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/bench.py
        --kirimasim $<TARGET_FILE:kirimasim> --n 100 --runs 1
        --out ${CMAKE_CURRENT_BINARY_DIR}/bench_smoke)
set_tests_properties(tools/bench_smoke PROPERTIES LABELS Tools)

add_test(NAME tools/gen_program_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_program_matrix.py --check)
set_tests_properties(tools/gen_program_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_unsupported_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_unsupported_matrix.py --check)
set_tests_properties(tools/gen_unsupported_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_process_lifetime_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_process_lifetime_matrix.py --check)
set_tests_properties(tools/gen_process_lifetime_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_wide_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_wide_matrix.py --check)
set_tests_properties(tools/gen_wide_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_illegal_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_illegal_matrix.py --check)
set_tests_properties(tools/gen_illegal_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_logic_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_logic_matrix.py --check)
set_tests_properties(tools/gen_logic_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_logical_real_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_logical_real_matrix.py --check)
set_tests_properties(tools/gen_logical_real_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_scope_format_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_scope_format_matrix.py --check)
set_tests_properties(tools/gen_scope_format_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_container_packed_select_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_container_packed_select_matrix.py --check)
set_tests_properties(tools/gen_container_packed_select_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_conditional_chain_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_conditional_chain_matrix.py --check)
set_tests_properties(tools/gen_conditional_chain_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_time_format_value_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_time_format_value_matrix.py --check)
set_tests_properties(tools/gen_time_format_value_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_loop_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_loop_matrix.py --check)
set_tests_properties(tools/gen_loop_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_real_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_real_matrix.py --check)
set_tests_properties(tools/gen_real_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_string_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_string_matrix.py --check)
set_tests_properties(tools/gen_string_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_atoreal_sign_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_atoreal_sign_matrix.py --check)
set_tests_properties(tools/gen_atoreal_sign_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_string_fold_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_string_fold_matrix.py --check)
set_tests_properties(tools/gen_string_fold_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_string_char_nba_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_string_char_nba_matrix.py --check)
set_tests_properties(tools/gen_string_char_nba_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_short_circuit_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_short_circuit_matrix.py --check)
set_tests_properties(tools/gen_short_circuit_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_constant_operand_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_constant_operand_matrix.py --check)
set_tests_properties(tools/gen_constant_operand_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_int_to_real_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_int_to_real_matrix.py --check)
set_tests_properties(tools/gen_int_to_real_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_unique_if_order_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_unique_if_order_matrix.py --check)
set_tests_properties(tools/gen_unique_if_order_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_string_format_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_string_format_matrix.py --check)
set_tests_properties(tools/gen_string_format_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_real_convert_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_real_convert_matrix.py --check)
set_tests_properties(tools/gen_real_convert_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_rtoi_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_rtoi_matrix.py --check)
set_tests_properties(tools/gen_rtoi_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_format_source_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_format_source_matrix.py --check)
set_tests_properties(tools/gen_format_source_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_empty_argument_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_empty_argument_matrix.py --check)
set_tests_properties(tools/gen_empty_argument_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_time_format_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_time_format_matrix.py --check)
set_tests_properties(tools/gen_time_format_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_hier_call_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_hier_call_matrix.py --check)
set_tests_properties(tools/gen_hier_call_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_array_argument_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_array_argument_matrix.py --check)
set_tests_properties(tools/gen_array_argument_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_flush_point_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_flush_point_matrix.py --check)
set_tests_properties(tools/gen_flush_point_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_runtime_error_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_runtime_error_matrix.py --check)
set_tests_properties(tools/gen_runtime_error_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_format_flag_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_format_flag_matrix.py --check)
set_tests_properties(tools/gen_format_flag_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_subroutine_variable_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_subroutine_variable_matrix.py --check)
set_tests_properties(tools/gen_subroutine_variable_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_subroutine_formal_layout_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_subroutine_formal_layout_matrix.py --check)
set_tests_properties(tools/gen_subroutine_formal_layout_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_watch_reads_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_watch_reads_matrix.py --check)
set_tests_properties(tools/gen_watch_reads_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_builtin_call_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_builtin_call_matrix.py --check)
set_tests_properties(tools/gen_builtin_call_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_cond_op_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_cond_op_matrix.py --check)
set_tests_properties(tools/gen_cond_op_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_ref_wait_layout_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_ref_wait_layout_matrix.py --check)
set_tests_properties(tools/gen_ref_wait_layout_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_packed_range_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_packed_range_matrix.py --check)
set_tests_properties(tools/gen_packed_range_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_scan_wide_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_scan_wide_matrix.py --check)
set_tests_properties(tools/gen_scan_wide_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_string_char_op_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_string_char_op_matrix.py --check)
set_tests_properties(tools/gen_string_char_op_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_signed_cast_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_signed_cast_matrix.py --check)
set_tests_properties(tools/gen_signed_cast_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_math_wide_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_math_wide_matrix.py --check)
set_tests_properties(tools/gen_math_wide_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_case_compare_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_case_compare_matrix.py --check)
set_tests_properties(tools/gen_case_compare_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_static_init_report_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_static_init_report_matrix.py --check)
set_tests_properties(tools/gen_static_init_report_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_delay_overflow_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_delay_overflow_matrix.py --check)
set_tests_properties(tools/gen_delay_overflow_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_zero_time_loop_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_zero_time_loop_matrix.py --check)
set_tests_properties(tools/gen_zero_time_loop_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_interrupt_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_interrupt_matrix.py --check)
set_tests_properties(tools/gen_interrupt_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_call_depth_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_call_depth_matrix.py --check)
set_tests_properties(tools/gen_call_depth_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_nesting_depth_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_nesting_depth_matrix.py --check)
set_tests_properties(tools/gen_nesting_depth_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_ungetc_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_ungetc_matrix.py --check)
set_tests_properties(tools/gen_ungetc_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_cont_self_read_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_cont_self_read_matrix.py --check)
set_tests_properties(tools/gen_cont_self_read_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_config_top_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_config_top_matrix.py --check)
set_tests_properties(tools/gen_config_top_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_unconnected_drive_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_unconnected_drive_matrix.py --check)
set_tests_properties(tools/gen_unconnected_drive_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_negative_real_delay_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_negative_real_delay_matrix.py --check)
set_tests_properties(tools/gen_negative_real_delay_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_static_init_order_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_static_init_order_matrix.py --check)
set_tests_properties(tools/gen_static_init_order_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_later_work_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_later_work_matrix.py --check)
set_tests_properties(tools/gen_later_work_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_later_work_override_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_later_work_override_matrix.py --check)
set_tests_properties(tools/gen_later_work_override_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_real_delay_rounding_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_real_delay_rounding_matrix.py --check)
set_tests_properties(tools/gen_real_delay_rounding_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_cont_function_write_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_cont_function_write_matrix.py --check)
set_tests_properties(tools/gen_cont_function_write_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_block_position_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_block_position_matrix.py --check)
set_tests_properties(tools/gen_block_position_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_comb_sensitivity_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_comb_sensitivity_matrix.py --check)
set_tests_properties(tools/gen_comb_sensitivity_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_comb_timing_sensitivity_matrix
    COMMAND Python3::Interpreter
        ${PROJECT_SOURCE_DIR}/tools/gen_comb_timing_sensitivity_matrix.py --check)
set_tests_properties(tools/gen_comb_timing_sensitivity_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_static_prefix_sensitivity_matrix
    COMMAND Python3::Interpreter
        ${PROJECT_SOURCE_DIR}/tools/gen_static_prefix_sensitivity_matrix.py --check)
set_tests_properties(tools/gen_static_prefix_sensitivity_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_star_identifier_sensitivity_matrix
    COMMAND Python3::Interpreter
        ${PROJECT_SOURCE_DIR}/tools/gen_star_identifier_sensitivity_matrix.py --check)
set_tests_properties(tools/gen_star_identifier_sensitivity_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_event_method_call_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_event_method_call_matrix.py --check)
set_tests_properties(tools/gen_event_method_call_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_large_container_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_large_container_matrix.py --check)
set_tests_properties(tools/gen_large_container_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_method_transfer_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_method_transfer_matrix.py --check)
set_tests_properties(tools/gen_method_transfer_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_clocking_event_index_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_clocking_event_index_matrix.py --check)
set_tests_properties(tools/gen_clocking_event_index_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_highz_driver_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_highz_driver_matrix.py --check)
set_tests_properties(tools/gen_highz_driver_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_zero_replication_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_zero_replication_matrix.py --check)
set_tests_properties(tools/gen_zero_replication_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_new_array_size_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_new_array_size_matrix.py --check)
set_tests_properties(tools/gen_new_array_size_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_time_literal_container_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_time_literal_container_matrix.py --check)
set_tests_properties(tools/gen_time_literal_container_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_dead_branch_write_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_dead_branch_write_matrix.py --check)
set_tests_properties(tools/gen_dead_branch_write_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_task_write_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_task_write_matrix.py --check)
set_tests_properties(tools/gen_task_write_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_assertion_wait_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_assertion_wait_matrix.py --check)
set_tests_properties(tools/gen_assertion_wait_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_deferred_write_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_deferred_write_matrix.py --check)
set_tests_properties(tools/gen_deferred_write_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_array_methods_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_array_methods_matrix.py --check)
set_tests_properties(tools/gen_array_methods_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/array_ordering_keys
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tests/cli/run_array_ordering_key_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/array_ordering_keys PROPERTIES LABELS Tools)

add_test(NAME tools/gen_delayed_gate_state_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_delayed_gate_state_matrix.py --check)
set_tests_properties(tools/gen_delayed_gate_state_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_fixed_array_port_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_fixed_array_port_matrix.py --check)
set_tests_properties(tools/gen_fixed_array_port_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/fixed_array_port_boundary
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_fixed_array_port_boundary.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/fixed_array_port_boundary PROPERTIES LABELS Tools)

add_test(NAME tools/gen_automatic_capture_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_automatic_capture_matrix.py --check)
set_tests_properties(tools/gen_automatic_capture_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_automatic_event_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_automatic_event_matrix.py --check)
set_tests_properties(tools/gen_automatic_event_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/automatic_capture_metadata
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_automatic_capture_metadata.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/automatic_capture_metadata PROPERTIES LABELS Tools)

add_test(NAME tools/gen_event_triggered_epoch_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_event_triggered_epoch_matrix.py --check)
set_tests_properties(tools/gen_event_triggered_epoch_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/event_triggered_function_boundary
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_event_triggered_function_boundary.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/event_triggered_function_boundary PROPERTIES LABELS Tools)

add_test(NAME tools/gen_indexed_event_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_indexed_event_matrix.py --check)
set_tests_properties(tools/gen_indexed_event_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/indexed_event_boundaries
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_indexed_event_boundaries.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/indexed_event_boundaries PROPERTIES LABELS Tools)

add_test(NAME tools/gen_source_mos_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_source_mos_matrix.py --check)
set_tests_properties(tools/gen_source_mos_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/source_mos_boundaries
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_source_mos_boundaries.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/source_mos_boundaries PROPERTIES LABELS Tools)

# The future generated-code boundary is C++20 and cannot use exceptions or RTTI.
add_executable(kirimasim_fst_dependency fst_dependency.cpp)
target_link_libraries(kirimasim_fst_dependency PRIVATE kirimasim::fstapi)
set_target_properties(kirimasim_fst_dependency PROPERTIES
    CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(kirimasim_fst_dependency PRIVATE -fno-exceptions -fno-rtti -ffp-contract=off)
endif()
add_test(NAME tools/fst_dependency
    COMMAND kirimasim_fst_dependency ${CMAKE_CURRENT_BINARY_DIR}/fst-dependency)
set_tests_properties(tools/fst_dependency PROPERTIES LABELS Tools)

add_executable(kirimasim_expression_coverage_check check_expression_coverage.cpp)
target_link_libraries(kirimasim_expression_coverage_check PRIVATE kirimasim_valsem kirimasim_kernel)
add_test(NAME tools/gen_expression_coverage_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_expression_coverage_matrix.py
        --check $<TARGET_FILE:kirimasim_expression_coverage_check>)
set_tests_properties(tools/gen_expression_coverage_matrix PROPERTIES LABELS Tools TIMEOUT 120)

add_executable(kirimasim_fsm_coverage_check check_fsm_coverage.cpp)
target_link_libraries(kirimasim_fsm_coverage_check PRIVATE kirimasim_valsem kirimasim_kernel)
add_test(NAME tools/gen_fsm_coverage_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_fsm_coverage_matrix.py
        --check $<TARGET_FILE:kirimasim_fsm_coverage_check>)
set_tests_properties(tools/gen_fsm_coverage_matrix PROPERTIES LABELS Tools TIMEOUT 120)

add_test(NAME tools/gen_source_passive_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_source_passive_matrix.py --check)
set_tests_properties(tools/gen_source_passive_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_event_input_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_event_input_matrix.py --check)
set_tests_properties(tools/gen_event_input_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/event_input_boundaries
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_event_input_boundaries.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/event_input_boundaries PROPERTIES LABELS Tools)

add_test(NAME tools/gen_event_initializer_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_event_initializer_matrix.py --check)
set_tests_properties(tools/gen_event_initializer_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/event_initializer_contracts
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_event_initializer_contracts.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/event_initializer_contracts PROPERTIES LABELS Tools)

add_test(NAME tools/gen_class_static_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_class_static_matrix.py --check)
set_tests_properties(tools/gen_class_static_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/class_static_contracts
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_class_static_contracts.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/class_static_contracts PROPERTIES LABELS Tools)

add_test(NAME tools/gen_process_limit_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_process_limit_matrix.py --check)
set_tests_properties(tools/gen_process_limit_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_event_nba_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_event_nba_matrix.py --check)
set_tests_properties(tools/gen_event_nba_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/event_nba_contracts
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_event_nba_contracts.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/event_nba_contracts PROPERTIES LABELS Tools)

add_test(NAME tools/class_specifier_recovery
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_class_specifier_recovery.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/class_specifier_recovery PROPERTIES LABELS Tools)
add_test(NAME tools/subroutine_error_recovery
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_subroutine_error_recovery.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/subroutine_error_recovery PROPERTIES LABELS Tools TIMEOUT 180)
add_test(NAME tools/gen_let_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_let_matrix.py --check)
set_tests_properties(tools/gen_let_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_event_value_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_event_value_matrix.py --check)
set_tests_properties(tools/gen_event_value_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_wait_order_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_wait_order_matrix.py --check)
set_tests_properties(tools/gen_wait_order_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_randsequence_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_randsequence_matrix.py --check)
set_tests_properties(tools/gen_randsequence_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_ref_struct_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_ref_struct_matrix.py --check)
set_tests_properties(tools/gen_ref_struct_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_ref_struct_container_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_ref_struct_container_matrix.py --check)
set_tests_properties(tools/gen_ref_struct_container_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_property_select_once_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_property_select_once_matrix.py --check)
set_tests_properties(tools/gen_property_select_once_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_ref_class_forward_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_ref_class_forward_matrix.py --check)
set_tests_properties(tools/gen_ref_class_forward_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_ref_handle_row_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_ref_handle_row_matrix.py --check)
set_tests_properties(tools/gen_ref_handle_row_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_struct_array_arg_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_struct_array_arg_matrix.py --check)
set_tests_properties(tools/gen_struct_array_arg_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_struct_output_target_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_struct_output_target_matrix.py --check)
set_tests_properties(tools/gen_struct_output_target_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_array_slice_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_array_slice_matrix.py --check)
set_tests_properties(tools/gen_array_slice_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_packed_runtime_parent_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_packed_runtime_parent_matrix.py --check)
set_tests_properties(tools/gen_packed_runtime_parent_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_nested_stream_target_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_nested_stream_target_matrix.py --check)
set_tests_properties(tools/gen_nested_stream_target_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_dump_instance_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_dump_instance_matrix.py --check)
set_tests_properties(tools/gen_dump_instance_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_slang_warning_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_slang_warning_matrix.py --check)
set_tests_properties(tools/gen_slang_warning_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_elaboration_limit_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_elaboration_limit_matrix.py --check)
set_tests_properties(tools/gen_elaboration_limit_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_compatibility_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_compatibility_matrix.py --check)
set_tests_properties(tools/gen_compatibility_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/suite_choice
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_suite_choice.py)
set_tests_properties(tools/suite_choice PROPERTIES LABELS Tools)

add_test(NAME tools/suite_inputs
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_suite_inputs.py)
set_tests_properties(tools/suite_inputs PROPERTIES LABELS Tools)
add_test(NAME tools/suite_compilation_unit
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_suite_compilation_unit.py)
set_tests_properties(tools/suite_compilation_unit PROPERTIES LABELS Tools)
add_test(NAME tools/suite_negative_timing
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_suite_negative_timing.py)
set_tests_properties(tools/suite_negative_timing PROPERTIES LABELS Tools)
add_test(NAME tools/gen_unit_across_files_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_unit_across_files_matrix.py --check)
set_tests_properties(tools/gen_unit_across_files_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_package_order_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_package_order_matrix.py --check)
set_tests_properties(tools/gen_package_order_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/suite_exit
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_suite_exit.py)
set_tests_properties(tools/suite_exit PROPERTIES LABELS Tools)

add_test(NAME tools/gen_time0_order_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_time0_order_matrix.py --check)
set_tests_properties(tools/gen_time0_order_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_region_order_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_region_order_matrix.py --check)
set_tests_properties(tools/gen_region_order_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_eval_order_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_eval_order_matrix.py --check)
set_tests_properties(tools/gen_eval_order_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_inside_tolerance_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_inside_tolerance_matrix.py --check)
set_tests_properties(tools/gen_inside_tolerance_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_inside_container_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_inside_container_matrix.py --check)
set_tests_properties(tools/gen_inside_container_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_program_assertion_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_program_assertion_matrix.py --check)
set_tests_properties(tools/gen_program_assertion_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_strength_clock_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_strength_clock_matrix.py --check)
set_tests_properties(tools/gen_strength_clock_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_virtual_force_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_virtual_force_matrix.py --check)
set_tests_properties(tools/gen_virtual_force_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_forced_port_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_forced_port_matrix.py --check)
set_tests_properties(tools/gen_forced_port_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_forced_port_kind_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_forced_port_kind_matrix.py --check)
set_tests_properties(tools/gen_forced_port_kind_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_virtual_strength_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_virtual_strength_matrix.py --check)
set_tests_properties(tools/gen_virtual_strength_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_enum_range_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_enum_range_matrix.py --check)
set_tests_properties(tools/gen_enum_range_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_cross_value_width_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_cross_value_width_matrix.py --check)
set_tests_properties(tools/gen_cross_value_width_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_match_method_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_match_method_matrix.py --check)
set_tests_properties(tools/gen_match_method_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_sample_default_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sample_default_matrix.py --check)
set_tests_properties(tools/gen_sample_default_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_port_nested_select_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_port_nested_select_matrix.py --check)
set_tests_properties(tools/gen_port_nested_select_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_associative_element_default_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_element_default_matrix.py --check)
set_tests_properties(tools/gen_associative_element_default_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_delay_chain_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_delay_chain_matrix.py --check)
set_tests_properties(tools/gen_delay_chain_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_case_item_order_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_case_item_order_matrix.py --check)
set_tests_properties(tools/gen_case_item_order_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_random_callback_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_random_callback_matrix.py --check)
set_tests_properties(tools/gen_random_callback_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_method_default_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_method_default_matrix.py --check)
set_tests_properties(tools/gen_method_default_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_late_class_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_late_class_matrix.py --check)
set_tests_properties(tools/gen_late_class_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_class_base_construction_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_class_base_construction_matrix.py --check)
set_tests_properties(tools/gen_class_base_construction_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_compare_operand_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_compare_operand_matrix.py --check)
set_tests_properties(tools/gen_compare_operand_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_relaxed_diagnostic_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_relaxed_diagnostic_matrix.py --check)
set_tests_properties(tools/gen_relaxed_diagnostic_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/sir_determinism
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_sir_determinism.py
        --kirimasim $<TARGET_FILE:kirimasim>)
# It samples the whole suite and grows with it: 263 s under AddressSanitizer on
# the macOS runner on 2026-12-21, and over the 300 s of the preset two days later.
set_tests_properties(tools/sir_determinism PROPERTIES LABELS Tools TIMEOUT 600)

add_test(NAME tools/sir_schema_drift
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_sir_schema_drift.py)
set_tests_properties(tools/sir_schema_drift PROPERTIES LABELS Tools)

add_test(NAME tools/sir_api_inventory
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_sir_api_inventory.py)
set_tests_properties(tools/sir_api_inventory PROPERTIES LABELS Tools)

add_test(NAME tools/gen_class_select_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_class_select_matrix.py --check)
set_tests_properties(tools/gen_class_select_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_class_object_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_class_object_matrix.py --check)
set_tests_properties(tools/gen_class_object_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_named_fork_disable_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_named_fork_disable_matrix.py --check)
set_tests_properties(tools/gen_named_fork_disable_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/named_fork_lifetime
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/check_named_fork_lifetime.py
    --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(tools/named_fork_lifetime PROPERTIES LABELS Tools)

add_test(NAME tools/gen_ff_expression_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_ff_expression_matrix.py --check)
set_tests_properties(tools/gen_ff_expression_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_inside_member_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_inside_member_matrix.py --check)
set_tests_properties(tools/gen_inside_member_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/suite_table
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_suite_table.py)
set_tests_properties(tools/suite_table PROPERTIES LABELS Tools)

add_test(NAME tools/p1_wire_real_scope
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_p1_wire_real_scope.py)
set_tests_properties(tools/p1_wire_real_scope PROPERTIES LABELS Tools)

add_test(NAME tools/p1_closed_exit
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_p1_closed_exit.py)
set_tests_properties(tools/p1_closed_exit PROPERTIES LABELS Tools)

add_test(NAME tools/gen_deferred_label_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_deferred_label_matrix.py --check)
set_tests_properties(tools/gen_deferred_label_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_class_clocked_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_class_clocked_matrix.py --check)
set_tests_properties(tools/gen_class_clocked_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_conditional_float_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_conditional_float_matrix.py --check)
set_tests_properties(tools/gen_conditional_float_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_foreach_omitted_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_foreach_omitted_matrix.py --check)
set_tests_properties(tools/gen_foreach_omitted_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_static_reach_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_static_reach_matrix.py --check)
set_tests_properties(tools/gen_static_reach_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_unsupported_declarations_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_unsupported_declarations_matrix.py --check)
set_tests_properties(tools/gen_unsupported_declarations_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_associative_methods_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_methods_matrix.py --check)
set_tests_properties(tools/gen_associative_methods_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_associative_xz_key_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_xz_key_matrix.py --check)
set_tests_properties(tools/gen_associative_xz_key_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_associative_query_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_query_matrix.py --check)
set_tests_properties(tools/gen_associative_query_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_associative_class_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_class_matrix.py --check)
set_tests_properties(tools/gen_associative_class_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_associative_entry_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_entry_matrix.py --check)
set_tests_properties(tools/gen_associative_entry_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_virtual_struct_argument_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_virtual_struct_argument_matrix.py --check)
set_tests_properties(tools/gen_virtual_struct_argument_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_class_struct_property_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_class_struct_property_matrix.py --check)
set_tests_properties(tools/gen_class_struct_property_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_class_struct_default_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_class_struct_default_matrix.py --check)
set_tests_properties(tools/gen_class_struct_default_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_process_class_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_process_class_matrix.py --check)
set_tests_properties(tools/gen_process_class_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_process_suspend_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_process_suspend_matrix.py --check)
set_tests_properties(tools/gen_process_suspend_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_named_statement_disable_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_named_statement_disable_matrix.py --check)
set_tests_properties(tools/gen_named_statement_disable_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_mailbox_array_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_mailbox_array_matrix.py --check)
set_tests_properties(tools/gen_mailbox_array_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_sync_objects_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sync_objects_matrix.py --check)
set_tests_properties(tools/gen_sync_objects_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_blocking_method_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_blocking_method_matrix.py --check)
set_tests_properties(tools/gen_blocking_method_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_event_property_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_event_property_matrix.py --check)
set_tests_properties(tools/gen_event_property_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_struct_container_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_struct_container_matrix.py --check)
set_tests_properties(tools/gen_struct_container_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_virtual_aggregate_return_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_virtual_aggregate_return_matrix.py --check)
set_tests_properties(tools/gen_virtual_aggregate_return_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_generic_class_statics_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_generic_class_statics_matrix.py --check)
set_tests_properties(tools/gen_generic_class_statics_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_associative_values_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_values_matrix.py --check)
set_tests_properties(tools/gen_associative_values_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_enum_cast_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_enum_cast_matrix.py --check)
set_tests_properties(tools/gen_enum_cast_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_typename_class_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_typename_class_matrix.py --check)
set_tests_properties(tools/gen_typename_class_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_string_foreach_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_string_foreach_matrix.py --check)
set_tests_properties(tools/gen_string_foreach_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_array_locators_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_array_locators_matrix.py --check)
set_tests_properties(tools/gen_array_locators_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_with_clause_write_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_with_clause_write_matrix.py --check)
set_tests_properties(tools/gen_with_clause_write_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_array_map_index_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_array_map_index_matrix.py --check)
set_tests_properties(tools/gen_array_map_index_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_array_concat_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_array_concat_matrix.py --check)
set_tests_properties(tools/gen_array_concat_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_pattern_target_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_pattern_target_matrix.py --check)
set_tests_properties(tools/gen_pattern_target_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_bitstream_cast_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_bitstream_cast_matrix.py --check)
set_tests_properties(tools/gen_bitstream_cast_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_whole_value_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_whole_value_matrix.py --check)
set_tests_properties(tools/gen_whole_value_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_fixed_row_array_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_fixed_row_array_matrix.py --check)
set_tests_properties(tools/gen_fixed_row_array_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_dynamic_cast_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_dynamic_cast_matrix.py --check)
set_tests_properties(tools/gen_dynamic_cast_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_virtual_interface_nba_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_virtual_interface_nba_matrix.py --check)
set_tests_properties(tools/gen_virtual_interface_nba_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_property_reference_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_property_reference_matrix.py --check)
set_tests_properties(tools/gen_property_reference_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_impossible_cast_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_impossible_cast_matrix.py --check)
set_tests_properties(tools/gen_impossible_cast_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_unwritten_target_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_unwritten_target_matrix.py --check)
set_tests_properties(tools/gen_unwritten_target_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_fixed_row_element_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_fixed_row_element_matrix.py --check)
set_tests_properties(tools/gen_fixed_row_element_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_row_method_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_row_method_matrix.py --check)
set_tests_properties(tools/gen_row_method_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_row_dimensions_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_row_dimensions_matrix.py --check)
set_tests_properties(tools/gen_row_dimensions_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_held_row_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_held_row_matrix.py --check)
set_tests_properties(tools/gen_held_row_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_associative_row_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_row_matrix.py --check)
set_tests_properties(tools/gen_associative_row_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_method_array_argument_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_method_array_argument_matrix.py --check)
set_tests_properties(tools/gen_method_array_argument_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_array_slice_index_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_array_slice_index_matrix.py --check)
set_tests_properties(tools/gen_array_slice_index_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_associative_bounded_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_bounded_matrix.py --check)
set_tests_properties(tools/gen_associative_bounded_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_associative_key_type_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_key_type_matrix.py --check)
set_tests_properties(tools/gen_associative_key_type_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_associative_recursive_key_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_recursive_key_matrix.py --check)
set_tests_properties(tools/gen_associative_recursive_key_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_bounded_cast_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_bounded_cast_matrix.py --check)
set_tests_properties(tools/gen_bounded_cast_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_cast_property_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_cast_property_matrix.py --check)
set_tests_properties(tools/gen_cast_property_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_struct_container_copy_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_struct_container_copy_matrix.py --check)
set_tests_properties(tools/gen_struct_container_copy_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_struct_container_default_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_struct_container_default_matrix.py --check)
set_tests_properties(tools/gen_struct_container_default_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_struct_conditional_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_struct_conditional_matrix.py --check)
set_tests_properties(tools/gen_struct_conditional_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_time_literal_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_time_literal_matrix.py --check)
set_tests_properties(tools/gen_time_literal_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_pattern_handle_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_pattern_handle_matrix.py --check)
set_tests_properties(tools/gen_pattern_handle_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_container_equality_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_container_equality_matrix.py --check)
set_tests_properties(tools/gen_container_equality_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_event_assign_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_event_assign_matrix.py --check)
set_tests_properties(tools/gen_event_assign_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_property_ref_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_property_ref_matrix.py --check)
set_tests_properties(tools/gen_property_ref_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_display_handle_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_display_handle_matrix.py --check)
set_tests_properties(tools/gen_display_handle_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_handle_event_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_handle_event_matrix.py --check)
set_tests_properties(tools/gen_handle_event_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_ref_port_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_ref_port_matrix.py --check)
set_tests_properties(tools/gen_ref_port_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_extern_method_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_extern_method_matrix.py --check)
set_tests_properties(tools/gen_extern_method_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_object_wait_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_object_wait_matrix.py --check)
set_tests_properties(tools/gen_object_wait_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_cast_element_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_cast_element_matrix.py --check)
set_tests_properties(tools/gen_cast_element_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_ordering_key_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_ordering_key_matrix.py --check)
set_tests_properties(tools/gen_ordering_key_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_dynamic_stream_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_dynamic_stream_matrix.py --check)
set_tests_properties(tools/gen_dynamic_stream_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_struct_container_argument_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_struct_container_argument_matrix.py --check)
set_tests_properties(tools/gen_struct_container_argument_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_struct_container_result_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_struct_container_result_matrix.py --check)
set_tests_properties(tools/gen_struct_container_result_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_struct_container_conditional_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_struct_container_conditional_matrix.py --check)
set_tests_properties(tools/gen_struct_container_conditional_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_associative_default_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_default_matrix.py --check)
set_tests_properties(tools/gen_associative_default_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_struct_locator_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_struct_locator_matrix.py --check)
set_tests_properties(tools/gen_struct_locator_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_struct_container_pattern_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_struct_container_pattern_matrix.py --check)
set_tests_properties(tools/gen_struct_container_pattern_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_associative_pattern_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_associative_pattern_matrix.py --check)
set_tests_properties(tools/gen_associative_pattern_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_object_randstate_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_object_randstate_matrix.py --check)
set_tests_properties(tools/gen_object_randstate_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_random_mode_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_random_mode_matrix.py --check)
set_tests_properties(tools/gen_random_mode_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_constraint_unsupported_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_constraint_unsupported_matrix.py --check)
set_tests_properties(tools/gen_constraint_unsupported_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_randomize_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_randomize_matrix.py --check)
set_tests_properties(tools/gen_randomize_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_soft_priority_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_soft_priority_matrix.py --check)
set_tests_properties(tools/gen_soft_priority_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_init_rng_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_init_rng_matrix.py --check)
set_tests_properties(tools/gen_init_rng_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_random_distribution_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_random_distribution_matrix.py --check)
set_tests_properties(tools/gen_random_distribution_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_random_wide_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_random_wide_matrix.py --check)
set_tests_properties(tools/gen_random_wide_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_random_array_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_random_array_matrix.py --check)
set_tests_properties(tools/gen_random_array_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_constraint_function_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_constraint_function_matrix.py --check)
set_tests_properties(tools/gen_constraint_function_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_random_unique_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_random_unique_matrix.py --check)
set_tests_properties(tools/gen_random_unique_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_randc_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_randc_matrix.py --check)
set_tests_properties(tools/gen_randc_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_constraint_unbounded_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_constraint_unbounded_matrix.py --check)
set_tests_properties(tools/gen_constraint_unbounded_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_std_randomize_property_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_std_randomize_property_matrix.py --check)
set_tests_properties(tools/gen_std_randomize_property_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_interface_class_handle_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_interface_class_handle_matrix.py --check)
set_tests_properties(tools/gen_interface_class_handle_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_randomize_distribution_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_randomize_distribution_matrix.py --check)
set_tests_properties(tools/gen_randomize_distribution_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_covergroup_sampling_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_covergroup_sampling_matrix.py --check)
set_tests_properties(tools/gen_covergroup_sampling_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_covergroup_event_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_covergroup_event_matrix.py --check)
set_tests_properties(tools/gen_covergroup_event_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_covergroup_options_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_covergroup_options_matrix.py --check)
set_tests_properties(tools/gen_covergroup_options_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_covergroup_declaration_rules
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_covergroup_declaration_rules.py --check)
set_tests_properties(tools/gen_covergroup_declaration_rules PROPERTIES LABELS Tools)

add_test(NAME tools/gen_covergroup_expression_variable_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_covergroup_expression_variable_matrix.py --check)
set_tests_properties(tools/gen_covergroup_expression_variable_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_side_effect_function_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_side_effect_function_matrix.py --check)
set_tests_properties(tools/gen_side_effect_function_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_coverage_results_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_coverage_results_matrix.py --check)
set_tests_properties(tools/gen_coverage_results_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_coverage_bins_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_coverage_bins_matrix.py --check)
set_tests_properties(tools/gen_coverage_bins_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_coverage_type_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_coverage_type_matrix.py --check)
set_tests_properties(tools/gen_coverage_type_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_coverage_bin_unknown_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_coverage_bin_unknown_matrix.py --check)
set_tests_properties(tools/gen_coverage_bin_unknown_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_coverage_transition_exclusion_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_coverage_transition_exclusion_matrix.py --check)
set_tests_properties(tools/gen_coverage_transition_exclusion_matrix PROPERTIES LABELS Tools)

# tools/merge_coverage.py on code sections of code-1, code-2 and code-3.
add_test(NAME tools/merge_coverage_code
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_merge_coverage_code.py)
set_tests_properties(tools/merge_coverage_code PROPERTIES LABELS Tools)

add_test(NAME tools/gen_source_position_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_source_position_matrix.py --check)
set_tests_properties(tools/gen_source_position_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_assertion_control_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_assertion_control_matrix.py --check)
set_tests_properties(tools/gen_assertion_control_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_assertion_kill_queued_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_assertion_kill_queued_matrix.py --check)
set_tests_properties(tools/gen_assertion_kill_queued_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_assert_action_attempt_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_assert_action_attempt_matrix.py --check)
set_tests_properties(tools/gen_assert_action_attempt_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_sequence_method_local_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sequence_method_local_matrix.py --check)
set_tests_properties(tools/gen_sequence_method_local_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_sva_operator_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sva_operator_matrix.py --check)
set_tests_properties(tools/gen_sva_operator_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_sva_clock_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sva_clock_matrix.py --check)
set_tests_properties(tools/gen_sva_clock_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_sva_multiclock_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sva_multiclock_matrix.py --check)
set_tests_properties(tools/gen_sva_multiclock_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_sva_future_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sva_future_matrix.py --check)
set_tests_properties(tools/gen_sva_future_matrix PROPERTIES LABELS Tools)
foreach(matrix IN ITEMS abort instance)
    add_test(NAME tools/gen_sva_${matrix}_matrix
        COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sva_${matrix}_matrix.py
            --check)
    set_tests_properties(tools/gen_sva_${matrix}_matrix PROPERTIES LABELS Tools)
endforeach()
add_test(NAME tools/gen_procedural_assertion_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_procedural_assertion_matrix.py --check)
set_tests_properties(tools/gen_procedural_assertion_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_expect_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_expect_matrix.py --check)
set_tests_properties(tools/gen_expect_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_checker_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_checker_matrix.py --check)
set_tests_properties(tools/gen_checker_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_checker_free_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_checker_free_matrix.py --check)
set_tests_properties(tools/gen_checker_free_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_vif_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_vif_matrix.py --check)
set_tests_properties(tools/gen_vif_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_sequence_match_multiplicity_matrix
    COMMAND Python3::Interpreter
            ${PROJECT_SOURCE_DIR}/tools/gen_sequence_match_multiplicity_matrix.py --check)
set_tests_properties(tools/gen_sequence_match_multiplicity_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_virtual_interface_call_write_matrix
    COMMAND Python3::Interpreter
            ${PROJECT_SOURCE_DIR}/tools/gen_virtual_interface_call_write_matrix.py --check)
set_tests_properties(tools/gen_virtual_interface_call_write_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_virtual_interface_table_matrix
    COMMAND Python3::Interpreter
            ${PROJECT_SOURCE_DIR}/tools/gen_virtual_interface_table_matrix.py --check)
set_tests_properties(tools/gen_virtual_interface_table_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_event_handle_member_matrix
    COMMAND Python3::Interpreter
            ${PROJECT_SOURCE_DIR}/tools/gen_event_handle_member_matrix.py --check)
set_tests_properties(tools/gen_event_handle_member_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_diagnostic_macro_place_matrix
    COMMAND Python3::Interpreter
            ${PROJECT_SOURCE_DIR}/tools/gen_diagnostic_macro_place_matrix.py --check)
set_tests_properties(tools/gen_diagnostic_macro_place_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_assoc_foreach_change_matrix
    COMMAND Python3::Interpreter
            ${PROJECT_SOURCE_DIR}/tools/gen_assoc_foreach_change_matrix.py --check)
set_tests_properties(tools/gen_assoc_foreach_change_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_semaphore_try_get_error_matrix
    COMMAND Python3::Interpreter
            ${PROJECT_SOURCE_DIR}/tools/gen_semaphore_try_get_error_matrix.py --check)
set_tests_properties(tools/gen_semaphore_try_get_error_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_constraint_evaluation_error_matrix
    COMMAND Python3::Interpreter
            ${PROJECT_SOURCE_DIR}/tools/gen_constraint_evaluation_error_matrix.py --check)
set_tests_properties(tools/gen_constraint_evaluation_error_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_clocking_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_clocking_matrix.py --check)
set_tests_properties(tools/gen_clocking_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_sva_local_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sva_local_matrix.py --check)
set_tests_properties(tools/gen_sva_local_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_concurrent_property_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_concurrent_property_matrix.py --check)
set_tests_properties(tools/gen_concurrent_property_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_foreach_no_loop_variable_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_foreach_no_loop_variable_matrix.py --check)
set_tests_properties(tools/gen_foreach_no_loop_variable_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_array_method_index_argument_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_array_method_index_argument_matrix.py --check)
set_tests_properties(tools/gen_array_method_index_argument_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_assoc_traversal_argument_width_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_assoc_traversal_argument_width_matrix.py --check)
set_tests_properties(tools/gen_assoc_traversal_argument_width_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_wildcard_method_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_wildcard_method_matrix.py --check)
set_tests_properties(tools/gen_wildcard_method_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_real_override_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_real_override_matrix.py --check)
set_tests_properties(tools/gen_real_override_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_array_query_dimension_range_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_array_query_dimension_range_matrix.py --check)
set_tests_properties(tools/gen_array_query_dimension_range_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/sva_oracle
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_sva_oracle.py)
set_tests_properties(tools/sva_oracle PROPERTIES LABELS Tools)

add_test(NAME tools/check_compatibility
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_compatibility.py)
set_tests_properties(tools/check_compatibility PROPERTIES LABELS Tools)

add_test(NAME tools/uvm_workload_timing
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_uvm_workload_timing.py)
set_tests_properties(tools/uvm_workload_timing PROPERTIES LABELS Tools)

add_test(NAME tools/gen_alias_pattern_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_alias_pattern_matrix.py --check)
set_tests_properties(tools/gen_alias_pattern_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_switch_nettype_alias_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_switch_nettype_alias_matrix.py --check)
set_tests_properties(tools/gen_switch_nettype_alias_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_covergroup_cross_override_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_covergroup_cross_override_matrix.py --check)
set_tests_properties(tools/gen_covergroup_cross_override_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_timing_path_duplicate_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_timing_path_duplicate_matrix.py --check)
set_tests_properties(tools/gen_timing_path_duplicate_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_width_notifier_threshold_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_width_notifier_threshold_matrix.py --check)
set_tests_properties(tools/gen_width_notifier_threshold_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_numeric_escape_logic_digit_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_numeric_escape_logic_digit_matrix.py --check)
set_tests_properties(tools/gen_numeric_escape_logic_digit_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_type_operator_dynamic_element_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_type_operator_dynamic_element_matrix.py --check)
set_tests_properties(tools/gen_type_operator_dynamic_element_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_struct_union_member_initializer_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_struct_union_member_initializer_matrix.py --check)
set_tests_properties(tools/gen_struct_union_member_initializer_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_ref_actual_deferred_dynamic_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_ref_actual_deferred_dynamic_matrix.py --check)
set_tests_properties(tools/gen_ref_actual_deferred_dynamic_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_assertion_formal_type_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_assertion_formal_type_matrix.py --check)
set_tests_properties(tools/gen_assertion_formal_type_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_assertion_event_formal_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_assertion_event_formal_matrix.py --check)
set_tests_properties(tools/gen_assertion_event_formal_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_skew_real_constant_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_skew_real_constant_matrix.py --check)
set_tests_properties(tools/gen_skew_real_constant_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_clockvar_target_proc_assign_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_clockvar_target_proc_assign_matrix.py --check)
set_tests_properties(tools/gen_clockvar_target_proc_assign_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_sequence_nondegenerate_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sequence_nondegenerate_matrix.py --check)
set_tests_properties(tools/gen_sequence_nondegenerate_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_sequence_cycle_actual_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sequence_cycle_actual_matrix.py --check)
set_tests_properties(tools/gen_sequence_cycle_actual_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_timing_condition_signals_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_timing_condition_signals_matrix.py --check)
set_tests_properties(tools/gen_timing_condition_signals_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_specparam_specify_ref_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_specparam_specify_ref_matrix.py --check)
set_tests_properties(tools/gen_specparam_specify_ref_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_multi_port_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_multi_port_matrix.py --check)
set_tests_properties(tools/gen_multi_port_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_tagged_union_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_tagged_union_matrix.py --check)
set_tests_properties(tools/gen_tagged_union_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_uwire_bidirectional_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_uwire_bidirectional_matrix.py --check)
set_tests_properties(tools/gen_uwire_bidirectional_matrix PROPERTIES LABELS Tools)
add_test(NAME tools/gen_floating_context_propagation_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_floating_context_propagation_matrix.py --check)
set_tests_properties(tools/gen_floating_context_propagation_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_clocking_declaration_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_clocking_declaration_matrix.py --check)
set_tests_properties(tools/gen_clocking_declaration_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_clock_name_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_clock_name_matrix.py --check)
set_tests_properties(tools/gen_clock_name_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_clock_condition_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_clock_condition_matrix.py --check)
set_tests_properties(tools/gen_clock_condition_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_checker_nesting_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_checker_nesting_matrix.py --check)
set_tests_properties(tools/gen_checker_nesting_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_event_argument_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_event_argument_matrix.py --check)
set_tests_properties(tools/gen_event_argument_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_assertion_action_scope_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_assertion_action_scope_matrix.py --check)
set_tests_properties(tools/gen_assertion_action_scope_matrix PROPERTIES LABELS Tools)

add_test(NAME tools/gen_port_near_delay_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_port_near_delay_matrix.py --check)
set_tests_properties(tools/gen_port_near_delay_matrix PROPERTIES LABELS Tools)
