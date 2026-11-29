# P5.0 proposal: the inventory before minimal UVM

[日本語](p5-uvm-inventory-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-29. Base `33930e7d`. Status: **approved on 2026-11-29**: P5.0 as items 1 to 3 below, and the three checkpoints of P5.1 as defined below, with P5.1 exiting at checkpoint C. Not approved: item 4, which needs its own proposal, and fetching the library in the nightly workflow. The licence review by a person is still to be done and recorded in the bring-up note. This note implements nothing and changes nothing under `docs/spec/`, in `CLAUDE.md` or in the code. It answers the second request of the [review of the way forward from P4](p4-onward-review-2026-11-29.md#p5); P5.0 itself was approved on 2026-11-29 ([roadmap](p3-p7-roadmap-revision.md#amendments-2026-11-29)).

## Summary

- Most of the inventory that the review asked for exists already, in the sister repository [kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests), which the review had not read. P5.0 becomes smaller: link that work from this repository, record the pin, and add the three things that are still missing.
- Both open questions of the review now have answers from runs, given below. DPI-C is not needed before minimal UVM. kirimasim already makes SIR on demand, with one exception that decides where P5.1 starts.
- The first thing that stops every UVM test on kirimasim 0.3.0 is one declaration: an associative array indexed by a class handle.

## What exists in kirimasim-uvm-tests

Read at its commit `ef8e125` (2026-11-29).

| What | Where | Content |
| --- | --- | --- |
| The pinned library | `third_party/uvm.lock`, `tools/fetch_uvm.py` | Accellera UVM 2020.3.1 for IEEE 1800.2-2020: repository `accellera-official/uvm-core`, tag `2020.3.1`, commit `78c06547a2a0a29b3dc9dcafae62b75b2ff61544`, licence Apache-2.0, 326 files with a SHA-256 of their content. The library is fetched and checked, not committed |
| Bring-up stages | `docs/kirimasim-stages.md`, `coverage/kirimasim_stages.json`, `tools/kirimasim_stages.py` | Every one of the 2803 tests has a stage from 0 (uvm_pkg only) to 6 (register layer), and each stage has a short set: 31 tests in all |
| Language features per stage | The same document | For each stage, the SystemVerilog features it adds, the clause of 1800-2023, where the pinned library uses the feature, and tests of kirimasim-tests for it |
| A runner for kirimasim | `tools/run_kirimasim.py` | Runs a test as `kirimasim --timescale=1ns/1ps +incdir+<uvm>/src -D<macro>... <uvm>/src/uvm_pkg.sv <test>.sv` and judges it |
| The record for kirimasim 0.2.1 | `docs/results.md` | 99 expected rejections of illegal designs, 2628 unsupported, 76 failures; no simulation reaches its run-time checks; the unsupported type `uvm_object_wrapper` is named in 2567 cases |

## The review's two questions

### DPI-C before or after minimal UVM

**After; P5.1 keeps its place before P5.2.** The suite's ordinary runs define the library's own macro `UVM_NO_DPI` (`tools/uvm_common.py`), and with it 2239 run-time tests match on Verilator 5.054 with the pinned library (`docs/results.md`). So the pinned library compiles and runs with its use of DPI-C switched off. What that mode gives up is stated there too: the library reads `+UVM_TESTNAME` itself, matches names with globs instead of regular expressions, and does not check component names. The 61 tests that need DPI-C stay for P5.2.

Checked here too: `kirimasim parse` of 0.3.0 accepts `uvm_pkg.sv` with `-DUVM_NO_DPI` and the stage 0 test, with exit code 0.

### Unsupported constructs that a test never reaches

**kirimasim makes SIR on demand, except for static storage.** Ten probes written for this proposal, each one package and one module, were run on kirimasim 0.3.0. The unsupported construct in each is one that 0.3.0 reports, an associative array indexed by a class handle or a use of constraints.

| Probe | Where the unsupported construct is | Result |
| --- | --- | --- |
| v1 | A property of a class that nothing uses | Runs, exit 0 |
| v2 | A property of a class used only inside a method that is never called | Runs |
| v3 | A property of a class that is constructed | Exit 2, unsupported |
| v4 | A `rand` property and a constraint block in a constructed class, with no call of `randomize` | Runs |
| v5 | A call of `randomize()` inside a method that is never called | Runs |
| v6 | A property of a class that nothing uses, which also has a static property of its own class type | Exit 2, unsupported |
| v7 | As v6, but the static property is an `int` | Runs |
| v8 | As v6, but with a static function and no static property | Runs |
| v9 | A local variable of a method that is never called, in a class with a static `int` | Runs |
| v10 | A property of a class that nothing uses, derived from a class with a static `int` | Runs |

So a class or a method that nothing reaches costs nothing (v1, v2, v5, v9), and a constraint that is never solved costs nothing (v4). What is always lowered is static storage: every static variable exists from time zero, and a static variable whose type is a class handle brings in the properties of that class (v6). Whether this continues through the types of those properties was not measured.

This is why the stage 0 test stops. It imports `uvm_pkg` and creates no object, but the library holds its singletons in static handles, and the run ends with one diagnostic:

```text
src/base/uvm_policy.svh:51:19: error: unsupported: variable of type
'uvm_pkg::uvm_object$[uvm_pkg::uvm_object_wrapper]' (not implemented yet)
```

That declaration is an associative array of object handles indexed by a class handle (1800-2023 7.8.3). The stage table lists this feature under stage 2, by where the library uses it; static reach makes it a need of stage 0. The 0.2.1 record names the same key type in its 2567 cases.

**The consequence for the review's second option.** A rule that lets an unsupported construct end the run only when it is executed is not needed for method bodies: they are lowered on demand already. It would not help with declarations either, since static storage must exist before anything runs. No change of CLI.md or SIR_SPEC is proposed.

**Conditions of these runs.** kirimasim 0.3.0 at commit `b1ad0cb96a40`, built with GNU 13.3.0 on Linux x86-64, with `--timescale=1ns/1ps -DUVM_NO_DPI` for the library. That is the release commit, 51 commits before the base of this note; the runs are to be repeated at the base when P5.0 is carried out. The [record](../measurements/2026-11-29/uvm-static-reach-probes.json) holds the source of every probe, each exit code and diagnostic, and the identity of the executable; item 3 below turns the probes into tests.

## What is still missing

1. **The link and the pin, in this repository.** A short note `docs/notes/p5-uvm-bringup.md` names the pinned library by the fields of the lock file above, links the stages and their short sets, and says how the suite is run against a build of kirimasim. The licence review that the roadmap asks for P5.1 is recorded there: a person confirms Apache-2.0 from the library's `LICENSE.txt` and `NOTICE.txt` at the pinned commit. kirimasim does not bundle or link the library, so `THIRD_PARTY_NOTICES.md` does not change; if the library is ever committed, that changes and needs approval.
2. **A ledger of blockers by stage, kept current.** For each stage, the first diagnostic that its short set meets on the current `main`, with the mechanism, the clause and the matrix test that covers it. It starts with the row above. A row is replaced when its blocker is fixed, and the row it replaces moves to a history list, so the ledger shows both where bring-up stands and what it took.
3. **A matrix for what static storage reaches.** The ten probes become a generated matrix in `tests/suite/` (place of the construct × what reaches it × kind of static member), written anew, so that the on-demand behaviour measured above is a tested property and not an accident. This is the one change to the tests that P5.0 proposes.
4. **More than one diagnostic per run, for declarations.** `Lowerer::unsupported` reports and throws. Each procedure catches that and lowering goes on, so one run can report unsupported constructs of several procedures. Declarations are different: in `front::compile` the comment at the outer catch says that declaration discovery can stop before any procedure owns a catch, and then the run reports one diagnostic and ends. With the library, each run therefore shows one blocker. If each declaration is made a unit of recovery, as each procedure is, one run lists every unsupported declaration that static storage reaches, and the ledger of item 2 can show the whole depth of stage 0 at once. The run still ends with code 2, and nothing unsupported is accepted.

   This is a change of `src/front/`, so it is proposed separately, with two things measured first: how many existing tests would get further lines on standard error (their `.stderr` expectations are existing expected values, and a change of them goes in a commit of its own), and how many distinct declarations the library then reports.

## P5.1's three checkpoints

The roadmap gives P5.1 three checkpoints. The proposal is to define each by tests that exist in the suite's short sets, which were written anew for kirimasim from the standard; no test is copied from the library or from another project.

| Checkpoint | Tests (`tests/` of kirimasim-uvm-tests) | Passes when |
| --- | --- | --- |
| A. Static initialization reaches `run_test` | Stage 0: `u01/test_uvm_pkg_import_only_reaches_package_items`. Stage 1: `u13/test_test_argument_selection_creates_the_registered_test_under_the_implicit_root` | Both match their expected output at seeds 1 and 73 |
| B. The phases run and an objection ends the test | The rest of the stage 1 short set: `u09/test_common_phases_before_run_stay_at_zero_and_run_end_shares_the_final_time`, `u13/test_component_run_phase_return_does_not_end_an_objection_held_phase`, `u06/test_report_server_counts_severity_and_id`, `u05/test_object_rename_updates_identity` | All four match at both seeds |
| C. One transaction passes through a FIFO or an analysis port | From the stage 5 short set: `u12/test_blocking_put_port_forwards_values_to_fifo`, `u12/test_tlm_fifo_blocking_get_waits_until_put`, `u12/test_tlm_analysis_fifo_write_preserves_arrival_order` | All three match at both seeds; the roadmap's measurements for P5.1 (elaboration time, peak RSS, time per transaction on a fixed seed) are taken on one of them |

Stages 2 to 4 (factory, config_db, sequences) lie between B and C in the stage order. Checkpoint C does not wait for their short sets: the three tests are run as they are, and what they need from those stages shows as blockers in the ledger. P5.1 exits at C (decided on 2026-11-29): that is what the roadmap's definition of P5.1 asks for. The short sets of stages 2 to 4 are tracked in the ledger and are not a condition of P5.1; a wider exit can still be proposed with P5.1.

These runs use the suite's runner against a local build, outside kirimasim's CI. Running them in kirimasim's nightly workflow would fetch the library there, which is a new tool for the project's tests and needs approval first.

## Order of P5.1 to P5.6

Nothing found here changes the approved order. Two notes for the proposals that follow:

- Stage 4's sequence macros use `randomize() with`, which is P5.3. Until then, sequence tests that randomize stay blockers in the ledger; tests that send directed items do not need the solver.
- The register layer (stage 6, 963 tests) holds the largest part of the suite and is outside P5.1.

## Approvals this proposal needs

Decided on 2026-11-29: item 1 is approved. The note of item 2 is to be written, and its licence review waits for a person. Items 3 and 4 are not approved.

1. This proposal: P5.0 as items 1 to 3, and the definition of the three checkpoints by the tests named.
2. The note `docs/notes/p5-uvm-bringup.md` with the pin, and the licence review by a person recorded in it.
3. Item 4, by a proposal of its own, after its two measurements.
4. Fetching the library in kirimasim's nightly workflow, if that is wanted.
