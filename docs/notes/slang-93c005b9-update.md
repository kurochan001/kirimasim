# slang pin update to 93c005b9

[日本語](slang-93c005b9-update.ja.md) · 2026-12-18

The [15 upstream commits](https://github.com/MikePopoloski/slang/compare/ee345d42...93c005b9) since the [previous base](slang-ee345d42-update.md) bring the pin to master of 2026-12-17. The fork tag [`kirimasim-93c005b9-1`](https://github.com/kurochan001/slang/tree/kirimasim-93c005b9-1) points to [`e621df33`](https://github.com/kurochan001/slang/commit/e621df3315a6c557a06143b27f3cbbe460ac1e15). The MIT license and third-party dependencies are unchanged.

## Which patches remain

The [ledger](slang-patches.md) lists all 49 commits. The maintainer holds 46 reports and keeps 4 and 48 after upstream closed the issues without changes. No patch was dropped in full.

Upstream [e078fb6d](https://github.com/MikePopoloski/slang/commit/e078fb6db3c553ca301bc384562144911fa6f16c) resolves [slang #2233](https://github.com/MikePopoloski/slang/issues/2233) for selections such as `get().value` and supports interface arrays. In the [matrix for kirimasim #131](../../tools/gen_interface_expression_select_matrix.py), 33 of 103 tests passed with patches 1–48 alone. In the remaining 70, the intermediate clocking block in a path such as `get().cb.sig` was rejected as an expression.

Patch 49 now handles that intermediate scope through the original handle. All 103 tests pass with unchanged expectations. The slang unit tests also cover incomplete array indexing, hidden modport members and the rejection of a bare clocking block as a value.

## Repeated compatibility options

Upstream [fb9cebc5](https://github.com/MikePopoloski/slang/commit/fb9cebc5af9f926da4447201b7be1a7722dc7be2) keeps the first enum value in a command file. For `--compat`, kirimasim receives each occurrence in order and keeps the last one as required by [CLI 2.1](../spec/CLI.md). Slang still reads the command files and applies the selected profile.

## Diagnostic defaults

The [profile inventory](../measurements/2026-12-18/compatibility-93c005b9-profiles.json) reflects the fork. The following severities were checked with `kirimasim parse`.

| Option | `default` | `vcs` | `all` |
| --- | --- | --- | --- |
| `-Wiface-method-default-not-const` | Error | Error | Warning |
| `-Wnonstandard-empty-assoc-pattern` | Error | Warning | Warning |

## Tag kirimasim-93c005b9-2 (2026-12-19)

The base stays at `93c005b9`. Two patches of slang's own rules enter, and the pin moves to [`5b6a6baf`](https://github.com/kurochan001/slang/commit/5b6a6bafb4a6b158957ffd7728835980ce68100e), tag [`kirimasim-93c005b9-2`](https://github.com/kurochan001/slang/tree/kirimasim-93c005b9-2).

- **Patch 50** ([#286](https://github.com/kurochan001/kirimasim/issues/286)): 10.6.1 and 10.6.2 let `assign`, `deassign`, `force` and `release` name a singular variable and bar bit-selects and part-selects of variables. slang reported every select. An element of a fixed-size unpacked array and a member of an unpacked structure are variables of their own (6.5), so they are accepted now. Bits of an element or a member, elements of dynamic arrays, queues and associative arrays, and class properties stay errors. Patch 47 rejects `force` of a variable with both continuous and procedural assignments; for an element or a member it counts only the assignments that reach it.
- **Patch 51** ([#287](https://github.com/kurochan001/kirimasim/issues/287)): the last paragraph of 11.4.6 makes `==?` and `!=?` equivalent to `==` and `!=` on class handles, interface class handles, chandles and `null`. Table 11-1, which gives these operators integral operands only, is the general rule. Events, covergroups, virtual interfaces, strings, reals and unpacked arrays stay errors.

slang's tests pass with both patches: 20 of 20 in `ctest`, with 3,168 unit test cases (macOS arm64). Without the patches, the 74 legal tests of the [`force_element`](../../tools/gen_force_element_matrix.py) matrix and the 43 legal tests of the [`wildcard_handle`](../../tools/gen_wildcard_handle_matrix.py) matrix fail; the 44 illegal ones pass either way.

On kirimasim-tests at `c4e6f66d7` (22,862 counted tests, macOS arm64) 0.7.0 passes 19,698 and the new pin 19,700. Two tests changed, both from fail to pass: `ch11/test_equality_class_interface_chandle_handles` (#287) and `ch38/test_vpi_force_release_fixed_memory_word_keeps_other_words_independent` (#286).
