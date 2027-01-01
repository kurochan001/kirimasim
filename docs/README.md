# kirimasim Documentation Guide

[日本語](README.ja.md) · The English version is authoritative when the versions differ.

[Open-source tools and approved uses](OPEN_SOURCE_TOOLS.md)

P1 was judged complete on November 15 at `241e6aaf`. Version 0.7.6 defaults to the tier 1 four-state VM. Use `--tier=native` to run eligible RTL as generated C++.
P2 completed SIR v1 and the shared runtime boundary. P3 met both Ibex/CoreMark targets in 0.3.0. P4, complete in 0.4.0, runs generated C++ and the VM across waits and fuses eligible static islands. P5, complete in 0.5.0, adds UVM, DPI-C, constrained randomization, concurrent assertions, functional coverage and the VPI that cocotb uses. P6, complete in 0.6.0, adds `trireg` nets, module paths with pulse control, timing checks with negative limits, VPI for paths and checks, and `$sdf_annotate`. 0.6.1 adds `kirimasim lib-create`, which makes a DPI-C library of a design for SystemVerilog hosts, from P6's embedding plan. [Embedding plan](notes/p6-embedding-plan.md) · [P6 acceptance record](notes/p6-acceptance-execution.md) · [P5 exit record](notes/p5-exit.md) · [P4 exit record](notes/p4-exit.md) · [P3 exit measurements](BENCHMARKS.md#p3-performance-targets) · [Release validation](VALIDATION.md) · [P2 exit checks](notes/p2-runtime-review.md) · [P1 exit report](notes/p1-m8-report.md) · [Release changes](../CHANGELOG.md)

For 0.7.6, see [installation](USER_MANUAL.md#build-and-version), [design inspection](USER_MANUAL.md#inspect-the-hierarchy), [simulation threads](FAQ.md#does-it-use-more-than-one-thread) and [code coverage](USER_MANUAL.md#code-coverage). Follow [P7 validation](notes/p7-exit.md) and the [unreleased changes on main](../CHANGELOG.md#unreleased) separately.


For the fixed 188 probes, the November 19 slang update brought the dense UDP case into the evaluated set. The dev run evaluated 187 probes with zero required gaps. Only `real_net` was excluded. [Probe comparison](measurements/2026-11-19/slang-e81bcd25-probes.json)

**New in 0.7.6**

| Change | Where to read |
| --- | --- |
| Combine coverage from several runs | [Merge coverage](USER_MANUAL.md#merge-coverage) |
| Locate errors by source position | [Simulation results](USER_MANUAL.md#interpret-exit-codes) |
| Faster test benches | [Performance changes](SPEEDUPS.md#from-075-to-076) |
| Include search order and modport imports | [Changelog](../CHANGELOG.md) |

New in 0.7.5:

| Change | Where to read |
| --- | --- |
| `randomize()` under constraints takes 100 to 1,600 times fewer instructions | [Random values](SPEEDUPS.md#random-values) |
| Functions and arrays in constraints, random arrays and structures | [RANDOMIZE_SPEC](spec/RANDOMIZE_SPEC.md) |
| Any event control as the clock of a property, and elements of queues in properties | [Feature list](P1_FEATURES.md#clocks-of-concurrent-properties), [ASSERTION_COVERAGE_SPEC](spec/ASSERTION_COVERAGE_SPEC.md) |
| Structures as DPI-C arguments | [RUNTIME_ABI](spec/RUNTIME_ABI.md) |
| Everything else, with the bugs fixed | [Changelog](../CHANGELOG.md) |

New in 0.7.4:

| Change | Where to read |
| --- | --- |
| Native runs are several times faster | [How kirimasim became faster](SPEEDUPS.md), [exit record of P15](notes/p15-exit.md) |
| Assertions on any clock, on several clocks and in procedures, and checkers | [Feature list](P1_FEATURES.md#clocks-of-concurrent-properties), [exit record of P16](notes/p16-exit.md) |
| Statements, types, classes, assertions and connections of a design in VPI | [VPI specification](spec/VPI_SPEC.md) |
| Graphs of modules from `inspect --schematic` | [Inspection model](spec/INTROSPECTION_SPEC.md) |
| Everything else | [Changelog](../CHANGELOG.md) |

New in 0.7.3:

| Change | Where to read |
| --- | --- |
| The macOS archive's executable is built with a profile and ThinLTO | [Measurements](notes/release-pgo-proposal.md), [building the same](DEVELOPMENT.md#prepare-a-development-checkout) |
| `-G<name>=<value>` for the parameters of the top modules | [Override a parameter](USER_MANUAL.md#override-a-parameter-of-the-top-module) |
| Everything else | [Changelog](../CHANGELOG.md) |

New in 0.7.2:

| Change | Where to read |
| --- | --- |
| Native combinational logic takes 35% fewer host instructions on Ibex | [How a static island runs](ARCHITECTURE.md#static-islands), [measurements](BENCHMARKS.md#ibex-2026-12-23) |
| `fused_evals` in `--report-tier` | [Read the tier report](USER_MANUAL.md#read-the-tier-report) |
| `always @*` runs in dependency order | [If a result changed](USER_MANUAL.md#always-star-order) |
| Array access from VPI | [Plugin example](USER_MANUAL.md#read-an-array-from-a-vpi-plugin) |
| `--logfile` | [Collect output](USER_MANUAL.md#collect-output-and-statistics) |
| Everything else | [Changelog](../CHANGELOG.md) |

Choose a document by the task you want to complete. A planned interface is not
necessarily implemented. Save the executable's `--version` output when reproducing
results. Start with the [FAQ](FAQ.md) or [Glossary](GLOSSARY.md), then use
[P1 Features](P1_FEATURES.md) for runnable examples.

Use the question to choose the source of information:

| Question | Start here | What to check |
| --- | --- | --- |
| How do I build, run or investigate a design? | [User Manual](USER_MANUAL.md), [Debugging](DEBUGGING.md) | Commands, inputs and the failing stage |
| Which source forms execute today? | [P1 Support](P1_SUPPORT.md) | Type, storage, selection and context limits |
| Which command-line options are available? | [Reference Manual](REFERENCE_MANUAL.md) | Accepted syntax, defaults and unimplemented interfaces |
| What behavior has been agreed? | [Detailed specifications](spec/) | Approval status and effective amendments |
| What did a particular run establish? | [Validation](VALIDATION.md), [recorded counts](VALIDATION_COUNTS.md) | Revision, date, population and reference version |
| How large is the project? | [Project size](PROJECT_SIZE.md) | Counts at `8ebbc67a0c9c` and how to reproduce them |
| Has a proposal been implemented? | [Notes](notes/) and the linked support inventory | Distinguish proposed, approved and implemented states |
| Which revisions of the related repositories go together? | [Revisions run together](COMPATIBILITY.md) | The commit or tag each repository last ran with |

## Start using kirimasim

- **Read common questions:** [FAQ](FAQ.md), including current limitations,
  supported interfaces and how to contribute.
- **Look up a term:** [Glossary](GLOSSARY.md), covering architecture,
  values, scheduling and testing.
- **Build and run a first design:** [User Manual](USER_MANUAL.md).
  It covers prerequisites, a counter example, inputs, VCD, limits and
  troubleshooting. The runnable sources are in
  [examples/user_manual](examples/user_manual/).
- **Move an existing simulator command:** [Porting Guide](PORTING.md).
  It explains input options, compile/run workflows, output comparison and
  restrictions when coming from Icarus Verilog, Verilator or Lyra.
- **Look up an option or exit code:** [Reference Manual](REFERENCE_MANUAL.md).
  It includes accepted syntax, defaults, runtime behavior, system-task
  families and unimplemented interfaces.
- **Find a language example:** [P1 Features](P1_FEATURES.md).
  Its examples include original source, commands, expected design output
  and feature-specific restrictions.

Suggested first reading: User Manual → Porting Guide if needed → Reference
Manual for individual questions.

## Check whether a design can run

- **Reproduce and interpret a validation result:** [Validation Guide](VALIDATION.md).
  It distinguishes local CI, reference comparisons, external populations,
  feature probes, negative controls and performance evidence.
- [P1 Support](P1_SUPPORT.md) is the implemented-feature inventory. Check the
  exact source form, type, storage lifetime and execution context; a
  frontend-accepted construct may still lack executable support.
- [P1 Scope](spec/P1_SCOPE.md) defines the required coverage target.
  It is a completion requirement, not a claim that the target has been met.
- [P1 criteria audit, 2026-10-28](history/P1_CRITERIA_GAPS_2026-10-28.md) records a
  dated assessment of remaining work.
- [Combination gaps, 2026-10-30](history/P1_COMBINATION_GAPS_2026-10-30.md) records
  34 original probes of event, ref, aggregate, scheduled-assignment, streaming
  and I/O combinations.
- [P1 completion priorities, 2026-10-31](history/P1_PRIORITIES_2026-10-31.md) orders
  the remaining work by the one open exit criterion and records the
  maintainer's decisions.
- [Icarus comparison](notes/icarus-13-comparison.md) and
  [P1 progress](notes/p1-icarus-progress.md) retain measured versions,
  bounded test populations, gaps and earlier checkpoints. Their results
  apply to the recorded inputs and revisions.
- [Recorded validation counts](VALIDATION_COUNTS.md) separates the repository test counts
  from external measurements, with each date and reference build retained.
- [Status history](STATUS_HISTORY.md) keeps the dated checkpoints, probe
  counts and validation records that the README listed earlier; the README
  itself gives the current status.
- [How kirimasim became faster](SPEEDUPS.md) lists each step for speed: what
  cost time, what changed, the gain and the version.
- [Performance measurements](BENCHMARKS.md) explains the measured designs,
  machines, dates and reproduction commands. Operation counts and elapsed
  time answer different questions.
- [Project size](PROJECT_SIZE.md) records the lines of the sources by
  library, of the tests, tools and documents, and the history, at a dated
  commit, with the command that counts them.

For a failure, start with the User Manual's
[troubleshooting section](USER_MANUAL.md#troubleshoot-a-design), then reduce
the source with the [Debugging Guide](DEBUGGING.md) and check the support inventory.
The debugging guide includes SIR inspection and intentionally failing examples.
The repository's
[issue forms](../.github/ISSUE_TEMPLATE/) identify the information to report.

## Develop and maintain kirimasim

The [P3–P7 roadmap](notes/p3-p7-roadmap-revision.md) records the phases and mixed VM/native tests. The [P7 exit criteria](notes/p7-exit-proposal.md) and [exit record](notes/p7-exit.md) describe the checks for 0.7.0.
The [P5 plan](notes/p5-plan.md) (written on 2026-12-02, the day P5 started, and approved the same day) breaks P5 into work items for each milestone, from the UVM inventory (P5.0) to the remaining VPI, with the specifications to write, the decisions the maintainer takes and the 145 human checks still outstanding after P6.

- [P8](notes/p8-design-introspection-plan.md) is approved. M1 shipped `kirimasim inspect` in 0.6.2. The saved database is planned for M1b. [Preparation for P8](notes/p8-preparation.md) includes the G9 name check.
- [P10](notes/p10-regression-outputs-plan.md) implements the result file (M1) and coverage output (M2a and M2b) for [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress). M3 remains proposed.
- The [P12 plan](notes/p12-code-coverage-plan.md) was approved on 2026-12-13. Version 0.6.2 includes line, branch and toggle coverage. Expression and FSM coverage came with 0.7.1, and assertion coverage with 0.7.4.
- [Surfer integration (P13)](notes/p13-waveform-viewer-plan.md) is an approved plan. [Assertions and language features (P16)](notes/p16-assertions-language-plan.md) are complete: the [exit record](notes/p16-exit.md) gives the counts of tests, the cost and what stays unsupported.
- The [object model of VPI](notes/vpi-object-model-proposal.md) was approved on 2026-12-24. Its table lists the parts that are done, with their results.
- The [plan to reduce the Unsupported results](notes/unsupported-reduction-plan.md) of kirimasim-tests gives the order of the missing forms, with the new phase P17. The [proposal of its first milestone, M1](notes/p17-m1-proposal.md), was approved and done on 2026-12-20. The [proposal of M2](notes/p17-m2-proposal.md), unpacked array concatenation, was approved and done the same day. The [proposal of M3](notes/p17-m3-proposal.md), assignment patterns as targets, was approved and done the same day. The [proposal of M4](notes/p17-m4-proposal.md), bit-stream casts of unpacked types, was approved and done the same day. The [proposal of M5](notes/p17-m5-proposal.md), whole arrays everywhere and the single forms that are left, was approved and done the same day.
- [Features where other simulators are ahead](notes/feature-gaps.md) compares 0.7.2 with Icarus Verilog, Verilator, Lyra and Xezim on 2026-12-24, with the approved order of work and an [update for 0.7.6](notes/feature-gaps.md#update-0-7-6). Its first steps are the proposals of the [forms that stop UVM tests](notes/uvm-library-forms-proposal.md) and of an [option that overrides a parameter](notes/parameter-override-proposal.md).
- [Finding the bugs between mechanisms](notes/composition-proposal.md) was approved on 2026-12-20: random programs compared every night, signs that stop the work on single faults, and the missing targets of assignments as one step.
  - [Follow-up work](notes/composition-proposal.md#follow-up-work) covers random testing, design review, step T part 2 and `$cast` to enums.
- [VS Code debugging (P14)](notes/p14-integrated-debug-plan.md) was approved on 2026-12-23. The [proposal of its first milestone, M0](notes/p14-m0-proposal.md), measures schematics before anything is built on them, and was approved the same day. See its [results](notes/p14-m0-measurements.md). The [proposal of M1](notes/p14-m1-proposal.md), schematics of single modules, was approved on 2026-12-24. M1 is complete since 2026-12-26. See its [results](notes/p14-m1-measurements.md).
- [Python simulation control (P9)](notes/p9-simulation-control-plan.md) and [checkpoints (P11)](notes/p11-checkpoint-triage-plan.md) remain proposals.

The [SPI transfer test](notes/p7-uvm-workloads.md#rerun-2026-12-11) passed five comparisons each for MOSI and MISO after support for `$countones` in constraints. The SPI tests also led to [faster reference scanning](https://github.com/kurochan001/kirimasim/commit/c6069a4357c905048d8514a5a2cb1bc921a36f9b) and a [coverage output fix for large designs](https://github.com/kurochan001/kirimasim/commit/0e6d4da2f79310546eb9ac5f0339f830dbd56787). The [P7 baseline](notes/p7-uvm-baseline.md) explains W1–W5. The [benchmark results](BENCHMARKS.md#p7-spi-avip) cover all five changes, including the cost of saving and reusing SIR.

The [proposal to run test benches in native code](notes/native-testbench-proposal.md) shows where a first look found their time. Its measurement, M0 of phase P18, [is done](notes/native-testbench-m0-measurements.md): most of the time was not in the interpreter, so the kernel and the interpreter were made faster first. It recommends more of this before generated code. The later milestones are not approved.

The [P19 proposal](notes/p19-simd-plan.md) covers SIMD operations and change detection within one signal, independently of the move to C++26. M0 starts by measuring the current implementation.

The [P15 plan](notes/p15-fewer-events-plan.md) targets synchronous RTL. Its [exit record](notes/p15-exit.md) gives the results, the cost and what stays open. See also the [M0 measurements](notes/p15-m0-measurements.md), the [implementation](notes/p15-fewer-events-plan.md#implementation), and the analysis of [why two-state runs are slower than Verilator](notes/two-state-verilator-gap.md), with proposals that are not approved yet. A [count of what formal proofs could save](notes/proven-facts-census-proposal.md) was approved on 2026-12-28 and has not started. The [M5 report](measurements/2026-12-19/p7-exit/README.md) measures CVA6 scaling and independent test throughput.

The [P6 plan for switch-level modeling, module paths and timing checks](notes/p6-timing-plan.md) (written and approved on 2026-12-05) covers the part of P6 that does not wait: gate-level netlists with the paths, pulse controls and timing checks of their cell libraries, and charge storage. The [P6 plan for embedding](notes/p6-embedding-plan.md) (written and approved on 2026-12-06) gives `lib-create`: a part of a design compiled into a library that another simulator calls through DPI-C, under a generated wrapper with four-state ports. A [review of the way forward from P4](notes/p4-onward-review-2026-11-29.md) (approved 2026-11-29) looks at P4–P11 together: where the remaining speed factor is, the order of work and approvals, and gaps between the plans. Three proposals follow from it, approved on 2026-11-29: [four censuses of regions](notes/p4-region-censuses-proposal.md) for P4, the [inventory before minimal UVM](notes/p5-uvm-inventory-proposal.md) for P5.0, and the [result file](notes/p10-m1-proposal.md) for P10 M1.

Read [CONTRIBUTING](../CONTRIBUTING.md) for participation and review rules,
then the [Development Guide](DEVELOPMENT.md) for a worked source-to-kernel
trace and a feature implementation workflow. The
[Architecture](ARCHITECTURE.md) describes the library boundaries, dependency
directions and shared execution model. Repository-specific agent rules are
in [CLAUDE.md](../CLAUDE.md). The work order for the coding agent that continues
from 2026-11-29 is [HANDOFF.md](../HANDOFF.md).

Detailed contracts are grouped by the boundary being changed:

- **Language values and scheduling:** [Value Semantics](spec/VALUE_SEMANTICS.md),
  [Scheduler](spec/SCHEDULER_SPEC.md) and
  [Unspecified Behavior](spec/UNSPECIFIED_BEHAVIOR.md).
- **Intermediate representation and runtime:** [SIR](spec/SIR_SPEC.md) and
  [Runtime ABI](spec/RUNTIME_ABI.md).
- **User-facing services:** [CLI](spec/CLI.md),
  [System Tasks](spec/SYSTEM_TASKS.md) and [Waveform](spec/WAVEFORM.md).
- **Validation:** [Test Suite](spec/TEST_SUITE.md),
  [Performance](spec/PERFORMANCE.md),
  [PerfCount maintenance](../tests/perf_counts/README.md) and
  [oracle audit](review/oracle_audit.md).
- **Execution and interfaces:** [Design Inspection](spec/INTROSPECTION_SPEC.md), [Code Generation](spec/CODEGEN_SPEC.md),
  [Randomization](spec/RANDOMIZE_SPEC.md),
  [Assertions and Coverage](spec/ASSERTION_COVERAGE_SPEC.md),
  [Library Export](spec/LIB_EXPORT_SPEC.md) and [VPI](spec/VPI_SPEC.md).
  Consult implementation status before using an interface from these plans.

## Read evidence and proposals

Approval fixes the intended contract rather than proving executable support; the
[document-status FAQ](FAQ.md#document-states) explains proposed, approved, implemented
and validated records.

[notes/](notes/) contains proposals, approval records, implementation notes
and investigation reports. A proposal's status and its link to the adopted
specification matter; its filename alone does not establish approval or
implementation. [measurements/](measurements/) holds dated raw evidence.
Follow the corresponding note for the source revision, options, comparison
versions and interpretation.

Use the current support inventory for available behavior, the detailed
specification for the agreed contract, and measurement records for what a
particular run established. Report a discrepancy between them rather than
silently treating a historical observation as the current contract.
The [phase mapping](notes/phase-renumbering.md) explains older phase labels.

## Project policies and documentation maintenance

[CHANGELOG](../CHANGELOG.md) records user-visible behavior changes.
[Security](../SECURITY.md), [Code of Conduct](../CODE_OF_CONDUCT.md),
[AI Policy](spec/AI_POLICY.md) and the [license](../LICENSE) cover the
corresponding project policies.

Maintain complete English and Japanese versions of all public prose documents,
including CHANGELOG, dated audits and public report drafts. Use `X.md` and
`X.ja.md`, with reciprocal language links; translate tables, examples, footnotes
and reproduction instructions as well as the main text. Public issue forms
provide both languages in the same form. Private untracked handoffs/drafts are
outside this set. Code identifiers, raw diagnostic/output evidence and data
schemas stay verbatim; explain them in both languages. Canonical legal texts
remain unchanged, with clearly identified reference translations.

Keep the README focused on current implemented behavior, limits and build/run
entry points. Move chronology and superseded measurements to bilingual history,
with their original revisions and dates. Keep the generator's current README
summary and [dated records](VALIDATION_COUNTS.md) synchronized through
`tools/readme_counts.py`; do not relabel an old measurement as current.

Maintain English and Japanese documents together. Link to the authoritative
feature inventory or contract instead of copying its full tables into each
guide. Keep measurement dates and version identifiers attached to evidence.
When a fact is unconfirmed, state that and explain how to verify it. Record
user-facing source or option changes in the relevant manuals; retain older
measurement records with their original scope.

## Recent execution records

- [P7 checks on main and 0.6.2 release verification](VALIDATION.md#p7-checks)
- [SPI UVM performance and coverage cost](BENCHMARKS.md#p7-g6)

### Earlier feature checks

- [Simple state-dependent specify paths](notes/specify-state-execution.md): scalar `if`/`ifnone`, with 322 original inputs and separate reference differences.
- The [whole-net VPI note](notes/vpi-net-write-execution.md) covers the original point-net deposits and registered-net force/release. See [delay modes and net bits](spec/VPI_SPEC.md#values-delay-modes-and-scheduled-events-p56-slice-2) for immediate and delayed deposits on writable nets and individual bits.
- [Explicitly clocked class bodies](notes/class-clocked-execution.md): property operations and method calls under ordinary signal triggers.
- [Native FST](notes/fst-execution.md): binary output through `--wave=<file>.fst`, with decoded-value tests; viewer interoperability and performance remain unconfirmed.

- [Wildcard function dependencies](notes/wildcard-function-dependencies.md): argument-only triggers, internal container reads and preserved event/object boundaries.

These notes identify approval, implementation and validation checkpoints separately.
The [published main record](notes/main-integration-2026-11-04.md) records their integration;
finite input coverage does not establish full P1 completion.
