# slang pin update to ee345d42

[日本語](slang-ee345d42-update.ja.md) · 2026-12-15

The pin moves to unmodified upstream master `ee345d42` of 2026-12-14, 175 commits after `8970e0b1`, fetched from upstream's repository. The maintainer approved the update on 2026-12-15. The fork's one patch, `1340a98f` for kirimasim #185 (slang issue 2175), is dropped: upstream fixed the issue its own way in `3b19131c` and closed it on 2026-12-05, and the 29 checks of the `matching_specialization` matrix pass on upstream ([ledger](slang-patches.md)). The build needs no API change. [Upstream comparison](https://github.com/MikePopoloski/slang/compare/8970e0b1e3a9a142817e62079ea3c3b22ac3def0...ee345d4253afc7ffa4e3be0b84169d5af0c17780)

Later the same day the pin moved to the fork's [`08aff25c`](https://github.com/kurochan001/slang/commit/08aff25c63b943a87f2754f5893b203549c68019) (tag `kirimasim-ee345d42-1`): upstream `ee345d42` with one patch, which stops slang from reporting excess arguments of `$sscanf` and `$fscanf` (21.3.4.3; #244). The maintainer holds its upstream report, under the rules as amended on 2026-12-15 (CLAUDE.md, "Patches to slang"); the [ledger](slang-patches.md) marks it held. slang's own unit tests pass with the patch (3,105 test cases), and the 40 tests of the [`scan_excess_arguments`](../../tools/gen_scan_excess_arguments_matrix.py) matrix pass with it and fail without it.

On 2026-12-16 the pin moved on to the fork's [`f905ac4c`](https://github.com/kurochan001/slang/commit/f905ac4ccc9d8b910ebcecdd06c8f2c99d82bb01) (tag `kirimasim-ee345d42-2`): ten more patches after `08aff25c`, each a bug fix with its clause, its upstream report held like the first ([ledger](slang-patches.md), rows 2 to 11). slang's own unit tests pass with them (3,112 test cases). Run alone on the 23,214 files of the test repository, slang changes its result on nine, all from rejected to accepted, and all tests of these issues. Each patch has a matrix that passes with it and has cases that fail without it. kirimasim itself also joins the nets of an alias member written as a pattern, which slang dropped before (#206); nets of user-defined nettypes (#173) and covergroup inheritance (#95) do not run yet, so those matrices check elaboration.

| Issue | Clauses | Matrix | Tests |
| --- | --- | --- | ---: |
| #126 | 12.7.3 | [`foreach_no_loop_variable`](../../tools/gen_foreach_no_loop_variable_matrix.py) | 32 |
| #175 | 7.12 | [`array_method_index_argument`](../../tools/gen_array_method_index_argument_matrix.py) | 42 |
| #245 | 7.9.8 | [`assoc_traversal_argument_width`](../../tools/gen_assoc_traversal_argument_width_matrix.py) | 46 |
| #75 | 20.7 | [`array_query_dimension_range`](../../tools/gen_array_query_dimension_range_matrix.py) | 43 |
| #174 | 33.4.1 | [`config_use_named_parameters`](../../tools/gen_config_use_named_parameters_matrix.py) | 25 |
| #188 | 33.4.3 | [`config_reset_defparam`](../../tools/gen_config_reset_defparam_matrix.py) | 11 |
| #120 | 25.7 | [`modport_prototype_default`](../../tools/gen_modport_prototype_default_matrix.py) | 35 |
| #206 | 10.11, A.8.5 | [`alias_pattern`](../../tools/gen_alias_pattern_matrix.py) | 63 |
| #173 | 6.22.6, 28.8 | [`switch_nettype_alias`](../../tools/gen_switch_nettype_alias_matrix.py) | 34 |
| #95 | 19.4.1 | [`covergroup_cross_override`](../../tools/gen_covergroup_cross_override_matrix.py) | 30 |

On 2026-12-16 the pin moved again, to [`6bc32948`](https://github.com/kurochan001/slang/commit/6bc32948d8bbb479f559c4467ff33168ef499af2) (tag `kirimasim-ee345d42-3`): six more patches after `f905ac4c` ([ledger](slang-patches.md), rows 12 to 17), held like the others. Two make slang reject what the standard forbids (20.6.1, 8.15), one makes constant calls start static variables as simulation does (13.4.3), two size class handles in streams as the standard does (11.4.14), and one lets a compilation unit run on through the files that complete a declaration (3.12.1). slang's own unit tests pass with them (3,118 test cases). Run alone on the 23,214 files of the test repository, slang changes its result on four files more than with the previous pin: two stream tests are accepted, and two tests of code that 20.6.1 and 8.15 forbid are rejected, as they expect. Class handles in streams do not run in kirimasim yet, so those two matrices check elaboration.

| Issue | Clauses | Matrix | Tests |
| --- | --- | --- | ---: |
| #68 | 13.4.3 | [`constant_call_static_initializer`](../../tools/gen_constant_call_static_initializer_matrix.py) | 11 |
| #171 | 20.6.1 | [`typename_dynamic_element`](../../tools/gen_typename_dynamic_element_matrix.py) | 11 |
| #176, #121 | 8.15 | [`super_parameter_constant`](../../tools/gen_super_parameter_constant_matrix.py) | 12 |
| #222 | 11.4.14.1, 11.4.14.3 | [`stream_null_handle`](../../tools/gen_stream_null_handle_matrix.py) | 48 |
| #177 | 11.4.14.1 | [`stream_recursive_class`](../../tools/gen_stream_recursive_class_matrix.py) | 50 |
| #124 | 3.12.1 | [`unit_across_files`](../../tools/gen_unit_across_files_matrix.py) | 19 |

The same day the pin moved to [`6605778a`](https://github.com/kurochan001/slang/commit/6605778a246f5cb90b2b6001d47cf4180829c591) (tag `kirimasim-ee345d42-4`): twenty-one more patches after `6bc32948` ([ledger](slang-patches.md), rows 18 to 38), held like the others. Nineteen make slang report what the standard forbids, in the preprocessor (22.2, 22.4, 22.12), generate blocks (23.9), configurations (33.4, 33.4.3), interface ports and modports (25.3, 25.3.3, 25.7), string escapes (5.9.1), the type operator (6.23), structures (7.2.2), assertions (16.4, 16.8.1), clocking skews (14.3), module paths (30.4.4.3, 30.4.4.4) and `$width` (31.4.4). One streams unions held by other operands (11.4.14), and one makes calls through interface ports named from outside a module take the modport's prototype (25.7). slang's own unit tests pass with them (3,140 test cases). Run alone on the 23,214 files of the test repository, slang changes its result on 24 files more than with the previous pin: one stream test is accepted, and 23 tests of code that the standard forbids are rejected, as they expect. Unpacked unions do not run in kirimasim yet, so the union matrix checks elaboration, constant evaluation and errors.

| Issue | Clauses | Matrix | Tests |
| --- | --- | --- | ---: |
| #200 | 30.4.4.3, 30.4.4.4 | [`timing_path_duplicate`](../../tools/gen_timing_path_duplicate_matrix.py) | 18 |
| #200 | 31.4.4 | [`width_notifier_threshold`](../../tools/gen_width_notifier_threshold_matrix.py) | 10 |
| #82 | 5.9.1 | [`numeric_escape_logic_digit`](../../tools/gen_numeric_escape_logic_digit_matrix.py) | 17 |
| #80 | 25.3.3 | [`generic_interface_port_connection`](../../tools/gen_generic_interface_port_connection_matrix.py) | 48 |
| #80 | 25.3 | [`interface_port_hierarchical_actual`](../../tools/gen_interface_port_hierarchical_actual_matrix.py) | 45 |
| #79 | 22.4 | [`include_absolute_path`](../../tools/gen_include_absolute_path_matrix.py) | 28 |
| #79 | 22.4 | [`include_trailing_text`](../../tools/gen_include_trailing_text_matrix.py) | 45 |
| #79 | 22.12 | [`line_directive_trailing_text`](../../tools/gen_line_directive_trailing_text_matrix.py) | 38 |
| #79 | 22.2 | [`directive_split_line`](../../tools/gen_directive_split_line_matrix.py) | 61 |
| #79 | 23.9 | [`generate_unselected_duplicate`](../../tools/gen_generate_unselected_duplicate_matrix.py) | 45 |
| #79 | 33.4.3 | [`config_parameter_hierarchical`](../../tools/gen_config_parameter_hierarchical_matrix.py) | 28 |
| #80 | 25.7 | [`modport_call_arguments`](../../tools/gen_modport_call_arguments_matrix.py) | 128 |
| #79 | 33.4 | [`config_cell_package`](../../tools/gen_config_cell_package_matrix.py) | 20 |
| #83 | 11.4.14.1, 11.4.14.3 | [`stream_union_member`](../../tools/gen_stream_union_member_matrix.py) | 102 |
| #80, #120 | 25.5, 25.7 | [`modport_prototype_default`](../../tools/gen_modport_prototype_default_matrix.py) | 60 |
| #82 | 6.23, 8.19 | [`type_operator_dynamic_element`](../../tools/gen_type_operator_dynamic_element_matrix.py) | 23 |
| #82 | 7.2.2 | [`struct_union_member_initializer`](../../tools/gen_struct_union_member_initializer_matrix.py) | 12 |
| #82 | 16.4 | [`ref_actual_deferred_dynamic`](../../tools/gen_ref_actual_deferred_dynamic_matrix.py) | 15 |
| #195 | 16.8.1, 16.8.2, 16.12.18 | [`assertion_formal_type`](../../tools/gen_assertion_formal_type_matrix.py) | 14 |
| #195 | 16.8.1 | [`assertion_event_formal`](../../tools/gen_assertion_event_formal_matrix.py) | 13 |
| #195 | 14.3 | [`skew_real_constant`](../../tools/gen_skew_real_constant_matrix.py) | 12 |

The same day the pin moved to [`6f9a1e9b`](https://github.com/kurochan001/slang/commit/6f9a1e9bd3bdf7cbbd36d4f6a3d0a8cff0f4bac1) (tag `kirimasim-ee345d42-5`): ten more patches after `6605778a` ([ledger](slang-patches.md), rows 39 to 48), nine of them held like the others. Seven make slang report what the standard forbids: sequences that never match where a match is needed (16.12.22), cycles of named sequences through actual arguments (16.8), procedural continuous assignments to the targets of output clockvars (14.16.2), timing check conditions on several signals (31.7), a design without a top-level module (23.3.1), constant calls of functions that call constant functions in their own constant expressions (13.4.3), and force and release of variables with mixed assignments (10.6.2). Two make slang accept what the standard allows: specparams of a specify block in the conditions of timing checks (6.20.5), and uwire nets on inout ports, with the single-driver rule checked across the merged nets (6.6.2, 23.3.3.6). One more is kept after upstream closed slang issue 1976 on the same mechanism without a change: a `shortreal` expression whose value goes to a `real` keeps single precision, in constants as at run time (11.8.1, 11.8.2; VALUE_SEMANTICS.md 1.5, amended the same day). Upstream reads `real` and `shortreal` as sizes that a context propagates; the ledger gives both readings. With it, front no longer recomputes the type of `shortreal` conditionals (the workaround of f66bbe09 is removed). slang's own unit tests pass with them (3,151 test cases). Run alone on the 23,214 files of the test repository, slang changes its result on 17 files against the previous pin: the 7 uwire tests of #71 are accepted, and 10 tests of code that 10.6.2, 13.4.3, 14.16.2, 16.8, 16.12.22, 23.3.1 and 31.7 forbid are rejected, as they expect.

| Issue | Clauses | Matrix | Tests |
| --- | --- | --- | ---: |
| #195 | 16.12.22 | [`sequence_nondegenerate`](../../tools/gen_sequence_nondegenerate_matrix.py) | 96 |
| #195 | 16.8 | [`sequence_cycle_actual`](../../tools/gen_sequence_cycle_actual_matrix.py) | 62 |
| #200 | 31.7 | [`timing_condition_signals`](../../tools/gen_timing_condition_signals_matrix.py) | 48 |
| #195 | 14.16.2 | [`clockvar_target_proc_assign`](../../tools/gen_clockvar_target_proc_assign_matrix.py) | 84 |
| — | 6.20.5, 31.7 | [`specparam_specify_ref`](../../tools/gen_specparam_specify_ref_matrix.py) | 28 |
| #71 | 6.6.2, 23.3.3.6 | [`uwire_bidirectional`](../../tools/gen_uwire_bidirectional_matrix.py) | 92 |
| #79 | 23.3.1 | [`top_level_absent`](../../tools/gen_top_level_absent_matrix.py) | 16 |
| #82 | 13.4.3 | [`constant_function_nested_call`](../../tools/gen_constant_function_nested_call_matrix.py) | 27 |
| #82 | 10.6.2 | [`force_mixed_assign`](../../tools/gen_force_mixed_assign_matrix.py) | 20 |
| #125 | 11.8.1, 11.8.2, 11.4.11 | [`floating_context_propagation`](../../tools/gen_floating_context_propagation_matrix.py) | 60 |

The same day the pin moved to [`6a300f10`](https://github.com/kurochan001/slang/commit/6a300f10f981d2e9bc5d59948c98743c1fe8cd06) (tag `kirimasim-ee345d42-6`): one more patch after `6f9a1e9b` ([ledger](slang-patches.md), row 49). Its report went upstream the same day as slang issue 2233, and the patch stays until upstream answers. A member select on an expression of virtual interface type that is not a name, such as `get_vif().x`, `c.get().f()`, `get_cfg().vif.x` or `(h).x`, now reaches the component of the instance that the value holds, as through a variable (13.4.1, 25.9, 25.9.1, 25.9.2); slang reported invalid member access. A member the modport does not list, a write to an input of the modport, a clocking block used as a value and a use outside procedural code stay errors. kirimasim's front already lowered such a select, so it needs no change. slang's own unit tests pass with it (3,152 test cases). Run alone on the 23,214 files of the test repository, slang changes its result on one file against `6f9a1e9b`, `ch13/test_function_return_type_handle_categories`, which it now accepts as the test expects.

| Issue | Clauses | Matrix | Tests |
| --- | --- | --- | ---: |
| #131 | 13.4.1, 25.9, 25.9.1, 25.9.2 | [`interface_expression_select`](../../tools/gen_interface_expression_select_matrix.py) | 103 |

## What it fixes

Four open issues are fixed by the pin alone. Each has a new matrix of its mechanism, which passes on the new pin and in part fails on the old one:

| Issue | Clauses | Matrix | Tests | Failed on the old pin |
| --- | --- | --- | ---: | ---: |
| #123, an enumeration as a DPI result | 35.5.5, 35.5.6, H.7.3 | [`dpi_enum_result`](../../tools/gen_dpi_enum_result_matrix.py) | 22 | 18 |
| #132, implicit instances of nested programs and modules with parameter ports | 23.4, 24.3, 6.20.1 | [`nested_implicit_instance`](../../tools/gen_nested_implicit_instance_matrix.py) | 28 | 16 |
| #172, references from a module to a program's items | 24.3, 24.5 | [`program_reference`](../../tools/gen_program_reference_matrix.py) | 30 | 26 |
| #240, constant `$typename` of one anonymous declaration | 6.22.1, 20.6.1 | [`typename_anonymous_constant`](../../tools/gen_typename_anonymous_constant_matrix.py) | 16 | 12 |

Of the named tests in the descriptions of the 37 open issues that name slang or triage, 159 are in the test repository (28 issues). 146 keep their parse status. Four positive tests are now accepted: three pass the judge (#123, #132) and one stops in unsupported execution (#77). Nine negative tests are now rejected at parse (#79, #82, #195). [Per-case results](../measurements/2026-12-15/slang-ee345d42-issues.json)

## What changes for kirimasim

slang reports more forms that the standard forbids. kirimasim does not loosen them (CLAUDE.md, "Reject illegal input by default"); the tests that met them now expect slang's diagnostic. One new error rejects legal input instead, and CLI.md 2.1 turns it off (module paths below):

- **Writes through tasks** (upstream `54666003`; 9.2.2.2, 9.2.2.4): another process's write through a task to a variable of `always_comb`, `always_latch` or `always_ff` is an error. SCHEDULER_SPEC 6.4 and SIR_SPEC 3.4 are amended to say so; what the procedure itself writes through its tasks stays outside the restriction.
- **Virtual methods in event and wait expressions** (9.4.2 allows methods that are not virtual): an error. A method that is not virtual may still call one, and the waits that look into it (#165) keep their tests.
- **Module paths:** a terminal select that is not constant (30.4.2) and an interface variable as a terminal are errors. kirimasim's own check of a select stays behind slang's; its mutant, which no test can reach now, is dropped. slang also makes an edge-sensitive path with no data source an error (`edge-path-no-data-source`), but in 1800-2023 Syntax 30-4 (A.7.2) gives each edge-sensitive path a form without one, and 30.4.3 calls the data source optional. CLI.md 2.1 turns that error off (amended 2026-12-15, approved), and the module path matrices keep those paths. A report to slang is drafted and not sent.
- **Covergroups:** a `ref` bin count, transitions of unbounded length in ignored, illegal and array bins, transitions of length zero, and `binsof` of a coverpoint that the cross does not cross.
- **Others:** a terminal of an array of switches that is neither one bit nor one bit for each instance (28.3.6), `$sscanf` formats with too few arguments or an unknown specifier, and the text of the port-coercion warning.
- **New default errors:** slang's default baseline adds 24 names, each a form that slang's documentation describes as one the standard forbids: `blocking-in-always-ff`, `lhs-pattern-width`, `lhs-pattern-rhs-width`, `type-ref-var`, `qualifier-not-first`, `empty-class-params`, `const-no-initializer`, `generic-class-scope`, `nonstandard-pattern-context`, `randomize-override-visibility`, `bind-type-not-found`, `format-type`, `format-unspecified-type`, `format-no-arg`, `nonrand-struct-member`, `nonstandard-config-select`, `nonstandard-null-edge`, `nonstandard-stream-size-cast`, `ifnone-edge-sensitive`, `edge-path-no-data-source`, `timescale-repeat-adds`, `udp-row-conflict`, `udp-init-val-form` and `virtual-iface-hier-ref`. `-Wno-error=<name>` turns one into a warning. kirimasim turns `edge-path-no-data-source` off (module paths above).
- **Coverage bin values:** slang now warns for the bin values of 19.5.7 b) (`coverage-bin-value`). kirimasim already warns for them with what each value does (UNSPECIFIED_BEHAVIOR L12), and slang's text says that a value the type does not hold becomes another value, so CLI.md 2.1 turns slang's group off by default; `-Wcoverage-bin-value` turns it on.
- **Compatibility profiles:** `vcs` and `all` also accept an assignment between unpacked arrays whose elements differ only in being two-state or four-state, converted element by element, and a space between the grave accent and the name of a directive. Each has a case in `cli/compatibility_modes`. [Profile inventory](../measurements/2026-12-15/compatibility-ee345d42-profiles.json)

## Checks on macOS arm64

- With kirimasim `0ded42c6` and this update, the full dev run passed 21,503 of 21,503, with 111 new tests. Before the expectations followed slang, 91 of the 21,392 tests failed on the new pin; each group is listed above. The module path correction was checked with the 503 CLI and tool tests.
- Of the 23,132 tests of the test repository (`edd2ecc5`), 19,719 pass with the release build on the new pin and 19,684 on the old one: 40 pass that did not (16 that failed, 24 that were skipped as unsupported), and 7 no longer passed. Two were the edge-sensitive paths without a data source; with slang's error turned off they pass again, and no other of the 181 tests of chapters 30, 31, 32 and 37 that name an edge changes its result (dev build), which makes 19,721. Two were a regression of kirimasim: slang rejects excess arguments of `$sscanf` and `$fscanf` with `format-too-many-args`, where 21.3.4.3 says that they are ignored ([#244](https://github.com/kurochan001/kirimasim/issues/244)); with the fork's patch both pass again, which makes 19,723. The other three are the tests' own: one expects the error of a modport prototype at the prototype or the call, where slang reports it at the function's argument ([kirimasim-tests#139](https://github.com/kurochan001/kirimasim-tests/issues/139)), and two expect words that slang's new message for a net written in a procedure does not use ([kirimasim-tests#140](https://github.com/kurochan001/kirimasim-tests/issues/140)).
- Slang moved mimalloc to v3.7.2; fmt, toml++ and boost_regex are unchanged. The license files of slang, fmt, mimalloc and toml++ are byte-identical to their previous pins. [License checks](../measurements/2026-12-15/slang-ee345d42-licenses.json)
