# P16 survey: assertions on several clocks and the rest of the language (M0)

[日本語](p16-survey.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-14. Base `84430350`. Status: **approved on 2026-12-14**, with the plan. This is the M0 record of the [P16 plan](p16-assertions-language-plan.md). It was written at the maintainer's request: item A3 of the [handoff of 2026-12-14](claude-code-handoff-2026-12-14.md), step 1. It changes no code, specification or test. Clauses are those of IEEE 1800-2023. Every number below comes from a run or a count made for this record. Anything not checked is marked "not confirmed".

## 1. How it was measured

- **Binary:** kirimasim 0.6.1 at commit `84430350`, a release build with AppleClang 21.0.0, macOS on arm64. No Linux build was run.
- **Tiers:** each probe ran with `--tier=vm`. Each probe that ran to its end also ran with `--tier=native` and a cache directory, and with `--dump-sir=1` followed by `--load-sir=<file>`. The three standard outputs were compared.
- **Probes:**
  - 87 small designs were written for this record, one for each form or variant. Section 2 lists them.
  - They are not committed: each line of section 2 says enough to write the probe again.
  - The expected results come from the clauses cited, read by hand.
- **The corpora:**

| Corpus | Commit | Licence | Used for |
| --- | --- | --- | --- |
| [kirimasim-tests](https://github.com/kurochan001/kirimasim-tests) | `edd2ecc5` (2026-12-13). The nightly results on its `results` branch were made at kirimasim `29098508`, on suite `d7299b08`, an ancestor 5 commits back | Apache-2.0 | Section 3.1 |
| [sv-tests](https://github.com/chipsalliance/sv-tests) | `15490e95`, the pin of `tools/svtests.py` | ISC | Section 3.2 |
| [CVA6](https://github.com/openhwgroup/cva6) | `0087380f` (2026-12-13) | Solderpad 0.51, with files under Apache-2.0 and BSD. Only the 477 HDL files that carry a licence marker were counted; 24 without one were left out | Section 4 |
| [lsi-verification-handbook](https://github.com/kurochan001/lsi-verification-handbook) | `7293e382` (2026-12-07) | Apache-2.0 | Section 4 |
| uvm-core | tag `2020.3.1` (`78c06547`) | Apache-2.0 | Section 4, and to run the handbook's UVM example |
| `apb_avip`, `spi_avip`, `i3c_avip` (the P7 workloads) | `b9e0f885`, `04d4c3ad`, `1b0637b2` | MIT | Section 4 |

- **The counter of forms:**
  - A script written for this record and not committed. It is heuristic. Its rules:
    - It removes comments and the contents of strings, then splits the text into tokens.
    - It finds the declarations of properties and sequences, the concurrent assertion statements and `expect`. A `property` or `sequence` keyword after `,` or `(` is a formal's type and is not counted.
    - A span uses several clocks when it holds more than one distinct `@(...)` event, after the clock arguments of the sampled-value functions are removed.
    - It sorts the clock of each span, of each `default clocking` and of each clocking block: posedge, negedge, edge, a select, `iff`, compound, a clocking block, `$global_clock`, or a value change.
    - `always` starts a procedure only after the end of an item (`;`, `end`, `endtask`, a closing `)` and the like). Elsewhere it is the property operator.
    - A procedural concurrent assertion is an assertion statement inside the statement that follows `always`, `always_ff`, `always_comb`, `always_latch`, `initial` or `final`.
    - A recursive property is a cycle among the declarations of properties.
  - The other forms are found by their keywords:
    - `let`, `checker`, `randsequence`, `shuffle`, `wait_order`, `expect`;
    - `$inferred_clock` and `$inferred_disable`, `global clocking`, `$global_clock` and the global clocking functions;
    - `accept_on` and `reject_on`, `local output` and `local inout`, `.triggered` and `.matched`;
    - `$past` with a third argument that is not empty;
    - `@` before the name of a sequence, and edge skews and `#1step` output skews in clocking blocks;
    - events used as values. This one is heuristic too: an event on one side of `=`, `==`, `!=` or `null`.
  - The counts are therefore approximate. Where it found a form in real code, the files were read to check it.

## 2. Results of the probes

### 2.1 Wrong results

**No probe of a P16 form ran and gave a wrong result.** Each probe that ran agreed with the clauses cited, with the same output in the VM, in native execution and from saved SIR.

Three wrong results were found in forms that already run. Each has an open issue. They are not P16 forms, but M1 of the plan works on the same code as the first:

1. **[#166](https://github.com/kurochan001/kirimasim/issues/166), 14.15:**
   - The case: a wait on an edge of a slice of a clocking input, with an index that changes while the wait is pending (`@(negedge cb.d[k])`).
   - The rule: the index is evaluated once, when the wait starts.
   - What kirimasim does: it follows the new index, so the wait never wakes.
   - Probe w16: the wait starts at 10 with `k == 1`, `k` becomes 0 at 15, and `d[1]` falls at 25. 14.15 asks for a wake at 30; kirimasim does not wake, on all three tiers.
   - The same wait on an ordinary vector (probe w17) behaves correctly.
   - kirimasim-tests `ch14/test_clocking_synchronous_events` fails the same way.
2. **[#190](https://github.com/kurochan001/kirimasim/issues/190):** matches of a sequence that end on the same tick are merged into one. kirimasim-tests `ch16/test_sequence_and_or_intersect` and `ch16/test_sequence_first_match` show it.
3. **[#191](https://github.com/kurochan001/kirimasim/issues/191):** a local variable passed to a sequence instance whose `triggered` is read does not flow out. Two `ch16/test_triggered_local_*` tests show it.

<a id="slang-acceptance"></a>

### 2.2 Differences in what the pinned slang accepts

These are results of the front end. They are not results of kirimasim's execution.

- kirimasim-tests `ch16/test_illegal_sequence_event_formal_as_boolean`:
  - slang accepts a sequence that is never instantiated and uses a formal of type `event` as a Boolean.
  - 16.8.1 b) makes that illegal.
- kirimasim-tests `ch17/test_checker_covergroup_sample`:
  - slang rejects the sampling of a covergroup in a checker procedure ("checker procedures cannot reference covergroups").
  - 17.5 allows subroutine calls there. Which reading is right is not confirmed.
- kirimasim-tests `ch17/test_checker_named_empty_binding_takes_precedence_over_wildcard`:
  - slang rejects an empty named connection `.gate()` of a checker port.
  - Not confirmed.
- Probe c10, which the handoff note also reports:
  - slang rejects a synchronous drive with `##1` to a member select of a clockvar (`cb.s.f <= ##1 v`): "intra-assignment cycle delays can only be used with clocking signals".
  - The grammar of 14.16 gives a clockvar expression a `select`, and a `select` may hold member selects (A.8.4), so the rejection looks too strict. Not confirmed.
- These rejections agree with the standard:
  - probe a03, an `and` of two singly clocked properties with no leading clock (16.16);
  - a22, a `ref` sequence port, which the grammar does not have;
  - w02, `triggered` across clocks (16.13.6);
  - a25, a global clocking function with no global clocking declaration (16.9.4);
  - w13, `$past` with no clock to infer (16.9.3).

### 2.3 The forms, one by one

"Runs" means that the probe ran on the three tiers with the expected output. The diagnostics are those of kirimasim after `unsupported:`, at the source position of the form.

| Form (clause) | Probe | slang | kirimasim |
| --- | --- | --- | --- |
| Multiply clocked sequence (16.13.1) | a01 | accepts | "a multiply clocked property" |
| Multiply clocked property with `\|=>` across clocks (16.13.2) | a02 | accepts | same |
| `and` of two singly clocked properties under an outer clock (16.13.3, 16.16) | a03b | accepts | same |
| `cover sequence` of a multiply clocked sequence | w07 | accepts | same |
| `matched` of a sequence on another clock (16.13.5) | w15 | accepts | same |
| Property clock `negedge`, `edge`, `iff`, `or`, a value change, a clocking block `@(cb)` (16.16, 14.13) | a04 to a09 | accepts | "this concurrent property clock" |
| `default clocking` on `negedge` as the property clock (14.12) | w06 | accepts | same |
| Property clock on a bit select or a struct member | w05 | accepts | "a concurrent property clock without a static one-bit slot" |
| The same clock written twice is one clock (16.16) | w14 | accepts | runs |
| Property clock on a four-state signal from x (9.4.2) | w12 | accepts | runs (edges 0→x and x→1 tick) |
| `$rose` and `$past` with an explicit clock other than the procedure's (16.9.3) | w01, w01b, w10 | accepts | runs |
| `$past` with a gating expression (16.9.3) | a19 | accepts | "$past with a gating expression" |
| `$past` in `always @(posedge clk iff en)` (16.14.6, 16.9.3) | w03 | accepts | "sample history without a single unguarded posedge or negedge" |
| `$past` in `always_ff @(posedge clk or negedge rst_n)` with `rst_n` read in the body, which 16.14.6 c) clocks on `posedge clk` | w04 | accepts | same |
| `$past` after a second event control, with `default clocking` | w11 | accepts | same |
| `expect` (16.17) | a10 | accepts | "concurrent assertion" |
| Concurrent assertion in `always`, plain and under `if` (16.14.6) | a11, a12 | accepts | same |
| `$inferred_clock` as a default argument (16.14.7) | a13 | accepts | "this concurrent property clock" |
| Sequence as an event control (9.4.2.4) | a23 | accepts | "event control on an expression of this type" |
| `wait(s.triggered)` in a procedure (16.13.6) | w09 | accepts | "system function triggered" |
| `global clocking`, `$global_clock` in a property and in `always @($global_clock)` (14.14) | a14, a24 | accepts | "global clocking block" |
| Global clocking functions (16.9.4) | a15 | accepts | same |
| Asynchronous `accept_on`, `reject_on` (16.12.14) | a16, a17 | accepts | "asynchronous accept_on or reject_on" |
| Recursive property (16.12.17) | a18 | accepts | "a recursive property" |
| `local output` and `local inout` formal (16.8.2) | a20, a21 | accepts | "an output or inout local variable argument" |
| Edge skew on an input and on an output (14.4) | c01, c02 | accepts | "edge clocking skew" |
| `#1step` output skew (14.4) | c03 | accepts | "#1step output skew" |
| Clocking event with `iff`, directly and through a virtual interface (14.3) | c04, c11 | accepts | "guarded clocking event" |
| Clocking event `negedge` (14.3) | c05 | accepts | runs |
| Clocking event with `or` (14.3) | c06 | accepts | "compound clocking event" |
| Clockvar of type `real`, and of a queue (14.3) | c07, c08 | accepts | "nonintegral clocking input" |
| Modport expressions, including a concatenation, through a port (25.5.4) | c09, c09b | accepts | runs |
| Modport expression through a virtual interface (25.5.4, 25.9) | w08 | accepts | "virtual interface member of this type" |
| Checker instance in a module, with checker variables (17) | l01, l02 | accepts | "checker instance" |
| Checker instance in a procedure (17.3) | l22 | accepts | "checker instance in a procedure" |
| Checker declared and never instantiated | l15 | accepts | runs |
| `let` in a module, a generate block, an interface, or used in an assertion in a module (11.12) | l03, l03d, l03e, l04 | accepts | "let declaration" |
| `let` in a package (with default arguments), a procedural block, the compilation unit (11.12) | l03b, l16, l03c, l03f | accepts | runs |
| `randsequence`, acyclic, with and without weights (18.17, 18.17.1) | l05, l17 | accepts | runs (40,000 draws with weights 3:1 gave about 30,000 and 10,000 for five seeds) |
| `randsequence` arguments, return values, recursion (18.17.7) | l06, l13 | accepts | "randsequence production arguments" and "... or return values" |
| `randsequence` `if`, `case`, `repeat` items (18.17.2 to 18.17.4) | l14, l18, l19 | accepts | "a randsequence production control item" |
| `rand join` (18.17.5) | l07 | accepts | "randsequence rand join" |
| `break` in a code block (18.17.6) | l20 | accepts | "a transfer out of a randsequence code block" |
| `shuffle` (7.12.2) | l08 | accepts | "system task shuffle" (the sv-tests test: "dynamic container method 'shuffle'") |
| `wait_order` (15.5.4) | l09 | accepts | "wait_order statement" |
| Merging module events by assignment, comparing, assigning `null` (15.5.5) | l10, l11, l12 | accepts | "event used as a value" |
| A module event passed to a class constructor; a module event assigned from an automatic local event | l21, l25 | accepts | same |
| A class member event assigned from a fresh local event, or from a module event (15.5.5.1, the pattern of `uvm_event::reset`) | l23, l24, u01 | accepts | runs; a process already waiting on the old event does not wake, as 15.5.5.1 asks |

<a id="differences"></a>

### 2.4 Differences from the handoff note and from the documents

The note was written at `5ddda733`. Between it and `84430350` there are four commits: two add the note, and two change `tools/mutants.py` and its test. No document that the note cites has changed. The differences below are therefore differences between the note and the code. They are not caused by the new commits.

1. **`randsequence` has a first subset that runs.** SYSTEM_TASKS 13.3 has defined it since P2: acyclic productions with no arguments, and positive constant weights.
   - [P1_SUPPORT](../P1_SUPPORT.md) still says that `randsequence` is not implemented.
   - 3 of the 12 positive `randsequence` simulation tests of sv-tests pass, and 4 of the 24 of kirimasim-tests.
2. **`let` depends on the container.** It runs in a package, in the compilation unit and in a procedural block. It is diagnosed in a module, an interface and a generate block. This goes against the rule of CLAUDE.md that the container does not change meaning.
3. **Events used as values depend on the container too.**
   - Assignments to an event that is a class member run with the meaning of 15.5.5.1.
   - Merging, comparing and `null` on module events, and passing a module event to a constructor, are diagnosed.
4. **The property clock is narrower than the clocking event.**
   - The note puts "the wider clocking events" with several clocks.
   - A clocking block already runs on `negedge` and on a value change. A clocking block is diagnosed only for `iff`, `or` and `edge`, and for edge skews and `#1step` output skews.
   - The clock of a concurrent property, by contrast, must be `posedge` of a static one-bit slot. `negedge`, `edge`, `iff`, `or`, a value change, `@(cb)`, `default clocking` on `negedge`, and selects are all diagnosed.
5. **Sample histories in procedures are diagnosed beyond the gating expression.** `$past` and the other sampled-value functions in a procedure whose event control has `iff`, or a second event (w03, w04, w11), are diagnosed. The note does not list this. The `always_ff @(posedge clk or negedge rst_n)` of w04 is the usual shape of RTL with an asynchronous reset.
6. **Forms the note does not name:**
   - a sequence as an event control (9.4.2.4);
   - `triggered` read in a procedure;
   - a checker instance in a procedure;
   - a modport expression through a virtual interface;
   - a sequence, property or `let` declared inside a clocking block (14.3);
   - 20 kirimasim-tests tests that stop on a sampled operand of an unsupported form (section 3.1).
7. **Modport expressions run through ports.** They are diagnosed only through a virtual interface. 4 of the 6 kirimasim-tests tests that use them pass.
8. **"`ref` local argument" is not a form of the grammar.** 16.8.2 allows `local` with `input`, `inout` and `output` only, and slang rejects `ref` there (a22). The reference manual's "Output and `ref` local arguments" seems to mean `output` and `inout`. Not confirmed.
9. **The six multiclock examples of the handbook use no multiply clocked property** (section 4).
10. **P16 has been named once before.** The note says that no note uses P16 or a later number. The [P6 parallel execution plan](p6-parallel-execution-plan.md) names P16 as a new phase that the maintainer asked about for parallel execution; the answer was that P6 already held that work. No phase holds the number, and no line of the README uses it.

## 3. Counts in tests

<a id="kirimasim-tests-counts"></a>

### 3.1 kirimasim-tests

- **Selection:** the counter of section 1 selected 728 test files that use at least one form. kirimasim at `84430350` ran them with the suite's runner, `tools/run_kirimasim.py`. Per test, the results equal those of the nightly run at `29098508`, except for one helper file that is not a test.
- **Tests expected to run:**
  - There are 586 of them: 85 pass, 498 stop as unsupported and 3 fail.
  - Two of the failures are the checker tests of section 2.2, which slang rejects.
  - The third is the helper file.
- **Tests expected to fail:** 142 in all. 136 pass, 5 stop as unsupported and 1 fails (`ch16/test_illegal_sequence_event_formal_as_boolean`, section 2.2).

The counts by form, for the tests expected to run, follow. A test with several forms counts once under each.

| Form | Tests | Pass | Unsupported | Fail |
| --- | ---: | ---: | ---: | ---: |
| `let` | 180 | 74 | 106 | 0 |
| Checker | 110 | 0 | 108 | 2 |
| `$past` with a gating expression | 67 | 0 | 67 | 0 |
| Event used as a value | 41 | 1 | 40 | 0 |
| Property clock on `negedge` | 29 | 0 | 29 | 0 |
| `randsequence` | 24 | 4 | 20 | 0 |
| Property clock on a clocking block | 20 | 0 | 20 | 0 |
| Property clock on a value change | 17 | 0 | 17 | 0 |
| Global clocking declaration | 17 | 0 | 17 | 0 |
| Concurrent assertion in a procedure | 17 | 0 | 17 | 0 |
| `expect` | 16 | 0 | 16 | 0 |
| `shuffle` | 15 | 0 | 15 | 0 |
| Asynchronous `accept_on`, `reject_on` | 14 | 1 | 13 | 0 |
| Several clocks | 13 | 0 | 13 | 0 |
| Clocking event with `iff` | 13 | 0 | 13 | 0 |
| Global clocking functions | 9 | 0 | 9 | 0 |
| `wait_order` | 9 | 0 | 9 | 0 |
| Sequence as an event control | 9 | 0 | 9 | 0 |
| `$global_clock` | 8 | 0 | 8 | 0 |
| `local output`, `local inout` | 7 | 0 | 7 | 0 |
| Modport expression | 6 | 4 | 2 | 0 |
| Inferred clocking functions | 5 | 0 | 5 | 0 |
| `default clocking` on `negedge` | 5 | 0 | 5 | 0 |
| Recursive property | 4 | 0 | 4 | 0 |
| `matched` | 4 | 0 | 4 | 0 |
| Property clock with `iff` | 3 | 0 | 3 | 0 |
| Edge skew | 2 | 0 | 2 | 0 |
| Property clock `$global_clock` | 5 | 0 | 5 | 0 |
| Clocking event on a value change | 2 | 1 | 1 | 0 |
| Clocking event with `edge` | 1 | 0 | 1 | 0 |
| Property clock with `or` | 1 | 0 | 1 | 0 |
| `default clocking` on a value change | 1 | 0 | 1 | 0 |

**First blockers.** All 3,951 tests that did not pass in the nightly run were run again at `84430350`:

- 13 now pass, 219 fail, 3,719 stop as unsupported, and 1 is known.
- 1,306 of the unsupported stop on "kirimasim cannot load C code yet", a limit of the suite's runner for DPI-C tests, which hides any other reason.
- The first unsupported diagnostic of the others maps to a P16 form in 521 tests:

| First blocker | Tests |
| --- | ---: |
| Checker | 104 |
| `let` in a module, interface or generate block | 93 |
| `$past` with a gating expression | 67 |
| Event used as a value | 57 |
| Property clock other than one `posedge` | 40 |
| Sampled operand of an unsupported form (not in the note) | 20 |
| `randsequence` beyond the first subset | 18 |
| `shuffle` | 15 |
| Clocking event with `iff`, `or` or `edge` | 14 |
| Several clocks | 14 |
| Sequence as an event, or `triggered` in a procedure | 14 |
| `expect` | 12 |
| Global clocking | 12 |
| Asynchronous `accept_on`, `reject_on` | 11 |
| Concurrent assertion in a procedure | 10 |
| A clocking-block member other than an integral clockvar: a nonintegral clockvar, or a sequence, property or `let` declared in the block (14.3) | 6 |
| `wait_order` | 5 |
| `local output`, `local inout` | 5 |
| Recursive property | 3 |
| Sample history in a procedure with a guarded or second event | 1 |

A first blocker is only the first: a test may stop on another form after it.

### 3.2 sv-tests

- **The run:** at the pin `15490e95`, kirimasim at `84430350` passed 283 of the 344 simulation tests, as at the P5 exit. All 37 UVM tests fail, as the runner does not define `UVM_NO_DPI` (P5 exit, decision 12). With `--parse-only`, 593 of 593 pass; the 90 tests that only preprocess are left out.
- **The forms:** 24 files use a form.
  - Of the 16 simulation tests among them, 3 pass: `18.17--...randsequence_0`, `18.17--...randsequence_2` and `18.17.2--...if-else-production-statements_0`.
  - The 13 that fail all stop as unsupported:
    - nine `randsequence` tests:
      - `18.17.1` weights_0, a weight that is not a positive constant;
      - `18.17.2` if-else_2, `18.17.3` case_0, `18.17.4` repeat_0;
      - `18.17.5` rand-join_0 and _2;
      - `18.17.6` break-and-return_0 and _2;
      - `18.17.7` value-passing_0;
    - `shuffle` (`chapter-7/.../ordering-methods/shuffle.sv`);
    - a sequence as an event (`9.4.2.4--event_sequence`);
    - two UVM tests, `16.13--sequence-multiclock-uvm` and `16.17--expect-uvm`. Even with their forms supported, they fail while the runner does not define `UVM_NO_DPI`.
- **Parse-only tests:**
  - Four parse-only tests pass `parse`, but a full run stops on `let` (`11.12--let_construct`), global clocking (`14.3--global-clocking-block`), `expect` (`16.17--expect`) and an unpacked array assignment in `18.14--random-stability_1`.
  - The three negative `randsequence` tests are rejected by slang, as expected.

## 4. Counts in real code

| Corpus | Files counted | Concurrent assertions | P16 forms |
| --- | ---: | ---: | --- |
| CVA6 `0087380f` | 477 | 271, in 62 files, all on `posedge` | none |
| `apb_avip`, `i3c_avip` | 77, 140 | 0 | none |
| `spi_avip` | 140 | 36, in 2 files, all on `posedge`. The `negedge` properties of these files are inside a block comment | none |
| uvm-core 2020.3.1 `src` | 170 | 0 | events used as values in `uvm_event.svh` (assignment of a class member event, 4 places), which run (probe u01) |
| Handbook, the six multiclock examples | 18 HDL files | 11 in `local-uvm-multiclock/tb/top.sv` (1 `assert`, 10 `cover`), each singly clocked, on `src_clk` or `dst_clk` | `$global_clock` once, in `local-uvm-multiclock/formal/mailbox_formal.sv`, a file for formal tools only (`always @($global_clock)`) |
| Handbook, all examples | 534 | not counted | one file with several clocks (`local-sva-patterns/probes/accept_multiclock.sv`); 3 property clocks with `iff` (`local-mxfp4/upstream/tb/mxfp4_bdp_sva.sv`); `matched` twice (`local-riscv-iss`) |

The handbook's examples were also run (with `--timescale=1ns/1ps`, as their sources need a time scale):

- **`local-async-fifo`, `local-cdc-bridge`, `local-cdc-handshake`, `local-irq-cdc` and `local-clock-switch`:** their benches were elaborated with no unsupported diagnostic. Each stopped at 0 ps on its own `$fatal`, because it wants plusargs that name its stimulus files. They were not run with their stimulus.
- **`local-uvm-multiclock`, with uvm-core 2020.3.1 and `+define+UVM_NO_DPI`:**
  - It ran to `$finish` for `+CLOCK_PAIR=0`, 1 and 2, with `UVM_ERROR` 0 and `UVM_FATAL` 0. Each run took about 0.5 s.
  - For pair 0, the counters were 9,632 attempts, 2,045 successes, 617 vacuous successes, 6,942 failures and 28 disabled. The failures count cover attempts that did not match, as PERFORMANCE 3.2 defines `assertion.failures`.
  - Its output was not compared with the example's own reference results.

Real code that was counted therefore gives almost no weight to any P16 form. The two-clock example runs today, because its properties are singly clocked. The weight of the forms comes from the tests, not from real code.

<a id="spec-places"></a>

## 5. Places of the specifications to amend

None of these amendments is written here. Each follows the approval of its milestone. The milestones are those of the [plan](p16-assertions-language-plan.md#milestones).

| Specification, section | What it says now | Milestones |
| --- | --- | --- |
| ASSERTION_COVERAGE_SPEC, "Procedural sampled-value functions in P2" | Diagnoses the gating expression, and compound or guarded clocks of sample histories | M1 |
| ASSERTION_COVERAGE_SPEC, "Module-scope single-clock properties" | One static one-bit `posedge` clock | M1, M5 |
| ASSERTION_COVERAGE_SPEC, "Sequences and properties (P5.4)" | The list of diagnosed forms: several clocks (16.13), asynchronous aborts, recursion, procedural assertions; the engine, one residual graph per property on one clock | M1, M3, M5, M6 |
| ASSERTION_COVERAGE_SPEC, "Assertion control" | `expect` outside P5 | M3 |
| ASSERTION_COVERAGE_SPEC, a new section | Checkers (17), which no section covers | M4 |
| SCHEDULER_SPEC 9.1 | Event controls; a sequence as an event (9.4.2.4) | M1, M3 |
| SCHEDULER_SPEC 9.4 | Named events: `wait_order` and events as values unsupported | M2 |
| SCHEDULER_SPEC 15 | Pending queues and flush points of deferred assertions; procedural concurrent assertions (16.14.6.2) would join them | M3 |
| SCHEDULER_SPEC 19 | Lists edge skews, global clocking and clocking events other than one signal event without `iff` as left outside P5 | M1, M5 |
| SCHEDULER_SPEC, "Approved module-scope concurrent properties (2026-12-04)" | Clock and disable observers registered for module-scope properties only; evaluation in Observed | M1, M3, M5, M6 |
| SCHEDULER_SPEC, "Approved clocking blocks (2026-12-05)", the Skews bullet and the clocking event | Excludes edge skews, global clocking and other clocking events | M1, M5 |
| SIR_SPEC 3.2.1, 4.1 | Event slots and their default; event handles | M2 |
| SIR_SPEC 5.12 | Assertion sites | M1, M3, M4 |
| SIR_SPEC 5.13 | Clocking skews: no edge skew, no output `#1step` | M1 |
| SIR_SPEC 7 | Processes: `expect` blocks a process; checker procedures | M3, M4 |
| SIR_SPEC, the `$assert.property` descriptor and program grammar (format 1) | "a static one-bit clock slot, the edge name `posedge`"; no clock node in the program | M1, M5, M6 |
| SIR_SPEC, format 1: `Design.clockingBlocks`, and the record of sample histories | Clock range and edge of a clocking block; the gate of `$past` needs a change of the record (P5.4 proposal, amendment of 2026-12-05) | M1 |
| `docs/spec/sir-v1-contract.txt` | `$assert.property` with 9 operands, `AssertionSite`, `clockingBlocks` | M1, M5 |
| RUNTIME_ABI 4.2, service 9 (events) and the reports service | Event values, flushing a process's pending assertions | M2, M3 |
| RANDOMIZE_SPEC, "The constraints supported" (the "Not yet" list) | `shuffle` and the broader `randsequence` | M7 |
| SYSTEM_TASKS 13.3 | The first `randsequence` subset; `shuffle` and the rest are P5 work left | M7 |
| UNSPECIFIED_BEHAVIOR D9 (`wait_order`) | "later" | M2 |
| UNSPECIFIED_BEHAVIOR L1, L2, L4, L5, L7 | In force for single-clock properties; L4 says so | M1, M3, M5, M6 |
| UNSPECIFIED_BEHAVIOR K rows | The order of random draws: `shuffle`, `rand join`, checker `rand` variables | M4, M7 |
| PERFORMANCE 3.2 | `assertion.*` counters; `assertion.residuals_peak` is "after one clock event" | M5 |
| CLI.md 2.3 | `--assert-incomplete`, stated for pending attempts of properties | M3 (`expect`), M5 |
| TEST_SUITE, "90% of our own tests" | Leaves `randsequence` out of the frozen population | M7 |
| TEST_SUITE, sv-tests runs | The UVM invocation without `UVM_NO_DPI` (P5 exit, decision 12) | M8 |

Two documents that are not specifications would change too:

- the [reference manual](../REFERENCE_MANUAL.md): the clocking-block paragraph and the paragraph on local arguments, clocks, aborts and recursion;
- [P1_SUPPORT](../P1_SUPPORT.md): the "Branches and loops" row, the `shuffle` row, and the later-phase list that names `let`, checkers and `randsequence`.

VALUE_SEMANTICS, which defines the edges of event controls, and CODEGEN_SPEC were searched for these forms; no place in them that needs a change was found. Whether generated code needs a new service for clocks other than `posedge` is not confirmed.

<a id="reference-evaluator"></a>

## 6. The SVA reference evaluator of kirimasim-tests

- **Its stated scope:** its document (`docs/sva-reference-formal-verification.md`, in English in `.en.md`) puts several clocks, general scheduling of the event regions, and the queues of procedural assertions outside its scope. Its trace reader takes one scalar, glitch-free clock.
- **What it already models:** its module `tools/sva_reference/clocking.py` models the clock rewriting of Annex F (F.5.1.1, F.5.1.2) over finite words:
  - a clock node for a nested `@(c2)`;
  - the clock functions of `posedge`, `negedge`, `edge`, an `or` of events and global clocking;
  - synchronous and asynchronous aborts.
- **Its limits:** it has no local variables. It is used only by the formal cases. Its milestone M4 deferred the cases of two clocks, in checkers and in programs.
- **Judgement:**
  - It can likely be widened: a reader of traces with several clocks and a letter for each global tick, and a path of the engine that evaluates nested clocks through `clocking.py`.
  - Whether that suffices for `matched` across clocks and for local variables is not confirmed.
  - The widening is a separate proposal in kirimasim-tests. This record proposes nothing there.

## 7. What did not run, and what is not confirmed

- No probe or count ran on Linux.
- The handbook's benches did not run with their stimulus. The UVM example was not compared with its reference.
- Four-state behaviour was probed only for one clock from x (w12).
- The CVA6 assertions were counted, not run.
- The counter of forms is heuristic. A form written through macros or `include` files outside the counted tree was not seen.
- Which reading of 17.5 holds for the two checker tests of section 2.2 is not confirmed.
- Whether kirimasim-tests' evaluator can cover several clocks with local variables is not confirmed.
- Clockvars in dynamic or automatic storage were not probed beyond the queue of c08.

## 8. How to reproduce

- **Probes:**
  - Write each probe of section 2.3 from its line.
  - Run `kirimasim parse <file>`, then `kirimasim --tier=vm <file>`.
  - For probes that run, also run `kirimasim --tier=native --cache-dir=<dir> <file>`, and `kirimasim --dump-sir=1 <file> > f.sir` followed by `kirimasim --load-sir=f.sir`. Compare the standard outputs.
  - For u01, add the uvm-core `src` directory with `-I`, `+define+UVM_NO_DPI` and `uvm_pkg.sv`.
- **kirimasim-tests:** in a checkout of the suite, run `python3 tools/run_kirimasim.py --kirimasim <binary> -j 6 --json <out> <tests>`. Then compare with `latest/kirimasim.json` on its `results` branch.
- **sv-tests:** `python3 tools/svtests.py --sv-tests <checkout at 15490e95> --kirimasim <binary> --out <dir>`, and the same with `--parse-only`.
- **Handbook:**
  - Elaborate each example's bench with its RTL and `--timescale=1ns/1ps --top=<bench>`.
  - For `local-uvm-multiclock`, use uvm-core 2020.3.1 with `+define+UVM_NO_DPI`, the source files and plusargs that the example's `run.py` names, and `+CLOCK_PAIR=<n>`.
