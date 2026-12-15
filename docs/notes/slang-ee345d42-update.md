# slang pin update to ee345d42

[日本語](slang-ee345d42-update.ja.md) · 2026-12-15

The pin moves to unmodified upstream master `ee345d42` of 2026-12-14, 175 commits after `8970e0b1`, fetched from upstream's repository. The maintainer approved the update on 2026-12-15. The fork's one patch, `1340a98f` for kirimasim #185 (slang issue 2175), is dropped: upstream fixed the issue its own way in `3b19131c` and closed it on 2026-12-05, and the 29 checks of the `matching_specialization` matrix pass on upstream ([ledger](slang-patches.md)). The build needs no API change. [Upstream comparison](https://github.com/MikePopoloski/slang/compare/8970e0b1e3a9a142817e62079ea3c3b22ac3def0...ee345d4253afc7ffa4e3be0b84169d5af0c17780)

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
- Of the 23,132 tests of the test repository (`edd2ecc5`), 19,719 pass with the release build on the new pin and 19,684 on the old one: 40 pass that did not (16 that failed, 24 that were skipped as unsupported), and 7 no longer passed. Two were the edge-sensitive paths without a data source; with slang's error turned off they pass again, and no other of the 181 tests of chapters 30, 31, 32 and 37 that name an edge changes its result (dev build), which makes 19,721. Two are a regression of kirimasim: slang now rejects excess arguments of `$sscanf` and `$fscanf` with `format-too-many-args`, where 21.3.4.3 says that they are ignored ([#244](https://github.com/kurochan001/kirimasim/issues/244)). The other three are the tests' own: one expects the error of a modport prototype at the prototype or the call, where slang reports it at the function's argument ([kirimasim-tests#139](https://github.com/kurochan001/kirimasim-tests/issues/139)), and two expect words that slang's new message for a net written in a procedure does not use ([kirimasim-tests#140](https://github.com/kurochan001/kirimasim-tests/issues/140)).
- Slang moved mimalloc to v3.7.2; fmt, toml++ and boost_regex are unchanged. The license files of slang, fmt, mimalloc and toml++ are byte-identical to their previous pins. [License checks](../measurements/2026-12-15/slang-ee345d42-licenses.json)
