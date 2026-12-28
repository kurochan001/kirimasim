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

## Tag kirimasim-93c005b9-3 (2026-12-19)

The base stays at `93c005b9`. Three patches for `let` (11.12) enter with P16 M2, and the pin moves to [`c8486122`](https://github.com/kurochan001/slang/commit/c8486122aee7f421e72ccea39709f7ed3bf9851d), tag [`kirimasim-93c005b9-3`](https://github.com/kurochan001/slang/tree/kirimasim-93c005b9-3).

- **Patch 52** ([#292](https://github.com/kurochan001/kirimasim/issues/292)): in `dbl(inc(y))` inside the body of a `let` with the formal `y`, the argument `y` passes through two instances. slang looked for the formal only one instance back, did not find it, and made the expression invalid without a diagnostic. Every step is now followed, also for sequences and properties.
- **Patch 53** ([#293](https://github.com/kurochan001/kirimasim/issues/293)): the body of a `let` in a non-static class method sees the properties of the class and `this`. slang stopped at the scope of the `let` and reported both. In a static method they stay errors (8.10).
- **Patch 54** ([#294](https://github.com/kurochan001/kirimasim/issues/294)): a typed formal argument of a `let` has the type `event` or one that 16.6 allows. slang accepted a chandle and a class handle. The check is the one of patch 36, so it makes slang accept less.

slang's unit tests pass with the three patches (3,171 cases, macOS arm64).

## Tag kirimasim-93c005b9-4 (2026-12-20)

The base stays at `93c005b9`. Two patches for bounded queues ([#305](https://github.com/kurochan001/kirimasim/issues/305)) enter, and the pin moves to [`79e5421f`](https://github.com/kurochan001/slang/commit/79e5421f633587424fb6ffbb8ed55e30e28613a0), tag [`kirimasim-93c005b9-4`](https://github.com/kurochan001/slang/tree/kirimasim-93c005b9-4).

- **Patch 55:** queue types that differ only in their bounds are equivalent (6.22.2), so slang made no conversion between them. In a constant expression or constant function, `b_t'(P)`, an argument, a returned value and an assignment then kept the elements beyond the bound of `b_t`. An unbounded variable could also take over the bound of its source, and lose elements added later. slang now makes a conversion where the bounds differ, also inside other arrays, and the conversion applies the bound of its own type.
- **Patch 56:** in `u_t'(b_t'(q))` slang gave the inner cast the type of the outer one and dropped the outer one, so the bound of `b_t` was lost. That is now done only when the two types match.

The syntax tree has one more conversion in an assignment between queues whose bounds differ. The front end looks through it, as the variable applies its own bound. The SIR of kirimasim's own tests stays the same, except that two temporary arrays of one test change places.

slang's unit tests pass with the two patches (3,172 cases, macOS arm64). Without them the tests `bounded_cast_constant` and `bounded_cast_twice` of the [matrix](../../tools/gen_bounded_cast_matrix.py) fail. On kirimasim-tests at `dd3aacc44` no result changes.

## Tag kirimasim-93c005b9-5 (2026-12-22)

The upstream base stays at `93c005b9`. [Patches 57 and 58](slang-patches.md) move the pin to [`56f69139`](https://github.com/kurochan001/slang/commit/56f69139b47d1f5de7c266ef33d608c260361f57). Both reports are held.

- In [#336](https://github.com/kurochan001/kirimasim/issues/336) a postfix update in a constant function stored more than one bit. The tests check the previous value and the width after the update for whole variables and selections.
- In [#337](https://github.com/kurochan001/kirimasim/issues/337) a sum passed to a typed sequence or property formal lost its carry. The tests check that the formal supplies the width and the surrounding comparison cannot change it.

## Tag kirimasim-93c005b9-6 (2026-12-24)

The upstream base stays at `93c005b9`. [Patches 59 and 60](slang-patches.md) move the pin to [`fb7324e7`](https://github.com/kurochan001/slang/commit/fb7324e76b723cfc815ef46615f2281f342e1fe6). Both reports are held.

- In [#352](https://github.com/kurochan001/kirimasim/issues/352) an `inout` port made of several signals took the wrong bits from a narrow connection and in an array of instances. The same patch gives the right bits to `input` and `output` ports, which the front end now runs ([proposal](multi-signal-ports-proposal.md)).
- In [#353](https://github.com/kurochan001/kirimasim/issues/353) a constant function that matched a packed tagged union against a pattern stopped with an internal error.
- slang's unit tests pass with the two patches (3,174 cases, macOS arm64). Two of them are new, and one existing test expects one more warning: the connection of a port made of several signals now gets the width warnings of an ordinary port.

## Tag kirimasim-93c005b9-7 (2026-12-24)

The upstream base stays at `93c005b9`. [Patches 61 and 62](slang-patches.md) move the pin to [`7be3e515`](https://github.com/kurochan001/slang/commit/7be3e51508ad7046dea054c790005a9d4c1e3021). Both reports are held. Patch 61 changes one expected result of slang's unit tests: "Clock resolution tests 15" has a property that its own comment calls illegal, and slang now reports it. With that change, slang's unit tests pass with the two patches (3,176 cases, macOS arm64); two of them are new.

## Tag kirimasim-93c005b9-8 (2026-12-24)

The upstream base stays at `93c005b9`. [Patches 63 to 65](slang-patches.md) move the pin to [`0de79fe0`](https://github.com/kurochan001/slang/commit/0de79fe02e46aab1e1197f26461aa53818959f76). The three reports are held. No expected result of slang's unit tests changes, and all 3,182 cases pass, 6 of them new.

## Tag kirimasim-93c005b9-9 (2026-12-25)

The upstream base stays at `93c005b9`. [Patches 66 to 69](slang-patches.md) move the pin to [`c20764af`](https://github.com/kurochan001/slang/commit/c20764af4ca84652769ee8de851a957e152c5de1). The four reports are held. No expected result of slang's unit tests changes, and all 3,185 cases pass, 3 of them new.

## Tag kirimasim-93c005b9-10 (2026-12-25)

The upstream base stays at `93c005b9`. [Patch 70](slang-patches.md) moves the pin to [`0e3e7680`](https://github.com/kurochan001/slang/commit/0e3e7680b35046d5200467d33feecca66182903c). Its report is held. No expected result of slang's unit tests changes, and all 3,186 cases pass, 1 of them new.

## Tag kirimasim-93c005b9-11 (2026-12-25)

The upstream base stays at `93c005b9`. [Patch 71](slang-patches.md) moves the pin to [`dd1a0924`](https://github.com/kurochan001/slang/commit/dd1a0924f3b595ed82b01cd6d26920b94a2396ce). Its report is held. No expected result of slang's unit tests changes, and all 3,187 cases pass, 1 of them new.

## Tag kirimasim-93c005b9-12 (2026-12-27)

The upstream base stays at `93c005b9`. [Patches 72 to 79](slang-patches.md) move the pin to [`fb260a86`](https://github.com/kurochan001/slang/commit/fb260a86c2ed4f496b68a028ddaedd6a0220b91a). The eight reports are held. Patch 76 adds a member to the syntax node of a port reference for the selects after the first; the other members stay, so code that reads the node builds as before. No expected result of slang's unit tests changes, and all 3,201 cases pass, 14 of them new.

## Tag kirimasim-93c005b9-13 (2026-12-27)

The upstream base stays at `93c005b9`. [Patches 80 to 83](slang-patches.md) move the pin to [`cf72559c`](https://github.com/kurochan001/slang/commit/cf72559cf224aee785ad1900a3d859a46a77d6f9). Patches 80 to 82 are on the methods that modules define for an interface (25.7), and patch 83 is on subnormal real literals (5.7.2). The four reports are held. No expected result of slang's unit tests changes, and all 3,205 cases pass, 4 of them new.

## Tag kirimasim-93c005b9-14 (2026-12-27)

The upstream base stays at `93c005b9`. [Patches 84 to 86](slang-patches.md) move the pin to [`03ba7172`](https://github.com/kurochan001/slang/commit/03ba71723e28c2addb445f2fe2e202a8455275a1). Patch 84 is on the targets of sequence match items (16.10), and patches 85 and 86 are on the size of objects in streams and casts (11.4.14.1, 11.4.14.4). The three reports are held. No expected result of slang's unit tests changes, and all 3,208 cases pass, 3 of them new.

## Tag kirimasim-93c005b9-15 (2026-12-28)

The upstream base stays at `93c005b9`. [Patches 87 and 88](slang-patches.md) move the pin to [`9ab65473`](https://github.com/kurochan001/slang/commit/9ab65473c609d8795d266ed3d085b7756dca42c5). Both are on the files that patterns name: patch 87 gives the files of a wildcard in the order of their names on every host, and patch 88 lets one library name a file more than once (33.3.1). The two reports are held. No expected result of slang's unit tests changes, and all 3,210 cases pass, 2 of them new.
