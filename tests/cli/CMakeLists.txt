# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

if(KIRIMASIM_WITH_Z3)
    add_test(NAME cli/randomize_property
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_randomize_property_tests.py
                $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/randomize_property PROPERTIES LABELS Cli)

    add_test(NAME cli/solver_shutdown
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_solver_shutdown_tests.py
                $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/solver_shutdown PROPERTIES LABELS Cli)
endif()

# The counters of the concurrent assertion operator matrix (P5.4).
add_test(NAME cli/sva_operator_counts
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_sva_operator_counts.py
        --kirimasim $<TARGET_FILE:kirimasim> --check-omissions)
set_tests_properties(cli/sva_operator_counts PROPERTIES LABELS Cli TIMEOUT 600)
add_test(NAME cli/sva_multiclock_counts
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_sva_operator_counts.py
        --kirimasim $<TARGET_FILE:kirimasim> --counts sva_multiclock_counts.json)
set_tests_properties(cli/sva_multiclock_counts PROPERTIES LABELS Cli TIMEOUT 600)
add_test(NAME cli/sva_future_counts
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_sva_operator_counts.py
        --kirimasim $<TARGET_FILE:kirimasim> --counts sva_future_counts.json)
set_tests_properties(cli/sva_future_counts PROPERTIES LABELS Cli TIMEOUT 600)
foreach(matrix IN ITEMS abort instance)
    add_test(NAME cli/sva_${matrix}_counts
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_sva_operator_counts.py
            --kirimasim $<TARGET_FILE:kirimasim> --counts sva_${matrix}_counts.json)
    set_tests_properties(cli/sva_${matrix}_counts PROPERTIES LABELS Cli TIMEOUT 600)
endforeach()

add_test(NAME cli/vif_matrix_tiers
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vif_matrix_tiers.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/vif_matrix_tiers PROPERTIES LABELS Cli TIMEOUT 900)

add_test(NAME cli/clocking_matrix_tiers
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_clocking_matrix_tiers.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/clocking_matrix_tiers PROPERTIES LABELS Cli TIMEOUT 1200)

# SCHEDULER_SPEC.md 6.1: what nets show at time 0.
add_test(NAME cli/time_zero_nets
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_time_zero_net_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/time_zero_nets PROPERTIES LABELS Cli TIMEOUT 300)

# IEEE 1800-2023 6.19, 6.24.2 and 12.5; VALUE_SEMANTICS 7.4.
add_test(NAME cli/enum_membership
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_enum_membership_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/enum_membership PROPERTIES LABELS Cli TIMEOUT 300)

# Constant functions (11.4.2, 13.4.3) and assertion arguments (16.8.1, 16.12.18).
foreach(name IN ITEMS constant_updates assertion_formals)
    add_test(NAME cli/${name}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_${name}_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/${name} PROPERTIES LABELS Cli TIMEOUT 600)
endforeach()

# Every place of a variable x every selection x every statement.
add_test(NAME cli/composition
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_composition_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/composition PROPERTIES LABELS Cli TIMEOUT 900)
foreach(flag state=2 tier=native)
    string(REPLACE "=" "_" name ${flag})
    add_test(NAME cli/composition_${name}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_composition_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> -- --${flag})
    set_tests_properties(cli/composition_${name} PROPERTIES LABELS Cli TIMEOUT 900)
endforeach()

add_test(NAME cli/composition_judge
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_composition_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/composition_judge PROPERTIES LABELS Cli TIMEOUT 300)

# TEST_SUITE.md, "Random programs": 30 fixed seeds, without Icarus. The
# nightly job runs others, with it.
add_test(NAME cli/random_programs
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/random_programs.py
        --kirimasim $<TARGET_FILE:kirimasim> --jobs 2)
set_tests_properties(cli/random_programs PROPERTIES LABELS Cli TIMEOUT 600 PROCESSORS 2)

add_test(NAME cli/random_programs_judge
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_random_programs.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/random_programs_judge PROPERTIES LABELS Cli TIMEOUT 300)

# TEST_SUITE.md, "Random constraints": 100 fixed seeds. The nightly job runs
# others. The wide half of them needs the external solver.
if(KIRIMASIM_WITH_Z3)
    add_test(NAME cli/random_constraints
        COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/random_constraints.py
            --kirimasim $<TARGET_FILE:kirimasim> --count 100 --jobs 2)
    set_tests_properties(cli/random_constraints PROPERTIES LABELS Cli TIMEOUT 600 PROCESSORS 2)
    add_test(NAME cli/random_constraints_judge
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_random_constraints.py
            --kirimasim $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/random_constraints_judge PROPERTIES LABELS Cli TIMEOUT 600 PROCESSORS 2)
endif()

add_test(NAME cli/coverage_exclusions
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_coverage_exclusion_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/coverage_exclusions PROPERTIES LABELS Cli TIMEOUT 150)

add_test(NAME cli/coverage_wildcard
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_coverage_wildcard_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/coverage_wildcard PROPERTIES LABELS Cli TIMEOUT 150)

add_test(NAME cli/coverage_bin_forms
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_coverage_bin_forms.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/coverage_bin_forms PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/run_time_bins
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_run_time_bins_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/run_time_bins PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/coverage_value_resolution
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_coverage_value_resolution.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/coverage_value_resolution PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/coverage_cross_forms
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_coverage_cross_forms.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/coverage_cross_forms PROPERTIES LABELS Cli TIMEOUT 300)

# IEEE 1800-2023 19.5.1, 19.7.1: coverpoints of real expressions, and
# tolerance ranges in the bins of every coverpoint (11.4.13).
add_test(NAME cli/coverage_real
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_coverage_real_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/coverage_real PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/coverage_file
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_coverage_file_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/coverage_file PROPERTIES LABELS Cli)

add_test(NAME cli/coverage_sources
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_coverage_source_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/coverage_sources PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/coverage_types
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_coverage_type_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/coverage_types PROPERTIES LABELS Cli)

add_test(NAME cli/scalar_locals
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_scalar_locals.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/scalar_locals PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/simulation_threads
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_sim_threads_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/simulation_threads PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/unr_targets
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/unr_targets.py
            $<TARGET_FILE:kirimasim> $<TARGET_FILE:unr-targets>)
set_tests_properties(cli/unr_targets PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/toggle_coverage
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_toggle_coverage_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/toggle_coverage PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/expression_coverage
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_expression_coverage_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/expression_coverage PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/fsm_coverage
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_fsm_coverage_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/fsm_coverage PROPERTIES LABELS Cli TIMEOUT 300)

# Source positions of text expanded from macros and of included text, in
# SIR, the coverage file and messages, by tools/gen_source_position_matrix.py.
add_test(NAME cli/source_position
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_source_position_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/source_position PROPERTIES LABELS Cli TIMEOUT 300)

# The place that front's diagnostics name in macro expansions, for the
# unsupported cells and the result files of
# tools/gen_diagnostic_macro_place_matrix.py.
add_test(NAME cli/diagnostic_macro_place
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_diagnostic_macro_place_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/diagnostic_macro_place PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/coverage_results
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_coverage_results_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/coverage_results PROPERTIES LABELS Cli)

add_test(NAME cli/coverage_load
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_coverage_load_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/coverage_load PROPERTIES LABELS Cli TIMEOUT 600)

add_test(NAME cli/specify_state
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_specify_state_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>
            --fst-reader $<TARGET_FILE:kirimasim_fst_dependency>)
set_tests_properties(cli/specify_state PROPERTIES LABELS Cli)

# P6 M1a and M3a (approved 2026-12-05): conditional edge-sensitive paths,
# ifnone, --timing-checks and the delayed signals, on the VM and native.
# P6 M1 (approved 2026-12-05) and M2 (approved 2026-12-06): module paths of
# every form, net delays and pulse control at module path outputs.
add_test(NAME cli/specify_p6
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_specify_p6_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/specify_p6 PROPERTIES LABELS Cli TIMEOUT 600)

# P6 M6 step 1 (approved 2026-12-06): $sdf_annotate with IOPATH, COND,
# CONDELSE, PATHPULSE and PATHPULSEPERCENT, on the VM and native.
add_test(NAME cli/sdf
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_sdf_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/sdf PROPERTIES LABELS Cli TIMEOUT 600)

# P6 M5 (approved 2026-12-06): trireg nets, their charge, decay and
# delays, by tools/gen_charge_matrix.py, and capacitive networks, by
# tools/gen_charge_network_matrix.py, on the VM and native.
add_test(NAME cli/charge
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_charge_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/charge PROPERTIES LABELS Cli TIMEOUT 900)

# P6 M5 step 3 (approved 2026-12-06): alias statements of parts,
# concatenations and arrays of nets, and the errors of switch terminals, by
# tools/gen_net_join_matrix.py, on the VM and native.
add_test(NAME cli/net_join
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_net_join_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/net_join PROPERTIES LABELS Cli TIMEOUT 900)

# P6 M3 (approved 2026-12-05): the timing checks evaluated, their reports,
# --timing-violations and the forms not supported, on the VM and native.
# P6 M4 (approved 2026-12-06): negative timing checks, by
# tools/gen_negative_timing_matrix.py.
add_test(NAME cli/timing_checks
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_timing_checks_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --ports nets)
set_tests_properties(cli/timing_checks PROPERTIES LABELS Cli TIMEOUT 900)
# The same with ports that are variables (23.2.2.3).
add_test(NAME cli/timing_checks_variables
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_timing_checks_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --ports variables)
set_tests_properties(cli/timing_checks_variables PROPERTIES LABELS Cli TIMEOUT 900)

add_test(NAME cli/relaxed_warnings
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_relaxed_warning_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/relaxed_warnings PROPERTIES LABELS Cli)

add_test(NAME cli/system_command
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_system_command_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/system_command PROPERTIES LABELS Cli TIMEOUT 600)

add_test(NAME cli/front_options
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_front_option_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/front_options PROPERTIES LABELS Cli)

add_test(NAME cli/standard_options
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_standard_option_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/standard_options PROPERTIES LABELS Cli)

add_test(NAME cli/library_map
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_library_map_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/library_map PROPERTIES LABELS Cli TIMEOUT 600)

add_test(NAME cli/parameter_option
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_parameter_option_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/parameter_option PROPERTIES LABELS Cli)

add_test(NAME cli/clocking
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_clocking_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/clocking PROPERTIES LABELS Cli)

add_test(NAME cli/clocking_condition_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_clocking_condition_matrix.py
            --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/clocking_condition_matrix PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/clocking_nba_indices
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_clocking_nba_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/clocking_nba_indices PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/dynamic_containers
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dynamic_container_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/dynamic_containers PROPERTIES LABELS Cli)

add_test(NAME cli/implicit_containers
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_implicit_container_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/implicit_containers PROPERTIES LABELS Cli TIMEOUT 180)

add_test(NAME cli/queue_write_warnings
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_queue_write_warning_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/queue_write_warnings PROPERTIES LABELS Cli)

add_test(NAME cli/delayed_nba
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_delayed_nba_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/delayed_nba PROPERTIES LABELS Cli)

add_test(NAME cli/program
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_program_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/program PROPERTIES LABELS Cli)

add_test(NAME cli/binary_scan
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_binary_scan_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/binary_scan PROPERTIES LABELS Cli)

add_test(NAME cli/binary_format
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_binary_format_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/binary_format PROPERTIES LABELS Cli)

add_test(NAME cli/pattern_format
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_pattern_format_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/pattern_format PROPERTIES LABELS Cli)

add_test(NAME cli/strength_format
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_strength_format_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/strength_format PROPERTIES LABELS Cli)

add_test(NAME cli/specify
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_specify_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/specify PROPERTIES LABELS Cli TIMEOUT 120)

add_test(NAME cli/autoflush
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_autoflush_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/autoflush PROPERTIES LABELS Cli)

add_test(NAME cli/append_fifo
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_append_fifo_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/append_fifo PROPERTIES LABELS Cli SKIP_RETURN_CODE 77 TIMEOUT 60)

add_test(NAME cli/result
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_result_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/result PROPERTIES LABELS Cli TIMEOUT 180)

add_test(NAME cli/scope_names
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_scope_names_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/scope_names PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/stop
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_stop_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/stop PROPERTIES LABELS Cli)

add_test(NAME cli/suspend
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_suspend_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/suspend PROPERTIES LABELS Cli TIMEOUT 600)

add_test(NAME cli/wall_time
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_wall_time_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/wall_time PROPERTIES LABELS Cli)

add_test(NAME cli/bounds_check
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_bounds_check_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/bounds_check PROPERTIES LABELS Cli)

add_test(NAME cli/bits_query
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_bits_query_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/bits_query PROPERTIES LABELS Cli)

add_test(NAME cli/runtime_array_query
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_runtime_array_query_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/runtime_array_query PROPERTIES LABELS Cli)

add_test(NAME cli/struct_events
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_struct_event_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/struct_events PROPERTIES LABELS Cli)

add_test(NAME cli/cond_x
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_cond_x_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/cond_x PROPERTIES LABELS Cli)

add_test(NAME cli/runtime_string_format
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_runtime_string_format_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/runtime_string_format PROPERTIES LABELS Cli)

add_test(NAME cli/runtime_plusargs
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_runtime_plusargs_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/runtime_plusargs PROPERTIES LABELS Cli)

add_test(NAME cli/runtime_scan
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_runtime_scan_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/runtime_scan PROPERTIES LABELS Cli)

# Command-line tests: options, exit codes and messages (CLI.md).
add_test(NAME cli/slang_warnings
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_slang_warning_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/slang_warnings PROPERTIES LABELS Cli)

add_test(NAME cli/elaboration_limits
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_elaboration_limit_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/elaboration_limits PROPERTIES LABELS Cli)

add_test(NAME cli/compatibility_modes
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_compatibility_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --section modes
        --diagnostic-profile ${KIRIMASIM_SUITE_DIAGNOSTICS})
set_tests_properties(cli/compatibility_modes PROPERTIES LABELS Cli)
# The drivers section starts kirimasim 1,728 times; one test for each mode
# keeps it well inside the time limit on the sanitizer builds of CI.
foreach(mode run parse dump-sir)
    string(REPLACE "-" "_" name "${mode}")
    add_test(NAME cli/executable_drivers_${name}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_compatibility_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --section drivers --mode ${mode})
    set_tests_properties(cli/executable_drivers_${name} PROPERTIES LABELS Cli)
endforeach()

if(KIRIMASIM_WITH_DPI)
    add_library(kirimasim_dpi_scalars MODULE dpi_scalars.c)
    target_include_directories(kirimasim_dpi_scalars PRIVATE ${PROJECT_SOURCE_DIR}/src/kernel/include)
    set_target_properties(kirimasim_dpi_scalars PROPERTIES PREFIX "" SUFFIX "${CMAKE_SHARED_LIBRARY_SUFFIX}")
    if(APPLE)
        target_link_options(kirimasim_dpi_scalars PRIVATE LINKER:-undefined,dynamic_lookup)
    endif()
    set(dpi_fixture_args --dpi-library $<TARGET_FILE:kirimasim_dpi_scalars>)
    add_test(NAME cli/dpi_scalar_calls
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_scalar_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --library $<TARGET_FILE:kirimasim_dpi_scalars>
            --fixture-cc "${CMAKE_C_COMPILER}" --fixture-cxx "${CMAKE_CXX_COMPILER}")
    set_tests_properties(cli/dpi_scalar_calls PROPERTIES LABELS Cli TIMEOUT 180)
    add_test(NAME cli/dpi_task_calls
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_task_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --library $<TARGET_FILE:kirimasim_dpi_scalars>)
    set_tests_properties(cli/dpi_task_calls PROPERTIES LABELS Cli TIMEOUT 120)
    add_library(kirimasim_dpi_scopes MODULE dpi_scopes.c dpi_time.c)
    target_include_directories(kirimasim_dpi_scopes PRIVATE ${PROJECT_SOURCE_DIR}/src/kernel/include)
    set_target_properties(kirimasim_dpi_scopes PROPERTIES PREFIX "" SUFFIX "${CMAKE_SHARED_LIBRARY_SUFFIX}")
    if(APPLE)
        target_link_options(kirimasim_dpi_scopes PRIVATE LINKER:-undefined,dynamic_lookup)
    endif()
    add_test(NAME cli/dpi_time
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_time_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --library $<TARGET_FILE:kirimasim_dpi_scopes>)
    set_tests_properties(cli/dpi_time PROPERTIES LABELS Cli TIMEOUT 180)
    add_test(NAME cli/dpi_context_scopes
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_scope_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --library $<TARGET_FILE:kirimasim_dpi_scopes>)
    set_tests_properties(cli/dpi_context_scopes PROPERTIES LABELS Cli TIMEOUT 180)
    add_test(NAME cli/uvm_dpi
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_uvm_dpi_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --library $<TARGET_FILE:kirimasim_dpi_scopes>)
    set_tests_properties(cli/uvm_dpi PROPERTIES LABELS Cli TIMEOUT 120)
    add_test(NAME cli/uvm_hdl_names
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_uvm_hdl_name_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/uvm_hdl_names PROPERTIES LABELS Cli TIMEOUT 180)
    add_test(NAME cli/constant_array_names
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_constant_array_name_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/constant_array_names PROPERTIES LABELS Cli TIMEOUT 180)
    add_test(NAME cli/dpi_host_services
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_host_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --library $<TARGET_FILE:kirimasim_dpi_scopes>)
    set_tests_properties(cli/dpi_host_services PROPERTIES LABELS Cli TIMEOUT 120)
    add_library(kirimasim_dpi_exports MODULE dpi_exports.c)
    target_include_directories(kirimasim_dpi_exports PRIVATE ${PROJECT_SOURCE_DIR}/src/kernel/include)
    set_target_properties(kirimasim_dpi_exports PROPERTIES PREFIX "" SUFFIX "${CMAKE_SHARED_LIBRARY_SUFFIX}")
    if(APPLE)
        target_link_options(kirimasim_dpi_exports PRIVATE LINKER:-undefined,dynamic_lookup)
    endif()
    add_test(NAME cli/dpi_function_exports
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_export_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --library $<TARGET_FILE:kirimasim_dpi_exports>)
    set_tests_properties(cli/dpi_function_exports PROPERTIES LABELS Cli TIMEOUT 150)
    add_library(kirimasim_dpi_export_values MODULE dpi_export_values.c)
    target_include_directories(kirimasim_dpi_export_values PRIVATE ${PROJECT_SOURCE_DIR}/src/kernel/include)
    set_target_properties(kirimasim_dpi_export_values PROPERTIES PREFIX "" SUFFIX "${CMAKE_SHARED_LIBRARY_SUFFIX}")
    if(APPLE)
        target_link_options(kirimasim_dpi_export_values PRIVATE LINKER:-undefined,dynamic_lookup)
    endif()
    add_test(NAME cli/dpi_export_values
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_export_value_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --library $<TARGET_FILE:kirimasim_dpi_export_values>)
    set_tests_properties(cli/dpi_export_values PROPERTIES LABELS Cli TIMEOUT 150)
    add_library(kirimasim_dpi_export_tasks MODULE dpi_export_tasks.c)
    target_include_directories(kirimasim_dpi_export_tasks PRIVATE ${PROJECT_SOURCE_DIR}/src/kernel/include)
    set_target_properties(kirimasim_dpi_export_tasks PROPERTIES PREFIX "" SUFFIX "${CMAKE_SHARED_LIBRARY_SUFFIX}")
    if(APPLE)
        target_link_options(kirimasim_dpi_export_tasks PRIVATE LINKER:-undefined,dynamic_lookup)
    endif()
    add_test(NAME cli/dpi_export_tasks
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_export_task_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --library $<TARGET_FILE:kirimasim_dpi_export_tasks>)
    set_tests_properties(cli/dpi_export_tasks PROPERTIES LABELS Cli TIMEOUT 150)
    if(KIRIMASIM_DPI_FIBER)
        add_library(kirimasim_dpi_timed_exports MODULE dpi_timed_exports.c)
        target_include_directories(kirimasim_dpi_timed_exports PRIVATE ${PROJECT_SOURCE_DIR}/src/kernel/include)
        set_target_properties(kirimasim_dpi_timed_exports PROPERTIES PREFIX "" SUFFIX "${CMAKE_SHARED_LIBRARY_SUFFIX}")
        if(APPLE)
            target_link_options(kirimasim_dpi_timed_exports PRIVATE LINKER:-undefined,dynamic_lookup)
        endif()
        add_test(NAME cli/dpi_timed_exports
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_timed_export_tests.py
                --kirimasim $<TARGET_FILE:kirimasim> --library $<TARGET_FILE:kirimasim_dpi_timed_exports>)
        set_tests_properties(cli/dpi_timed_exports PROPERTIES LABELS Cli TIMEOUT 300)
    endif()
    add_library(kirimasim_dpi_arrays MODULE dpi_open_arrays.c dpi_select.c)
    target_include_directories(kirimasim_dpi_arrays PRIVATE ${PROJECT_SOURCE_DIR}/src/kernel/include)
    set_target_properties(kirimasim_dpi_arrays PROPERTIES PREFIX "" SUFFIX "${CMAKE_SHARED_LIBRARY_SUFFIX}")
    if(APPLE)
        target_link_options(kirimasim_dpi_arrays PRIVATE LINKER:-undefined,dynamic_lookup)
    endif()
    add_test(NAME cli/dpi_select
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_select_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --library $<TARGET_FILE:kirimasim_dpi_arrays>)
    set_tests_properties(cli/dpi_select PROPERTIES LABELS Cli TIMEOUT 180)
    add_test(NAME cli/dpi_open_arrays
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_array_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --library $<TARGET_FILE:kirimasim_dpi_arrays>)
    set_tests_properties(cli/dpi_open_arrays PROPERTIES LABELS Cli TIMEOUT 180)
    add_test(NAME cli/dpi_packed_calls
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_packed_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --library $<TARGET_FILE:kirimasim_dpi_scalars>)
    set_tests_properties(cli/dpi_packed_calls PROPERTIES LABELS Cli TIMEOUT 180)
    add_test(NAME cli/dpi_aggregates
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_aggregate_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --cc "${CMAKE_C_COMPILER}"
            --include ${PROJECT_SOURCE_DIR}/src/kernel/include)
    set_tests_properties(cli/dpi_aggregates PROPERTIES LABELS Cli TIMEOUT 300)
    add_test(NAME cli/dpi_pure_operands
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_pure_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --cc "${CMAKE_C_COMPILER}")
    set_tests_properties(cli/dpi_pure_operands PROPERTIES LABELS Cli TIMEOUT 300)
endif()

add_test(NAME cli/options
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_cli_tests.py ${dpi_fixture_args}
        --diagnostic-profile ${KIRIMASIM_SUITE_DIAGNOSTICS}
        --kirimasim $<TARGET_FILE:kirimasim>
        --fst-reader $<TARGET_FILE:kirimasim_fst_dependency>)
set_tests_properties(cli/options PROPERTIES LABELS Cli)

add_test(NAME cli/common_input
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_common_input_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/common_input PROPERTIES LABELS Cli)

add_test(NAME cli/mintypmax
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_mintypmax_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/mintypmax PROPERTIES LABELS Cli)

# The default of --max-slot-events takes seconds to reach (CLI.md 2.6:
# about 7 in release and 32 in asan), so its case runs in the release
# configuration only.
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    add_test(NAME cli/slot_event_default
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_cli_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --slot-event-default)
    set_tests_properties(cli/slot_event_default PROPERTIES LABELS Cli)
endif()

add_test(NAME cli/process_limit
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_process_limit_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/process_limit PROPERTIES LABELS Cli)

add_test(NAME cli/init_values
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_init_values_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/init_values PROPERTIES LABELS Cli)

# 360 sources run under four policies; one test for each scope keeps it well
# inside the time limit on the sanitizer builds of CI. Each case name starts
# with its scope, so "<scope>-" selects the 60 cases of one scope.
foreach(scope module interface program generate package unit)
    add_test(NAME cli/aggregate_return_lifetime_${scope}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_aggregate_return_lifetime_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --only ${scope}-)
    set_tests_properties(cli/aggregate_return_lifetime_${scope} PROPERTIES LABELS Cli)
endforeach()

add_test(NAME cli/report_pulses
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_report_pulses_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/report_pulses PROPERTIES LABELS Cli)

add_test(NAME cli/mixed_foreach
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_mixed_foreach_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/mixed_foreach PROPERTIES LABELS Cli)

add_test(NAME cli/struct_array_members
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_struct_array_member_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/struct_array_members PROPERTIES LABELS Cli)

add_test(NAME cli/record_patterns
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_record_pattern_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/record_patterns PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/event_nba_ref_array
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_event_nba_ref_array_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/event_nba_ref_array PROPERTIES LABELS Cli)

add_test(NAME cli/event_nba_ref_window
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_event_nba_ref_window_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/event_nba_ref_window PROPERTIES LABELS Cli)

add_test(NAME cli/delayed_ref_nba
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_delayed_ref_nba_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/delayed_ref_nba PROPERTIES LABELS Cli)

add_test(NAME cli/delayed_ref_selection
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_delayed_ref_selection_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/delayed_ref_selection PROPERTIES LABELS Cli)

add_test(NAME cli/nba_arena
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_nba_arena_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/nba_arena PROPERTIES LABELS Cli)

add_test(NAME cli/ref_nba_selection
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_ref_nba_selection_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/ref_nba_selection PROPERTIES LABELS Cli)

add_executable(kirimasim_dpi_library_session dpi_library_session.cpp
    ${PROJECT_SOURCE_DIR}/src/driver/dpi_loader.cpp)
target_include_directories(kirimasim_dpi_library_session PRIVATE
    ${PROJECT_SOURCE_DIR}/src/driver ${PROJECT_SOURCE_DIR}/src/kernel/include)
target_link_libraries(kirimasim_dpi_library_session PRIVATE ${CMAKE_DL_LIBS})
add_test(NAME cli/dpi_libraries
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dpi_library_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --session $<TARGET_FILE:kirimasim_dpi_library_session>
        --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/dpi_libraries PROPERTIES LABELS Cli TIMEOUT 180)

add_test(NAME cli/vpi
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi PROPERTIES LABELS Cli TIMEOUT 180)

add_test(NAME cli/vpi_release
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_release_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_release PROPERTIES LABELS Cli TIMEOUT 180)

add_test(NAME cli/vpi_parameters
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_parameter_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc "${CMAKE_C_COMPILER}")
set_tests_properties(cli/vpi_parameters PROPERTIES LABELS Cli TIMEOUT 120)

add_test(NAME cli/vpi_scope_traversal
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_scope_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc "${CMAKE_C_COMPILER}" --cxx "${CMAKE_CXX_COMPILER}")
set_tests_properties(cli/vpi_scope_traversal PROPERTIES LABELS Cli TIMEOUT 180)

add_test(NAME cli/vpi_object_format
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_object_format_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/vpi_object_format PROPERTIES LABELS Cli TIMEOUT 180)

add_test(NAME cli/vpi_packed_bit
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_packed_bit_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_packed_bit PROPERTIES LABELS Cli TIMEOUT 180)

add_test(NAME cli/vpi_identity
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_identity_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_identity PROPERTIES LABELS Cli TIMEOUT 180)

add_test(NAME cli/vpi_argument_declaration
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_argument_declaration_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_argument_declaration PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 38.9, 38.15, 38.34: what the literal arguments of a call are.
add_test(NAME cli/vpi_literals
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_literal_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_literals PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 6.19.4, 37.17: VPI gives an enumeration the bounds of its base type.
add_test(NAME cli/vpi_bounds
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_bounds_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_bounds PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 38.36.1, 15.5: cbValueChange on named events.
add_test(NAME cli/vpi_event_callbacks
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_event_callback_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_event_callbacks PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 37.41: what VPI says of the routines of the foreign language interface.
add_test(NAME cli/vpi_routines
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_routines_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_routines PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 37.10, 33.7: the directives and the binding of an instance.
add_test(NAME cli/vpi_instances
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_instances_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_instances PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 37.80, 38.36.3: the callbacks of an object and of the scope.
add_test(NAME cli/vpi_callback_objects
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_callback_objects_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_callback_objects PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 37.42: the properties of calls.
add_test(NAME cli/vpi_calls
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_calls_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_calls PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 37.17: variables of type chandle.
add_test(NAME cli/vpi_chandles
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_chandles_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_chandles PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 37.42: real and shortreal arguments.
add_test(NAME cli/vpi_real_arguments
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_real_arguments_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_real_arguments PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 37.25, 37.29, 37.59: what the names of types, constants and interfaces lead to.
add_test(NAME cli/vpi_type_relations
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_type_relations_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_type_relations PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 19.5, 25.7: where a constructor sets the constants of a
# covergroup's bins, and how a modport imports a method of another module.
add_test(NAME cli/declaration_places
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_declaration_place_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/declaration_places PROPERTIES LABELS Cli TIMEOUT 300)

# IEEE 1800-2023 37.15: the reference objects of ref ports.
add_test(NAME cli/vpi_references
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_references_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_references PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 37.8: the tasks and functions of an interface that modules define.
add_test(NAME cli/vpi_interface_methods
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_interface_methods_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_interface_methods PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 37.83: the attributes of the source.
add_test(NAME cli/vpi_attributes
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_attributes_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_attributes PROPERTIES LABELS Cli TIMEOUT 180)

# IEEE 1800-2023 37.36: the definitions of user-defined primitives.
add_test(NAME cli/vpi_primitives
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_primitives_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_primitives PROPERTIES LABELS Cli TIMEOUT 180)

add_test(NAME cli/vpi_next_time
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_next_time_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_next_time PROPERTIES LABELS Cli TIMEOUT 180)

add_test(NAME cli/vpi_call_boundary
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_boundary_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_call_boundary PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/vpi_time_callbacks
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_time_callback_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_time_callbacks PROPERTIES LABELS Cli TIMEOUT 600)

add_test(NAME cli/vpi_values
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_value_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_values PROPERTIES LABELS Cli TIMEOUT 600)

add_test(NAME cli/vpi_scaling
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_scaling_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_scaling PROPERTIES LABELS Cli TIMEOUT 600)

add_test(NAME cli/vpi_objects
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_object_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_objects PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/vpi_model
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_model PROPERTIES LABELS Cli TIMEOUT 600)

add_test(NAME cli/vpi_connections
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix connection)
set_tests_properties(cli/vpi_connections PROPERTIES LABELS Cli TIMEOUT 600)
add_test(NAME cli/vpi_types
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix type)
set_tests_properties(cli/vpi_types PROPERTIES LABELS Cli TIMEOUT 600)
add_test(NAME cli/vpi_aggregates
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix aggregate)
set_tests_properties(cli/vpi_aggregates PROPERTIES LABELS Cli TIMEOUT 600)
add_test(NAME cli/vpi_scopes
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix scope)
set_tests_properties(cli/vpi_scopes PROPERTIES LABELS Cli TIMEOUT 600)
add_test(NAME cli/vpi_classes
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix class)
set_tests_properties(cli/vpi_classes PROPERTIES LABELS Cli TIMEOUT 600)
add_test(NAME cli/vpi_assertions
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix assertion)
set_tests_properties(cli/vpi_assertions PROPERTIES LABELS Cli TIMEOUT 600)
add_test(NAME cli/vpi_assertion_callbacks
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix callback)
set_tests_properties(cli/vpi_assertion_callbacks PROPERTIES LABELS Cli TIMEOUT 600)
add_test(NAME cli/vpi_statement_callbacks
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix statement)
set_tests_properties(cli/vpi_statement_callbacks PROPERTIES LABELS Cli TIMEOUT 900)
add_test(NAME cli/vpi_threads
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix thread)
set_tests_properties(cli/vpi_threads PROPERTIES LABELS Cli TIMEOUT 900)

add_test(NAME cli/vpi_class_objects
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix object)
set_tests_properties(cli/vpi_class_objects PROPERTIES LABELS Cli TIMEOUT 900)

add_test(NAME cli/vpi_waiting
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix waiting)
set_tests_properties(cli/vpi_waiting PROPERTIES LABELS Cli TIMEOUT 900)

# P5 V8a (IEEE 1800-2023 37.3.5, 37.47, 37.59, 38.36.1): the values of
# expressions and of continuous assignments.
add_test(NAME cli/vpi_expressions
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix expression)
set_tests_properties(cli/vpi_expressions PROPERTIES LABELS Cli TIMEOUT 900)

# P5 V8b (IEEE 1800-2023 10.6.2, 38.34, 38.35, 38.36.1): writes to nets, their
# parts and elements, strengths, and callbacks on whole arrays.
add_test(NAME cli/vpi_writes
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix write)
set_tests_properties(cli/vpi_writes PROPERTIES LABELS Cli TIMEOUT 900)

# P5 V8c (IEEE 1800-2023 37.17, 37.22, 38.34, 38.36.1): the elements of dynamic
# arrays, queues and associative arrays.
add_test(NAME cli/vpi_containers
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix container)
set_tests_properties(cli/vpi_containers PROPERTIES LABELS Cli TIMEOUT 900)

# IEEE 1800-2023 37.16, 37.23 and 37.24: declarations of nettypes with the nets
# that have them, and interconnect nets with the net that each is simulated as.
add_test(NAME cli/vpi_nettypes
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_nettype_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_nettypes PROPERTIES LABELS Cli TIMEOUT 900)
add_test(NAME cli/vpi_interconnects
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_interconnect_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_interconnects PROPERTIES LABELS Cli TIMEOUT 900)

# P5 V8d (IEEE 1800-2023 37.13, 38.10, 38.32): the delays of paths, checks,
# primitives, assignments and ports, read and written, with min:typ:max.
add_test(NAME cli/vpi_object_delays
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix delay)
set_tests_properties(cli/vpi_object_delays PROPERTIES LABELS Cli TIMEOUT 900)

# P5 V7e (IEEE 1800-2023 37.37, 38.22): the paths between modules, their
# delays, and what --vpi-delays alone changes, which is nothing.
add_test(NAME cli/vpi_paths
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_model_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --matrix path)
set_tests_properties(cli/vpi_paths PROPERTIES LABELS Cli TIMEOUT 900)
add_test(NAME cli/vpi_path_delay_option
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_path_delay_option_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/vpi_path_delay_option PROPERTIES LABELS Cli TIMEOUT 900)
add_test(NAME cli/load_point_kinds
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_load_point_kind_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/load_point_kinds PROPERTIES LABELS Cli TIMEOUT 900)

add_test(NAME cli/c_forces
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_c_force_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/c_forces PROPERTIES LABELS Cli TIMEOUT 900)

add_test(NAME cli/vpi_timing
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_timing_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_timing PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/vpi_delays
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_delay_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_delays PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/vpi_delay_writes
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_delay_write_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_delay_writes PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/coverage_control
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_coverage_control_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/coverage_control PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/vpi_coverage
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_coverage_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_coverage PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/fsm_pragmas
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_fsm_pragma_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/fsm_pragmas PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/vpi_net
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_net_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>
        --fst-reader $<TARGET_FILE:kirimasim_fst_dependency> --cc ${CMAKE_C_COMPILER})
set_tests_properties(cli/vpi_net PROPERTIES LABELS Cli TIMEOUT 180)
add_test(NAME cli/vpi_net_native
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_vpi_net_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --cc ${CMAKE_C_COMPILER} --tier=native)
set_tests_properties(cli/vpi_net_native PROPERTIES LABELS Cli TIMEOUT 1800)

add_test(NAME cli/randsequence
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_randsequence_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --roundtrip $<TARGET_FILE:kirimasim_sir_roundtrip>)
set_tests_properties(cli/randsequence PROPERTIES LABELS Cli)

add_test(NAME cli/sampled_values
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_sampled_value_tests.py
            --kirimasim $<TARGET_FILE:kirimasim> --roundtrip $<TARGET_FILE:kirimasim_sir_roundtrip>)
set_tests_properties(cli/sampled_values PROPERTIES LABELS Cli)

add_test(NAME cli/sampled_history_matrix
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/gen_sampled_history_matrix.py
            --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/sampled_history_matrix PROPERTIES LABELS Cli TIMEOUT 300)

add_test(NAME cli/fixed_container_rows
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_fixed_row_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --roundtrip $<TARGET_FILE:kirimasim_sir_roundtrip>)
set_tests_properties(cli/fixed_container_rows PROPERTIES LABELS Cli)

add_test(NAME cli/virtual_interfaces
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_virtual_interface_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --roundtrip $<TARGET_FILE:kirimasim_sir_roundtrip>)
set_tests_properties(cli/virtual_interfaces PROPERTIES LABELS Cli)

add_test(NAME cli/associative_class_foreach
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_class_key_foreach_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/associative_class_foreach PROPERTIES LABELS Cli)

add_test(NAME cli/associative_struct_keys
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_associative_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> --roundtrip $<TARGET_FILE:kirimasim_sir_roundtrip>)
set_tests_properties(cli/associative_struct_keys PROPERTIES LABELS Cli)

add_test(NAME cli/sir_file
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_sir_file_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/sir_file PROPERTIES LABELS Cli)

add_executable(kirimasim_native_loop_probe native_loop_checkpoints.cpp)
target_link_libraries(kirimasim_native_loop_probe PRIVATE kirimasim_kernel ${CMAKE_DL_LIBS})

add_test(NAME cli/native_cache_modes
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_native_cache_mode_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/native_cache_modes PROPERTIES LABELS Cli)

# These cases compile generated modules. Give each independent group the
# preset timeout and its own temporary directory on both local and hosted CI.
foreach(group IN ITEMS simulation native cache)
    if(group STREQUAL "simulation")
        set(island_test cli/static_islands)
    else()
        set(island_test cli/static_islands_${group})
    endif()
    add_test(NAME ${island_test}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_static_islands_tests.py
                --kirimasim $<TARGET_FILE:kirimasim> --checkpoint-host $<TARGET_FILE:kirimasim_native_loop_probe>
                --group ${group})
    set_tests_properties(${island_test} PROPERTIES LABELS Cli)
endforeach()
# always @* in islands: one test for each reader of the matrix.
foreach(group IN ITEMS none always_comb late-event monitor waveform rules)
    string(REPLACE "-" "_" name ${group})
    add_test(NAME cli/comb_at_islands_${name}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_comb_at_islands_tests.py
                --kirimasim $<TARGET_FILE:kirimasim> --group ${group})
    set_tests_properties(cli/comb_at_islands_${name} PROPERTIES LABELS Cli)
endforeach()
# Level functions of islands: one test for each reader of the two matrices, and
# one for each other group.
foreach(group IN ITEMS none inside outside clocked feedback late-event monitor waveform wide-none
                       wide-inside wide-outside wide-clocked wide-feedback wide-late-event
                       wide-monitor wide-waveform order sizes loops ordinary tables)
    string(REPLACE "-" "_" name ${group})
    add_test(NAME cli/level_functions_${name}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_level_functions_tests.py
                --kirimasim $<TARGET_FILE:kirimasim> --group ${group})
    set_tests_properties(cli/level_functions_${name} PROPERTIES LABELS Cli)
endforeach()
# Clocked members of level functions, in the same way.
foreach(group IN ITEMS none outside clock late-clock late-monitor force second-clock waveform order
                       limits ordinary tables)
    string(REPLACE "-" "_" name ${group})
    add_test(NAME cli/clocked_levels_${name}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_clocked_level_tests.py
                --kirimasim $<TARGET_FILE:kirimasim> --group ${group})
    set_tests_properties(cli/clocked_levels_${name} PROPERTIES LABELS Cli)
endforeach()
# Marks for changes that come from elsewhere or while other work waits.
foreach(group IN ITEMS nothing event late-event random-0 random-1 random-2 random-3)
    string(REPLACE "-" "_" name ${group})
    add_test(NAME cli/level_marks_${name}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_level_marks_tests.py
                --kirimasim $<TARGET_FILE:kirimasim> --group ${group})
    set_tests_properties(cli/level_marks_${name} PROPERTIES LABELS Cli)
endforeach()
# Generated bodies with locals, counted loops, wide values and the items of
# case statements.
foreach(group IN ITEMS loops wide operations match parts ordinary)
    add_test(NAME cli/native_bodies_${group}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_native_body_tests.py
                --kirimasim $<TARGET_FILE:kirimasim> --group ${group})
    set_tests_properties(cli/native_bodies_${group} PROPERTIES LABELS Cli)
endforeach()
# Generated functions: locals, loops, wide values and outputs.
foreach(group IN ITEMS matrix random ordinary)
    add_test(NAME cli/native_functions_${group}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_native_function_tests.py
                --kirimasim $<TARGET_FILE:kirimasim> --group ${group})
    set_tests_properties(cli/native_functions_${group} PROPERTIES LABELS Cli)
endforeach()
# Bodies that generated code and the VM run in turns.
foreach(group IN ITEMS matrix random limits report)
    add_test(NAME cli/shared_bodies_${group}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_shared_body_tests.py
                --kirimasim $<TARGET_FILE:kirimasim> --group ${group})
    set_tests_properties(cli/shared_bodies_${group} PROPERTIES LABELS Cli)
endforeach()
# Violations of unique, unique0 and priority found by generated code.
foreach(group IN ITEMS matrix fork random control ordinary)
    add_test(NAME cli/native_violations_${group}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_native_violation_tests.py
                --kirimasim $<TARGET_FILE:kirimasim> --group ${group})
    set_tests_properties(cli/native_violations_${group} PROPERTIES LABELS Cli)
endforeach()
foreach(replay IN ITEMS waiting_task fork_wait cancel_wait process_wait wait_segments comb_observation nba_issue)
    add_test(NAME cli/replay_${replay}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_p4_${replay}.py
                $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/replay_${replay} PROPERTIES LABELS Cli)
endforeach()

add_test(NAME cli/static_reach
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_static_reach_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/static_reach PROPERTIES LABELS Cli)

add_test(NAME cli/ref_ports
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_ref_port_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/ref_ports PROPERTIES LABELS Cli)

add_test(NAME cli/extern_methods
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_extern_method_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/extern_methods PROPERTIES LABELS Cli)

add_test(NAME cli/real_literal_range
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_real_literal_range_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/real_literal_range PROPERTIES LABELS Cli)

add_test(NAME cli/unsupported_declarations
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_unsupported_declarations_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/unsupported_declarations PROPERTIES LABELS Cli)

add_test(NAME cli/associative_xz
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_associative_xz_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/associative_xz PROPERTIES LABELS Cli)

add_test(NAME cli/process_class
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_process_class_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/process_class PROPERTIES LABELS Cli)

add_test(NAME cli/process_suspend
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_process_suspend_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/process_suspend PROPERTIES LABELS Cli)

add_test(NAME cli/covergroup_errors
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_covergroup_error_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/covergroup_errors PROPERTIES LABELS Cli)
add_test(NAME cli/coverage_names
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_coverage_name_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/coverage_names PROPERTIES LABELS Cli)
add_test(NAME cli/covergroup_inheritance
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_covergroup_inheritance_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/covergroup_inheritance PROPERTIES LABELS Cli)
add_test(NAME cli/object_stream
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_object_stream_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/object_stream PROPERTIES LABELS Cli)

add_test(NAME cli/semaphore_key_count
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_semaphore_key_count_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/semaphore_key_count PROPERTIES LABELS Cli)

add_test(NAME cli/process_self_receiver
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_process_self_receiver_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/process_self_receiver PROPERTIES LABELS Cli)

add_test(NAME cli/pattern_handle
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_pattern_handle_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/pattern_handle PROPERTIES LABELS Cli)

add_test(NAME cli/display_handle
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_display_handle_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/display_handle PROPERTIES LABELS Cli)

add_test(NAME cli/struct_container_pattern
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_struct_container_pattern_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/struct_container_pattern PROPERTIES LABELS Cli)

# P5 (IEEE 1800-2023 21.2.1.7, 7.10.2): %p of containers in structures in
# containers, and whole elements put into queues and taken out.
add_test(NAME cli/nested_patterns
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_nested_pattern_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/nested_patterns PROPERTIES LABELS Cli)

# IEEE 1800-2023 11.4.14.4: ranges of arrays in streaming concatenations.
add_test(NAME cli/stream_ranges
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_stream_range_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/stream_ranges PROPERTIES LABELS Cli)

# IEEE 1800-2023 7.3: unions that are neither packed nor tagged.
add_test(NAME cli/untagged_unions
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_union_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/untagged_unions PROPERTIES LABELS Cli)

# IEEE 1800-2023 6.6.7: nets of user-defined nettypes.
add_test(NAME cli/user_nettypes
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_nettype_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/user_nettypes PROPERTIES LABELS Cli)

# IEEE 1800-2023 6.6.8, 23.3.3.7: interconnect nets.
add_test(NAME cli/interconnect_nets
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_interconnect_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/interconnect_nets PROPERTIES LABELS Cli)

# IEEE 1800-2023 20.15: $q_initialize and its like.
add_test(NAME cli/job_queues
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_job_queue_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/job_queues PROPERTIES LABELS Cli)

# IEEE 1800-2023 20.16: $async$and$array and its like.
add_test(NAME cli/logic_arrays
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_logic_array_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/logic_arrays PROPERTIES LABELS Cli)

# IEEE 1800-2023 21.7.3, 21.7.4: the extended VCD files of $dumpports.
add_test(NAME cli/dump_ports
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_dump_port_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/dump_ports PROPERTIES LABELS Cli)

# IEEE 1800-2023 23.2.2.1, 23.2.2.2: ports given as .p(expression).
add_test(NAME cli/header_ports
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_header_port_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/header_ports PROPERTIES LABELS Cli)

# IEEE 1800-2023 6.7.1: nets of unpacked structures.
add_test(NAME cli/structure_nets
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_structure_net_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/structure_nets PROPERTIES LABELS Cli)

# IEEE 1800-2023 28.6, 28.12: strengths on elements of arrays of nets.
add_test(NAME cli/net_array_gates
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_net_array_gate_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/net_array_gates PROPERTIES LABELS Cli)

# IEEE 1800-2023 9.4.2, 10.4, 11.4.12: an assignment is one change.
add_test(NAME cli/joined_writes
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_joined_writes_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/joined_writes PROPERTIES LABELS Cli)

# IEEE 1800-2023 7.5, 7.6, 7.10, 10.10: values of containers of structures.
add_test(NAME cli/struct_containers
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_struct_container_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/struct_containers PROPERTIES LABELS Cli)

# IEEE 1800-2023 7.8: keys of any type and the wildcard index.
add_test(NAME cli/associative_keys
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_key_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/associative_keys PROPERTIES LABELS Cli)

# IEEE 1800-2023 8.30: weak references, also while waits depend on them.
add_test(NAME cli/weak_references
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_weak_reference_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/weak_references PROPERTIES LABELS Cli)

# IEEE 1800-2023 13.5.2: references to class handles in objects and containers.
add_test(NAME cli/class_references
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_class_reference_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/class_references PROPERTIES LABELS Cli)

# IEEE 1800-2023 6.23: the type operator as an operand.
add_test(NAME cli/type_operands
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_type_operand_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/type_operands PROPERTIES LABELS Cli)

# IEEE 1800-2023 15.4.9: mailboxes of any type, and classes that extend one.
add_test(NAME cli/collected_waits
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_collected_waits_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/collected_waits PROPERTIES LABELS Cli)
add_test(NAME cli/untyped_mailbox
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_untyped_mailbox_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/untyped_mailbox PROPERTIES LABELS Cli)

# IEEE 1800-2023 18.5: reductions, disable soft, dist default and tolerances,
# static blocks, sizes in solve before, and prototypes without a block.
set(constraint_form_options "")
if(NOT KIRIMASIM_WITH_Z3)
    set(constraint_form_options --no-solver)
endif()
add_test(NAME cli/constraint_forms
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_constraint_form_tests.py
        --kirimasim $<TARGET_FILE:kirimasim> ${constraint_form_options})
set_tests_properties(cli/constraint_forms PROPERTIES LABELS Cli TIMEOUT 600)

# IEEE 1800-2023 18.5.11: functions in constraints, with a model of the order.
if(KIRIMASIM_WITH_Z3)
    add_test(NAME cli/constraint_functions
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_constraint_function_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/constraint_functions PROPERTIES LABELS Cli TIMEOUT 600)
    add_test(NAME cli/random_arrays
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_random_array_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/random_arrays PROPERTIES LABELS Cli TIMEOUT 600)
    add_test(NAME cli/scope_random
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_scope_random_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/scope_random PROPERTIES LABELS Cli TIMEOUT 600)
    add_test(NAME cli/wide_random
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_wide_random_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/wide_random PROPERTIES LABELS Cli TIMEOUT 600)
    add_test(NAME cli/constraint_membership
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_constraint_membership_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/constraint_membership PROPERTIES LABELS Cli TIMEOUT 600)
    add_test(NAME cli/random_indexes
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_random_index_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/random_indexes PROPERTIES LABELS Cli TIMEOUT 600)
    add_test(NAME cli/random_sizes
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_random_size_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/random_sizes PROPERTIES LABELS Cli TIMEOUT 600)
endif()

# IEEE 1800-2023 11.6.1, 11.8.2: the width and the sign of what a constraint
# compares, computes and holds in a set.
if(KIRIMASIM_WITH_Z3)
    add_test(NAME cli/constraint_signs
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_constraint_sign_tests.py
            --kirimasim $<TARGET_FILE:kirimasim>)
    set_tests_properties(cli/constraint_signs PROPERTIES LABELS Cli TIMEOUT 300)
endif()

add_test(NAME cli/associative_pattern
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_struct_container_pattern_tests.py
        $<TARGET_FILE:kirimasim> associative_pattern)
set_tests_properties(cli/associative_pattern PROPERTIES LABELS Cli)

add_test(NAME cli/tagged_union_pattern
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_struct_container_pattern_tests.py
        $<TARGET_FILE:kirimasim> tagged_union_pattern)
set_tests_properties(cli/tagged_union_pattern PROPERTIES LABELS Cli)

add_test(NAME cli/concurrent_properties
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_concurrent_properties.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/concurrent_properties PROPERTIES LABELS Cli)

add_test(NAME cli/sva_local_diagnostics
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_sva_local_diagnostics.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/sva_local_diagnostics PROPERTIES LABELS Cli)

add_test(NAME cli/constraint_order
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_constraint_order_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/constraint_order PROPERTIES LABELS Cli TIMEOUT 150)

add_test(NAME cli/constraint_unsupported
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_constraint_unsupported_tests.py
        $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/constraint_unsupported PROPERTIES LABELS Cli)

# lib-create's products (CLI.md 1, LIB_EXPORT_SPEC.md): the C host takes the
# build's compilers and sanitizers, as the library holds code built with them.
string(TOUPPER "${CMAKE_BUILD_TYPE}" lib_create_build_type)
add_test(NAME cli/lib_create
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_lib_create_tests.py
        --kirimasim $<TARGET_FILE:kirimasim>
        --cc ${CMAKE_C_COMPILER} --cxx ${CMAKE_CXX_COMPILER}
        --include ${PROJECT_SOURCE_DIR}/src/kernel/include
        "--flags=${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${lib_create_build_type}}")
set_tests_properties(cli/lib_create PROPERTIES LABELS Cli TIMEOUT 600)

add_test(NAME cli/inspect
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_inspect_tests.py
            $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/inspect PROPERTIES LABELS Cli)

add_test(NAME cli/schematic
    COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/run_schematic_tests.py
            $<TARGET_FILE:kirimasim>)
set_tests_properties(cli/schematic PROPERTIES LABELS Cli)

# On Linux, ASan starts a new instrumented process for each design and tier.
# Keep the same designs, checks and per-process time limits.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_EXE_LINKER_FLAGS MATCHES "-fsanitize=address")
    set_tests_properties(cli/run_time_bins PROPERTIES TIMEOUT 1200)
    if(TEST cli/random_indexes)
        set_tests_properties(cli/random_indexes PROPERTIES TIMEOUT 1200)
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin" AND CMAKE_EXE_LINKER_FLAGS MATCHES "-fsanitize=address")
    set_tests_properties(cli/run_time_bins PROPERTIES TIMEOUT 600)
endif()
