# P5 plan: testbench features, from the UVM inventory to the remaining VPI

[日本語](p5-plan.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `8edb3e31` (0.4.0 and the Lyra records of 2026-12-01). Written at the maintainer's request on the day the maintainer started P5. Status: **approved on 2026-12-02** ([decisions](#decisions)): the plan as P5's breakdown (item 1) and items 3 to 16 as recommended. On 2026-12-03 the maintainer approved item 2 for external testing with uvm-core 2020.3.1. For items 9, 11, 12 and 13 what is approved is how the choice is made; each choice comes back for approval. The text below is kept as it was reviewed, so it still speaks of proposals. It gathers what is already approved for P5 and breaks each milestone into work items, deliverables, stops and measurements. Items marked *approved* keep their approval and their source. This note changes nothing under `docs/spec/`, in `CLAUDE.md`, in the code or in the tests.

![P5 milestones in order, with what each delivers, the decision each needs, and the work beside them.](../diagrams/p5-milestones.svg)

## Summary

- **Goal.** P5 makes kirimasim run testbenches: the UVM library, DPI-C, constrained randomization, concurrent assertions, functional coverage and the rest of VPI, in the approved order P5.0, then P5.1 to P5.6.
- **First.** P5.0 (approved, not implemented): repeat the probes on the head, write the bring-up note with the ledger of blockers, and make the static-reach matrix. Then the first blocker: an associative array indexed by a class handle.
- **Each milestone starts with a proposal** that names the rule (the clauses, and the section of `docs/spec/` it writes), the one place that implements it, the generated matrix and the measurements. Its specification text is approved before the implementation.
- **Specifications to write.** RANDOMIZE_SPEC has headings only; ASSERTION_COVERAGE_SPEC has no concurrent assertions and no coverage model; SCHEDULER_SPEC part 4 lacks its second half; VPI_SPEC covers the P1 subset; RUNTIME_ABI has the DPI-C policy but no interface. 33 rows of UNSPECIFIED_BEHAVIOR wait for P5.
- **Decisions with a long lead** are prepared one milestone ahead, so that no milestone waits for one: the licence of the pinned UVM library (P5.0), the fiber backend (before P5.2), the constraint solver (before P5.3), the static VPI objects and cocotb in CI (before P5.6).
- **Beside P5:** two-state Ibex tracking toward 1.40%, the census report, one side milestone at a time (P8 M1 next), P12 M3 to M5 once P12 is approved, and P15's milestones between P5's in the order chosen on 2026-12-02 ([section 7](#beside)).

Implementation and verification on 2026-12-04 [Exported DPI functions and constraint ordering](p5-uvm-bringup.md#exports-and-ordering).

[Coverage exclusions and synchronous exported tasks](p5-uvm-bringup.md#coverage-and-export-tasks)

<a id="entry"></a>

## 1. Where P5 starts

### 1.1 The work order

| Item | State at `8edb3e31` | Record |
| --- | --- | --- |
| P4 | Complete in 0.4.0, judged at `d7700a67`. Left for later: named-event waits stay on the VM, `--report-fusion` gives no reason for declining, NBA runs across fused clocked members (F3), the two-state target | [P4 exit](p4-exit.md) |
| T1 · P10 M1 | Done: `--result=<file>` and `--fail-on-error` | CLI.md 2.2, 2.3, 2.8 |
| T2 · P5.0 | Approved on 2026-11-29, not started | [P5.0 proposal](p5-uvm-inventory-proposal.md) |
| T3 · Census patch | Approved. Measured on 2026-11-29 on the maintainer's machine; the patch, the measurements and the note are not on `main` yet, and [P15](p15-fewer-events-plan.md)'s M0 publishes them | [Censuses](p4-region-censuses-proposal.md) |
| T4 · Tracked numbers | Reported at P4 exit; continues with every Ibex series | PERFORMANCE 2 |
| T5 · Proposals | The CHANGELOG lines are in 0.4.0. Still open: the CODEGEN_SPEC proposal on fallback within an island, and the key for completed human checks in `docs/counts.json` | [Work order](../../HANDOFF.md) |
| T6 · P4 pillars | Done | [P4 exit](p4-exit.md) |

### 1.2 Testbench features on `main`

As the support pages describe them ([P1_SUPPORT](../P1_SUPPORT.md), [FAQ](../FAQ.md), [REFERENCE_MANUAL](../REFERENCE_MANUAL.md)); P5.0 confirms them by running.

| Area | Runs today | Not yet |
| --- | --- | --- |
| Classes | Objects, inheritance, virtual and direct calls, waiting tasks, casts, non-parameterized static properties, object seeds, typed lifetime | Static storage of parameterized classes; the built-in synchronization classes, weak references, event members and object formatting are "unconnected"; refs to instance properties |
| Containers | Queues, dynamic arrays, fixed arrays and their methods in the documented forms | Associative arrays |
| Processes | `fork` with its three joins, `wait fork`, `disable fork`, programs | The `process` class in full is not confirmed |
| Interfaces | Interfaces and modports; a virtual-interface subset (SIR_SPEC) | Broader virtual interfaces |
| DPI-C | None: `front` reports every import as unsupported (`Lowerer::reportDpiImport`) | Imports, exports, `svdpi.h`, tasks that wait |
| Randomization | `$urandom`, `$urandom_range`, `randcase` and `--seed` (SYSTEM_TASKS 13) | `rand`, `randc`, constraints, `randomize` |
| Assertions | Immediate and deferred immediate assertions | Concurrent assertions, sequences and properties |
| Coverage | None; the result file's `files.coverage` is empty | Covergroups |
| VPI | The first subset, through `--vpi=<file>` | The rest of clauses 36 to 38; cocotb does not run |

### 1.3 UVM today

kirimasim-uvm-tests (read at `8d22fb4`, 2026-11-30) has 2817 tests in seven bring-up stages, 31 of them in the short sets. Its record of kirimasim 0.2.1: no simulation reaches its run-time checks; 2642 tests are unsupported (among them the 61 that need DPI-C, which the runner does not run), 76 do not compile with the pinned library, and 99 pass (illegal designs rejected). On 0.3.0, stage 0 stops at one declaration: an associative array indexed by a class handle, at `src/base/uvm_policy.svh:51:19` of the pinned library. 0.4.0 has not been measured; P5.0 does that first.

<a id="exit"></a>

## 2. What P5 must deliver

| Condition | Source | State |
| --- | --- | --- |
| Each milestone's evidence and measurements | [P5 milestones](p4-performance-proposal.md#p5-milestones-and-vm-work), approved 2026-11-27 | Not started |
| P5.1 exits at checkpoint C | [P5.0 proposal](p5-uvm-inventory-proposal.md#p51s-three-checkpoints), approved 2026-11-29 | Not started |
| Every required test passes, including `cb/input_sample_1step` and `context_resume_thread` | TEST_SUITE, "List of required tests" | The first passes on the VM; the second is written in P5.2 |
| UVM: correctness, time with each feature enabled and disabled, time per transaction | PERFORMANCE 2 (measured in P5, a gate only in P7) | Not measured |
| RTL tracking: Ibex two-state toward 1.40%, CVA6 toward 0.30%, the fixed 25 toward 1.05×; a reproducible slowdown over 10% is triaged | PERFORMANCE 2 | 1.083% at P4 exit |
| sv-tests: "as many as Verilator or more" | TEST_SUITE ("Not confirmed") calls it a P5 passing condition; PERFORMANCE 2 lists it as a goal measured from P1 M6 | To be decided ([decision 12](#decisions)) |

Proposed: an exit record `docs/notes/p5-exit.md` with its Japanese version, as for P4, holding this table with its evidence.

<a id="order"></a>

## 3. Order

Approved: P5.0, then P5.1 to P5.6 in that order, then the exit. **Amended on 2026-12-02 (approved by the maintainer): P5.3 comes before P5.2.** UVM's package reaches `randomize()`, which is virtual and so needs the constraints of every derived class, the library's own included ([ledger](p5-uvm-bringup.md)); no checkpoint of P5.1 can be reached before constrained randomization. The order is P5.0, P5.1, P5.3, P5.2, then P5.4 to P5.6; P5.1's checkpoints are judged once P5.3 lets the package compile, and the solver's prototype (decision 11) moves from P5.2 to the start of P5.3. Also approved: after P5.1, a narrow SVA subset may move before DPI-C or randomization if the CVA6 diagnostics fall into a self-contained set and the observation boundary is ready.

Proposed rules for moving through it:

- **Proposals one ahead.** The proposal of the next milestone may be written and reviewed while the current one is implemented. Its implementation starts after the current one exits, except the items this note names as able to start early.
- **Decisions one ahead.** Each long-lead decision is prepared during the milestone before the one that needs it ([decisions](#decisions)).
- **An early inventory for SVA.** The listing of the 59 CVA6 diagnostics by mechanism (P5.4, work item 1) runs during P5.1. It only runs the existing build, so the approved option can be judged at P5.1's exit.
- **Releases.** A 0.4.x release at the exit of each milestone that lets users run something new, and 0.5.0 at P5's exit, as 0.3.0 and 0.4.0 marked P3 and P4.

<a id="milestones"></a>

## 4. Milestones

Each milestone below gives its scope (approved), its work, the specifications it amends, its tests, when it is done, its measurements, and what it leaves out. Every new mechanism and every bug fix follows CLAUDE.md: the rule, the one place that implements it, the other entries through the same rule, and a generated matrix (place × way of reading or writing × spelling of the name × container), with expected values from the standard and never from kirimasim.

<a id="p5-0"></a>

### P5.0 · The inventory before minimal UVM (approved; T2)

**Scope (approved 2026-11-29).** Items 1 to 3 of the [P5.0 proposal](p5-uvm-inventory-proposal.md).

**Work.**

1. **Baseline.** Pull `main`, read GitHub CI for a green run on the head, run the full `python3 tools/local_ci.py` once and keep its summary.
2. **Repeat the runs on the head.** The ten probes and the stage 0 run, then the 31 short-set tests of all seven stages, at seeds 1 and 73 with `-DUVM_NO_DPI`. Record them under `docs/measurements/<date>/`, beside the first record of 2026-11-29.
3. **Bring-up note.** `docs/notes/p5-uvm-bringup.md` and `.ja.md`: the pin by the fields of kirimasim-uvm-tests' `third_party/uvm.lock` (uvm-core, tag `2020.3.1`, commit `78c06547a2a0a29b3dc9dcafae62b75b2ff61544`, Apache-2.0 as the lock file records it, 326 files, the SHA-256 of their content), links to the stages and short sets, how the suite runs against a local build with its runner `tools/run_kirimasim.py`, and the maintainer’s approval for external test use.
4. **Ledger of blockers by stage,** in the bring-up note: for each stage, the first diagnostic that its short set meets on the head, with the mechanism, the clause and the matrix that covers it. A row that is fixed moves to a history list.
5. **Static-reach matrix.** A generator in `tools/` (place of the construct × what reaches it × kind of static member), written anew, with mutants and with `--check` registered in CTest. The cells that run go to `tests/suite/`. The cells where static storage reaches an unsupported construct end with code 2; that is kirimasim's own rule, so they are checked in `tests/cli/` (TEST_SUITE: diagnostics of unsupported constructs are not suite tests). The unsupported construct is a parameter of the generator's table: when it becomes supported, the table switches to another, and that change of existing expected values goes in a commit of its own.
6. **Counting the human checks.** The key for completed checks in `docs/counts.json` and in `tools/readme_counts.py` (T5), and the feature groups in [section 6](#human-checks) for tracking the outstanding review.

**Stop.** The licence review is the maintainer's. The first blocker proposal starts only when the maintainer says.

**Proposed with P5.0.** Write now the proposal for item 4 of the P5.0 proposal, with its two measurements (how many existing `.stderr` expectations would change, and how many distinct declarations the library reports). One diagnostic per unsupported declaration lets the ledger show the whole depth of stage 0 from one run, which shortens P5.1.

**Done when.** The note with its ledger is on `main` in both languages; the matrix passes in CI; the maintainer has filled the licence line; the order of P5.1 to P5.6 is confirmed, or a change is proposed.

<a id="p5-1"></a>

### P5.1 · Minimal UVM (approved scope and checkpoints)

**Scope (approved).** Pin uvm-core with the reviewed licence and elaborate it; run a directed test through the build, connect and run phases, an objection, and a FIFO or an analysis port. Three checkpoints, defined by tests of kirimasim-uvm-tests that must match at seeds 1 and 73: A, static initialization reaches `run_test`; B, the phases run and an objection ends the test; C, one transaction passes through a FIFO or an analysis port. P5.1 exits at C.

**Mechanisms likely to be needed,** from the stage tables of kirimasim-uvm-tests and the "unconnected" list of P1_SUPPORT. The ledger confirms or corrects the list; each mechanism is a proposal of its own, in the order the ledger shows.

| For | Mechanism | IEEE 1800-2023 | UNSPECIFIED_BEHAVIOR |
| --- | --- | --- | --- |
| A | Associative arrays: indexed by a class handle first (the first blocker), then by strings and integral types; their methods; iteration order | 7.8, 7.9 | — |
| A | Static storage of parameterized classes, one for each specialization, with initializers that run before any process | 8.25, 8.9, 6.21 | J5 |
| A | Queues of class handles and the library's deferred initialization | 7.10, 6.21 | — |
| B | The `process` class: `self`, `status`, `kill`, `await`, `suspend` and `resume` | 9.7 | I4 |
| B | Mailboxes with a type parameter, semaphores, and their wait queues | 15.3, 15.4 | I2 |
| B | Events as class members; level-sensitive waits on class properties (SCHEDULER_SPEC's monitors of object fields); `wait_order` | 15.5, 9.4.3 | D9 |
| B | `$cast`; locator and ordering methods with `with` on queues of handles | 8.16, 7.12 | — |
| B | Formatting of handles and containers (`%p`), as the report server uses it | 21.2 | — |
| C | Bounded mailboxes and their nonblocking methods; calls through a handle whose type is a type parameter; `ref` arguments that name class properties | 15.4, 8.25, 13.5.2 | H4 |
| All | Precise mark-and-sweep GC with frames as roots, and `mem.objects` and `gc.runs` in `--stats=json`; a null reference as a run-time error with the chain of calls; weak references; virtual calls inside constructors | 8.4, 8.15, 8.29, 8.30 | H3, J1, J2, J4, J6 |

**Tiers.** UVM code runs on the VM. `--tier=native` gives the same output, and `--report-tier` shows which processes stay on the VM.

**Specifications to amend,** each with its mechanism: SIR_SPEC (the type of associative arrays; class static members for each specialization, which its `static-init` row leaves to P5), RUNTIME_ABI 6 and 8 (GC and lifetimes), SCHEDULER_SPEC 10.7 (wait queues of the synchronization objects) and its table of observed object fields, and the rows of UNSPECIFIED_BEHAVIOR above.

**Tests.** A generated matrix for each mechanism in `tests/suite/`. The checkpoint tests of kirimasim-uvm-tests run with that repository's runner against a local build, outside kirimasim's CI; fetching the library in CI needs approval first. The ledger is brought up to date with every fix.

**Done when.** The three checkpoint-C tests match at seeds 1 and 73, after A and B; the ledger shows the first blocker of stages 2 to 4 (tracked, not a condition).

**Measurements (approved).** Elaboration time, peak RSS and time per transaction on a fixed seed, on one checkpoint-C test, under the conditions of PERFORMANCE 5. Also the self share of the VM interpreter in that run, which the bytecode decision reads.

**Bytecode pilot (proposed).** The bounded VM bytecode pilot was to come before P5, and it was deferred during P4 as the review allowed. Its list of measurements needs the directed UVM workload, which exists only after checkpoint C. Proposal: run the pilot after C, and reopen the rollout decision at P5.1's exit by the approved thresholds (UVM's interpreter self share above 25%, and an end-to-end improvement of at least 10% at equal semantics, within the agreed startup budget).

**Not in scope.** The short sets of stages 2 to 4 (tracked in the ledger), the register layer (stage 6, 973 tests), DPI-C (P5.2).

<a id="p5-2"></a>

### P5.2 · DPI-C

**Scope (approved).** Imports, exports and value lifetimes, followed by tasks that can suspend. Evidence: round trips of scalar and array values with X and Z, callback order, teardown and cancellation. Measurements: calls per second, and the overhead with DPI-C enabled and disabled.

**Work.**

1. **Loading libraries (a CLI amendment).** How a user gives shared libraries. Recommended: the switches that the standard defines for foreign libraries (`-sv_lib`, `-sv_root`, `-sv_liblist`, and the bootstrap file that `-sv_liblist` names; Annex J, checked in IEEE 1800-2023), loaded in order as `--vpi` is; kirimasim does not compile C sources for the user.
2. **`svdpi.h`.** kirimasim's own header, written anew from the definitions of the standard's C layer (Annex H), not copied, with kirimasim's extensions marked as such (K6's seed function). Annex I lists the standard header: C libraries compiled against another simulator's `svdpi.h` work only if kirimasim keeps the same names, types, layouts (`svLogicVecVal`, `svBitVecVal`) and signatures, so the proposal lists them and checks the layouts with separately compiled probes, as `vpi_user.h` was checked for the P1 subset.
3. **Imports.** Functions first: the type mapping of the C layer for two-state and four-state scalars and vectors, `int`, `longint`, `real`, `string`, `chandle` (non-null at last; VALUE_SEMANTICS 7.8), packed and unpacked arrays, structures, and open arrays with their query functions; `pure` and `context` imports; scopes (`svGetScope`, `svSetScope`) and user data.
4. **Exports.** Functions, then tasks. Only the symbols of exports become visible beyond the one symbol of RUNTIME_ABI. `$finish` inside an export, and how long four-state arguments and open arrays stay valid (M6).
5. **Import tasks that wait.** `fiber_backend` behind its C++ interface. M5, which makes a wait inside an import task a run-time error today, changes. The current Context is right after a resume on another thread (RUNTIME_ABI 9.6), which the required test `context_resume_thread` shows. `disable` of a suspended import task follows the disable protocol of the C layer.
6. **Tiers.** Calls from the VM first. Generated code that reaches an import either keeps that process on the VM or calls through a kernel service; the proposal chooses and writes the choice in CODEGEN_SPEC. Processes with DPI-C run on the main thread in the default order (RUNTIME_ABI, approved 2026-10-19).
7. **The suite runner.** `tools/run_suite_test.py` builds the C file of a test with `:dpi_c:` or `:vpi_c:` into a shared library with the host compiler and loads it; such tests are skipped today. One mechanism serves both items, so the existing VPI subset gets suite tests as well.
8. **UVM's DPI-C.** Run the pinned library without `UVM_NO_DPI`. R4 says that kirimasim provides the library's foreign functions itself, with `uvm_hdl_*` through the name table and `force`; the proposal lists the others (command line, regular expressions) and where each comes from. Acceptance: the 61 DPI-C tests of kirimasim-uvm-tests, with those that need VPI beyond the subset tracked in the ledger until P5.6.
9. **Checkpoints.** The rule for foreign state at a checkpoint, which the P11 plan asks of this proposal: refuse while a non-null `chandle` or a live import task exists, or let the user declare it safe.

**Specifications to amend.** RUNTIME_ABI 8 and 9.6, with a section for DPI-C; CLI.md 2; CODEGEN_SPEC (eligibility); VALUE_SEMANTICS 7.8; UNSPECIFIED_BEHAVIOR K6, M5, M6 and R4; TEST_SUITE (`:dpi_c:` and `:vpi_c:` are run).

**Decision before work item 5: the fiber backend.** Candidates, compared during P5.1: one operating-system thread for each live waiting import task, with a strict handoff (no new dependency; RUNTIME_ABI 9.6 already asks for the right Context on another thread); Boost.Context; kirimasim's own context switch for each supported ABI. Their licences, their support on Linux x86-64 and arm64 and on macOS arm64, and their use under AddressSanitizer and ThreadSanitizer are not confirmed; the comparison checks them and measures the cost of a switch.

**Done when.** Every case of the round-trip matrix passes on Linux and macOS; `context_resume_thread` passes; the DPI-C tests of kirimasim-uvm-tests pass, apart from those tracked for P5.6; the measurements are recorded.

<a id="p5-3"></a>

### P5.3 · Constrained randomization

**Scope (approved).** Constrained randomization, with the solver chosen separately. Evidence against the approved oracle: `rand_mode`, constraints, seeds, repeatability and the failure paths. Measurements: solves per second, time and RSS.

**Work.**

1. **Random state.** One for each process and object, seeded in a fixed order (K1, K2), with `srandom`, `get_randstate` and `set_randstate` (the remaining P5 work of SYSTEM_TASKS 13).
2. **Random variables.** `rand`, `randc` (nothing repeats within a cycle; K4), `rand_mode`, `constraint_mode`, `pre_randomize` and `post_randomize`, `randomize() with`, `std::randomize`, `shuffle`, and the broader forms of `randcase` and `randsequence`.
3. **Constraints.** Expressions, `inside`, `dist`, implication and `if`, `foreach`, `solve ... before`, `soft`, `unique`, functions in constraints, and constraints on the sizes and reductions of arrays. An unsupported constraint is an error (K4).
4. **The two-stage boundary.** `front` lowers constraints to a form in SIR that names no solver; `solver_adapter` solves it; the kernel applies the result. The same seed gives the same solution on every OS and tier (K4).
5. **Failure.** `randomize()` returns 0 and the variables keep their values (K5; not confirmed in the standard), and the diagnostic names the constraints involved; `--randomize-fail=warn|error` (CLI.md 2.3, approved 2026-10-19).
6. **UVM.** The sequence macros of stage 4 (`randomize() with`) and `pre_randomize` in the register layer.
7. **Checkpoints.** The random state of each process and object can be written out (P11 plan).

**Specifications to amend.** RANDOMIZE_SPEC, all four sections: the constraints supported, the two-stage boundary of the solver, the format of the random state, and the tests of the distributions (the oracle). Also SIR_SPEC (the form of constraints), SYSTEM_TASKS 13, and UNSPECIFIED_BEHAVIOR K1, K2, K4 and K5.

**Decision before work item 4: the solver.** Candidates, compared at the start of P5.3 (P5.2 before the order was amended on 2026-12-02): kirimasim's own solver for the supported subset (propagation and search over bit-vectors); an SMT library behind `solver_adapter` (for example Z3, Bitwuzla or cvc5); a solver based on BDDs for the distributions. To check: the licence (no GPL or LGPL), the same result on every OS for one seed, uniformity, build time and size. None of these is confirmed here. The SMT libraries were compared on 2026-12-02, and the maintainer approved Z3 as the dependency of the P5.2 prototype ([comparison and prototype](p5-solver-comparison.md)); the choice for P5.3 is still taken from the prototype's measurements.

**Done when.** The distribution tests of RANDOMIZE_SPEC pass with fixed seeds on Linux and macOS and on both tiers; the stage 4 short set no longer stops at randomization; the measurements are recorded.

<a id="p5-4"></a>

### P5.4 · Concurrent assertions and sampled-value functions

**Scope (approved).** Region sampling, disruption by reset, pending attempts and the covered CVA6 constructs, with the 59 earlier diagnostics inventoried by mechanism. Measurements: the count cleared, and run time with assertions off and on.

**Work.**

1. **Inventory (runs during P5.1).** The 59 CVA6 diagnostics by mechanism, with counts, on the head. It decides whether a narrow subset moves earlier (the approved option).

   On 2026-12-03, `3e158a1b` parsed all 165 original cv32a65x sources with `--single-unit --top=cva6`, `VERILATOR` and `HPDCACHE_ASSERT_OFF`. SIR generation exited with code 2. The 22 diagnostics match all 22 source sites of the earlier 59 elaborated occurrences in nine files. Lowering now reports a location and message once. Each site uses `assert property` on `posedge clk_i`. Four sites (six occurrences) have a sampled predicate alone, 14 (49) have one overlapped implication, and four (four) have two chained overlapped implications. Sixteen sites (52 occurrences) use `disable iff`. Failure actions are `$fatal` at ten sites, `$error` at six, `$error` followed by `$stop` at two, and `$warning` at four. The predicates include four-state comparisons, `$onehot0`, `$isunknown` and `inside`. [Benchmark inputs](../BENCHMARKS.md#p3-coremark)

   This configuration needs only same-clock properties. A proposal to move them earlier still needs Preponed sampling, Observed evaluation, `disable iff`, Reactive actions and the observation boundary for fused islands. The P5.1 exit is the decision point.

   On 2026-12-04 all 22 sites lowered from the 165 original files. A six-clock cv32a65x testbench drove two clocks in reset and four after release. All 59 properties ran on every clock. Of 354 attempts, 50 succeeded nonvacuously, 200 succeeded vacuously, and 104 were disabled. None failed or remained open. The VM and native tiers returned identical counts from source and saved SIR.

2. **Regions.** The second half of SCHEDULER_SPEC part 4: Preponed sampling (L1), evaluation in Observed, action blocks in Reactive (L5), when `disable iff` is evaluated (L2), attempts still pending at the end (`--assert-incomplete`, whose name is approved; L4), and vacuous successes counted apart (L6).
3. **Sequences and properties.** Delays and repetition, `and`, `or`, `intersect`, `throughout`, `within`, `first_match`, implication, `not`, `nexttime`, `always`, `eventually`, `until`, local variables, default clocking and default disable; `assert`, `assume`, `cover` and `restrict property`; the sampled-value functions in concurrent assertions (`$past`, `$rose`, `$fell`, `$stable`, `$changed`).
4. **Assertion control.** The system tasks of 20.11, as SCHEDULER_SPEC cites them, and how a failed assertion counts in the result file and toward `--fail-on-error` (left out of P10 M1).
5. **Where it runs.** One engine of attempts in `kernel`, fed through P4's observation boundary; a fused island that an assertion observes keeps the ordinary path (pillar 2).
6. **Clocking blocks, programs and virtual interfaces (proposed to place here).** SCHEDULER_SPEC part 4 also holds clocking blocks and programs, and UVM drivers reach the design through clocking blocks and virtual interfaces. Proposal: this milestone also takes clocking blocks and their skews (B6, B7), broader virtual interfaces (D10, N8), and reads that are not known statically (D4).

**Specifications to amend.** ASSERTION_COVERAGE_SPEC "Assertion operators and when they are evaluated", SCHEDULER_SPEC part 4, SIR_SPEC (the form of assertions), SYSTEM_TASKS (assertion control), and UNSPECIFIED_BEHAVIOR B6, B7, D4, D10, L1, L2, L4, L5, L6 and N8.

**Oracle.** The standard, through generators whose rule tables a person checks (TEST_SUITE). The rule tables follow clause 16 and Annex F, which gives the formal semantics of sequences and properties (normative). Which reference simulator, if any, can back these tests is not confirmed; the proposal tries Icarus 13.0 and Verilator 5.054 on a sample.

**Done when.** The CVA6 constructs of the inventory run; the operator matrices pass on both tiers; the measurements are recorded.

<a id="p5-5"></a>

### P5.5 · Functional coverage

**Scope (approved).** Bins, crosses, sampling and reporting, with fixed stimulus. Measurements: sample throughput and RSS with coverage off and on.

**Work.**

1. **Covergroups** in modules, interfaces and classes: coverpoints, automatic and explicit bins, ranges, `with`, wildcard and transition bins, `illegal_bins` and `ignore_bins`, crosses with `binsof` and `intersect`, `iff`, options and type options.
2. **Sampling.** On a clocking event and through `sample()`, also with arguments; `start` and `stop`. A covergroup that samples on an event is one more observer through P4's observation boundary, as an assertion is in P5.4: a fused region it observes keeps the ordinary path for it, and the proposal says how the observer is registered so that [P15](p15-fewer-events-plan.md)'s region proof sees it.
3. **Results.** `get_coverage`, `get_inst_coverage` and the coverage system functions; the `cover` statements of P5.4 counted in the same way.
4. **The file.** The functional kinds in the coverage file of P10 M2a, under the same schema number (P10 M2b), named in the result file's `files.coverage`; merging two files gives the result of one run that covers both.

**Specifications to amend.** ASSERTION_COVERAGE_SPEC "The coverage model" and "The JSON format of coverage"; CLI.md (the option that writes the file, named together with P10 and P12); SIR_SPEC (the form of covergroups).

**Decision.** The file comes from P10 M2a, written with P12 M1. If P12 is not approved, or M2a is not on `main`, when P5.5 starts, P5.5 writes the file with the same schema and without the code kinds, so that P12 can add them later.

**Done when.** The coverage matrices pass on both tiers; the merge rule is tested; the measurements are recorded.

<a id="p5-6"></a>

### P5.6 · The remaining VPI

**Scope (approved).** Callback regions, handles, dynamic `force`, and observer invalidation against the fused boundary. Measurements: callbacks per second, and the effect on ordinary RTL.

**Work.**

1. **Objects and iteration.** The kinds of object and the relations that UVM and cocotb reach (modules and scopes, nets, variables, arrays and their elements, packed selects, parameters, ports, generate scopes), with iteration taken from a table (P8 preparation 5a).
2. **Values.** `vpi_get_value` and `vpi_put_value` in every format, with the delay modes (M2), strings that honour the delay mode (J7), selected and delayed net writes and passive deposits, and `force` and `release` through VPI.
3. **Callbacks.** Value change (also on array elements), the synchronization callbacks (M1: implement what is already in force), next time, after a delay, start of a time slot, end of compile (P8 preparation 5c) and end of simulation. A callback raised inside a callback is queued (M3); a write in a read-only callback fails, with a reason (A13).
4. **Control.** `vpi_control` with `vpiStop` doing what `$stop` does, so that `--stop` decides both (P9 preparation), and `vpiFinish`.
5. **Static objects and one elaboration.** P8 preparation 5a, 5b and 5d, as the decision below assigns them.
6. **SystemVerilog objects in the header.** kirimasim ships `vpi_user.h` for the P1 subset only. Annex M lists `sv_vpi_user.h`, the object kinds and properties of SystemVerilog; the proposal checks which of them UVM and cocotb use, and whether kirimasim ships its own `sv_vpi_user.h`, written anew and checked with probes as `vpi_user.h` was.
7. **cocotb.** P8 preparation 5e: tests written anew over the mechanisms that cocotb uses, compared with Icarus 13.0, with the time of each recorded. The newest release this session could confirm is 2.0.1, of 2025-11-15; whether a newer one exists is not confirmed and is checked when P5.6 starts.
8. **UVM's access to the design.** `uvm_hdl_*` through the name table and `force` (R4), and the HDL condition of kirimasim-uvm-tests.

**Specifications to amend.** VPI_SPEC (the remainder), SCHEDULER_SPEC (the regions of callbacks), and UNSPECIFIED_BEHAVIOR A13, J7, M1, M2, M3 and R4.

**Decisions before P5.6.** Which of P5.6 and P8 M2 implements the static objects (recommended: whichever starts first, on the table-driven iteration, so that only one object model exists); whether cocotb is installed in CI (a new tool); whether kirimasim's makefile and runner for cocotb stay in kirimasim's repository or are proposed to cocotb.

**Done when.** The VPI matrices pass, with callbacks in every region they name; the cocotb tests give the same results as on Icarus 13.0, apart from recorded exclusions; with a VPI library loaded but idle, the fixed 25 stay within the 10% triage rule; the measurements are recorded.

<a id="p5-exit"></a>

### P5 exit

1. Every required test passes on Linux and macOS.
2. The sv-tests count against Verilator, as decision 12 settles it.
3. Each milestone's measurements gathered in one table; the UVM workloads of PERFORMANCE 2 ("the same UVM AVIPs") chosen at P5.1's exit, with their licences checked.
4. The README, the manuals and the CHANGELOG in both languages, and release 0.5.0.

<a id="specs"></a>

## 5. Specifications written during P5

Every row is an amendment that a person approves before the implementation it governs, recorded with an `Approved-by` trailer.

| Specification | Sections | Milestone | Today |
| --- | --- | --- | --- |
| RANDOMIZE_SPEC | All four | P5.3 | Headings only |
| ASSERTION_COVERAGE_SPEC | Concurrent operators and when they are evaluated; the coverage model; the JSON of coverage | P5.4, P5.5 | Procedural sampled-value functions (P2) |
| SCHEDULER_SPEC | Part 4, second half (concurrent assertions, clocking blocks, programs); 10.7 (waits of synchronization objects); observed object fields; `wait_order` | P5.1, P5.4 | Not written |
| VPI_SPEC | The remainder | P5.6 | The P1 subset |
| RUNTIME_ABI | 6 (GC), 8 (lifetimes), 9.6 and a section for DPI-C, visible symbols | P5.1, P5.2 | Policy only |
| SIR_SPEC | Associative arrays, statics for each specialization, constraints, assertions, covergroups | Each | The forms of P1 to P4 |
| CLI.md | DPI-C libraries; the coverage file; `--randomize-fail` and `--assert-incomplete` as approved | P5.2 to P5.5 | The two option names approved |
| SYSTEM_TASKS | Methods of random state; assertion control; coverage functions | P5.3 to P5.5 | — |
| UNSPECIFIED_BEHAVIOR | The 33 rows that wait for P5 | As mapped above | "later (P5)" |
| TEST_SUITE | `:dpi_c:` and `:vpi_c:` are run; `context_resume_thread` is written | P5.2 | Skipped; not written |

The 33 rows marked "later (P5)" or "implemented in P5": A13, B6, B7, D4, D9, D10, H3, H4, I2, I4, J1, J2, J4, J5, J6, J7, K1, K2, K4, K5, K6, L1, L2, L4, L5, L6, M1, M2, M3, M5, M6, N8, R4.

<a id="human-checks"></a>

## 6. The 145 human checks

On 2026-12-03 the maintainer deferred all 145 checks to P6 or later. P5 and its milestones can close with these checks outstanding. The tables below preserve the original grouping by P5 feature for the reviewers. The completion deadline is open. [Sampling by people](../spec/TEST_SUITE.md)

Grouping used for the original count, by the first clause of each test and by the rules of each generator:

| Milestone | Chapters of IEEE 1800-2023 it takes |
| --- | --- |
| P5.1 | 6.21 and lifetimes, 7 (aggregates), 8 (classes), 9 (processes), 13 (subroutines), 15 (synchronization), 26 (packages) |
| P5.2 | 35 (DPI) and Annex H |
| P5.3 | 18 (randomization), and the random functions of chapter 20 |
| P5.4 | 4 (scheduling), 14 (clocking), 16 (assertions), 24 (programs), 25 (interfaces) |
| P5.5 | 19 (coverage) |
| P5.6 | 36 to 38 (VPI) |
| Spread | Everything else (values, operators and statements in chapters 5, 10 to 12, 21, 22 and 28, and the four-state and net generators), divided as evenly as possible over P5.1 to P5.6, to account for all 145 checks |

The list of the 145 is kept with the private review material. The maintainer's session counts it by chapter there and publishes only the number for each milestone in this table; no test name is needed here. Today 0 of 145 are done.

**Counted on 2026-12-02** (P5.0 work item 6), by the first clause of each of the 131 tests and of each of the 14 generators: 44 checks fall in P5.1's chapters and 19 in P5.4's; none falls in the chapters of P5.2, P5.3, P5.5 or P5.6; the other 82 are spread as 14, 14, 14, 14, 13 and 13 over P5.1 to P5.6.

| P5 feature group | By chapter | Spread | Checks |
| --- | ---: | ---: | ---: |
| P5.1 | 44 | 14 | 58 |
| P5.2 | 0 | 14 | 14 |
| P5.3 | 0 | 14 | 14 |
| P5.4 | 19 | 14 | 33 |
| P5.5 | 0 | 13 | 13 |
| P5.6 | 0 | 13 | 13 |
| Total | 63 | 82 | 145 |

The feature groups and the number done are kept in `docs/counts.json` (`human_checks`), and the README shows the number done (`tools/readme_counts.py`).

<a id="beside"></a>

## 7. Beside P5

- **RTL speed.** Every Ibex series records the tracked numbers of PERFORMANCE 2 (T4). After each milestone, the fixed 25 and Ibex in four-state are run against 0.4.0, and a reproducible slowdown over 10% is triaged before the milestone closes; this applies PERFORMANCE 2's existing rule and adds no gate. The two-state measurement plan of the work order (F4, F5) belongs to M3 of [P15](p15-fewer-events-plan.md).
- **P4's leftovers.** Named-event waits run on the VM (UVM uses events a lot, which P7 measures); the reason a design declines fusion; F3. None blocks P5.
- **The census report (T3).** Measured; publishing it is M0 of P15. Independent of P5.
- **P15, between P5's milestones (order chosen on 2026-12-02).** [P15](p15-fewer-events-plan.md#order-and-dependencies) reduces the event work of synchronous RTL. M0 now; M1, with F4 and F6, beside P5.0 to P5.3 after P12 M2; F5 after P5.2; M2 after the observers of P5.4 to P5.6 are designed; M4 before P7's final tuning. Kernel-side milestones of P15 and P5 take turns, one at a time.
- **P6's parallel part** ([plan](p6-parallel-execution-plan.md), proposed) starts after P15's M2. RUNTIME_ABI 8 already keeps processes with `$display`, DPI-C, random numbers or `$finish` on the main thread in the default order when islands run in parallel (approved 2026-10-19); P5.2 and P5.3 keep that rule.
- **Side milestones, one at a time.** P10 M1 is done. Next is P8 M1, then P8 M1b, P8 M3, and then P9, whose precondition (pillar 1's frames) P4 has met. P13 M1 comes right after P8 M1 (approved), and P12 M1 after P8 M1 once P12 is approved; which of the two goes first is a decision. P12 M3 to M5 run beside P5. Each needs its plan approved first; the plans of P8, P9, P11, P12 and P14 are proposed and not approved.
- **What the side plans ask of P5,** each through the milestone named: P8 preparation 5a to 5e (P5.6); `vpiStop` as `$stop` for P9 (P5.6); the functional kinds of the coverage file for P10 M2b (P5.5); a heap, synchronization objects and random state that can be written out (P5.1, P5.3) and the rule for DPI-C state (P5.2), for P11; the functional kinds in P12's file (P5.5); for P15, observers of assertions, coverage and VPI that its region proof can see, so that a region falls back where they observe instead of for the whole run (P5.4 to P5.6); for P6, a UVM environment for its first measurement (P5.1).
- **Sister repositories.** kirimasim-uvm-tests lists associative arrays indexed by class handles under stage 2, while static storage makes them a need of stage 0 (an override with a reason, in that repository). kirimasim-tests has no simulation test that calls a method through a handle whose type is a type parameter, which the stage tables name as a candidate.

<a id="decisions"></a>

## 8. Decisions for the maintainer

"おすすめで" approves the item it answers and nothing else.

**Approved on 2026-12-02:** items 1 and 3 to 16, as recommended. The maintainer approved item 2 for external testing the next day.

| # | Decision | Recommended | Needed by |
| --- | --- | --- | --- |
| 1 | This plan as P5's breakdown, with its links in the roadmap, the README, the guide and the work order | Approve | Now |
| 2 | The licence of the pinned uvm-core, from its `LICENSE.txt` and `NOTICE.txt` | External test use approved on 2026-12-03. [Approval record](p5-uvm-bringup.md#the-pinned-library) | P5.0 |
| 3 | When the first blocker proposal starts | Right after P5.0's note and matrix land | P5.0 |
| 4 | Item 4 of the P5.0 proposal (one diagnostic per unsupported declaration) | Write its proposal now, with the two measurements | P5.0 |
| 5 | The share of the 145 checks ([section 6](#human-checks)) | The rule by chapter, with the rest spread evenly | P5.0 |
| 6 | Clocking blocks, programs and virtual interfaces placed in P5.4 | Approve | The P5.4 proposal |
| 7 | The bytecode pilot after checkpoint C, decided at P5.1's exit by the approved thresholds | Approve | P5.1 |
| 8 | Releases: 0.4.x at milestone exits, 0.5.0 at P5's exit | Approve | P5.1's exit |
| 9 | The fiber backend | Compare during P5.1; choose before P5.2's work item 5 | P5.2 |
| 10 | How DPI-C libraries are given | The standard's switches, shared libraries only | P5.2 |
| 11 | The constraint solver | Compare at the start of P5.3 (order amended 2026-12-02); choose before P5.3's work item 4. Z3 approved for the P5.2 prototype on 2026-12-02 ([comparison](p5-solver-comparison.md)) | P5.3 |
| 12 | sv-tests "as many as Verilator or more" as a P5 exit condition | Measure both counts in P5.0, then decide | P5's exit |
| 13 | cocotb in CI, and where its makefile and runner live | Keep the comparison runner in kirimasim. Linux and macOS Nightly use cocotb 2.1.0 and Icarus 13.0 and save the VM/native observations and individual run times | P5.6 |
| 14 | The static VPI objects in P5.6 or in P8 M2 | Whichever starts first | P5.6 or P8 M2 |
| 15 | The order of P13 M1 and P12 M1 after P8 M1 | P13 M1 first: its plan is approved and needs nothing more | After P8 M1 |
| 16 | The UVM workloads of PERFORMANCE 2 | Choose at P5.1's exit, with their licences checked | P5.1's exit |

<a id="work-order"></a>

## 9. First tasks for the coding agent

In this order; stop at each **Stop**. The rules of the [work order](../../HANDOFF.md) and of CLAUDE.md hold.

1. Baseline: pull `main`, read `gh run list` for the head, run the full `python3 tools/local_ci.py`, and report its summary.
2. P5.0 work items 2 to 5 (T2 of the work order). External test use of the pin was approved under decision 2.
3. P5.0 work item 6: the key for the count, and the table of section 6 filled with numbers. **Stop** for the approval of the share.
4. The proposal for item 4 of the P5.0 proposal, with its two measurements. **Stop.**
5. When the maintainer says: the proposal for the first blocker, an associative array indexed by a class handle (7.8.3, at `src/base/uvm_policy.svh:51:19`), with the rule, the one place and the matrix. **Stop.**
6. During P5.1: the inventory of the 59 CVA6 diagnostics (P5.4, work item 1) and the comparison of fiber backends (decision 9), each as a report. **Stop** after each.

## 10. Small items found on the way

- P1_SUPPORT's table says that virtual interfaces are unsupported, while the README points to an implemented subset in SIR_SPEC. To be reconciled when the P5.4 proposal describes virtual interfaces.
- TEST_SUITE ("Not confirmed") calls "as many as Verilator or more" a P5 passing condition, while PERFORMANCE 2 places that goal at P1 M6 (decision 12).
- kirimasim-uvm-tests now has 2817 tests; the P5.0 proposal, which read it at `ef8e125`, gave 2803.
- UNSPECIFIED_BEHAVIOR J6 gives the clause of `weak_reference` as not confirmed; IEEE 1800-2023 has it as 8.30, "Weak references". The row changes with P5.1's GC proposal.

## Approvals this note needs

The items of [section 8](#decisions): items 1 and 3 to 16 were approved on 2026-12-02, and item 2 was approved for external testing on 2026-12-03. Nothing under `docs/spec/` changes with this note; each specification of [section 5](#specs) changes through the proposal of its milestone.
