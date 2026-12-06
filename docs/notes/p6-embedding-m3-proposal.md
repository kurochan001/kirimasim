# P6 embedding M3: proposal

[日本語](p6-embedding-m3-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-07. Status: approved the same day under the maintainer's standing approval of the recommended options, recorded with the commit that adds this note. M3 of the [embedding plan](p6-embedding-plan.md) (in P7) runs the matrix of LIB_EXPORT_SPEC 7 with another host: Verilator 5.054, and Icarus 13.0 if [M0](p6-embedding-m0.md) found that it can be one. M0 found that it cannot: Icarus 13.0 has no DPI-C. [Execution record](p6-embedding-m3-execution.md).

## What a probe shows

On macOS, 2026-12-07, with Verilator 5.054 from Homebrew and kirimasim at `bbf0e013`, the designs, testbenches and libraries of the M2 matrix ([record](p6-embedding-m2-execution.md)) were built with Verilator, directly and with W:

- **Building.** `verilator --binary --timing -Wno-lint -Wno-style --top-module tb tb.sv <dir>/<name>.sv -LDFLAGS "<dir>/lib<name>.dylib -Wl,-rpath,<dir>"` builds H with W and the shared library, and the program loads it.
- **The four clock forms,** both state modes and both tiers inside: 16 rows print what Verilator's direct runs print, line for line, with the same exit codes. W without a time unit takes Verilator's default, as the top does in its direct run.
- **The ends.** First, M ran its final procedures in the call in which it ended. Verilator's `$stop` and `$fatal` end without final procedures, as its direct runs show, so the wrapped runs printed M's final lines where the direct runs print none. The M2 matrix, given final blocks in H, showed the same fault on kirimasim: M's final procedures ran before H's, where rule 10 runs them in W's `final` block. `bbf0e013` fixed it, and the lines of H and M now come in the order of the direct runs on Verilator too. Two differences remain, and neither can be removed. Verilator writes its own lines for the end that W asks for (`- <file>:<line>: Verilog $finish`, `%Error: <file>:<line>: Verilog $stop`, `[<time>] %Fatal: …`), naming W's position, and for `$fatal` W's message. M writes its own message of the end in kirimasim's form on standard error (SYSTEM_TASKS 10).
- **Parameters.** Verilator 5.054 reports a `$fatal` in a generate condition as the warning `USERFATAL`. That warning ends elaboration unless warnings are made non-fatal (`-Wno-fatal`) or `USERFATAL` is turned off.
  - With Verilator's defaults, W refuses another value, real, string or bits with its message. `type(F) == type(real)` and the string checks work.
  - W accepts the override `#(.N(3'd4))` of a parameter `N = 4`, whose type comes from its value. On Verilator 5.054, N keeps the type of its default, 32 bits signed, with the value 4, in the direct run as well. kirimasim follows 6.20.2 and gives N 3 bits unsigned.
  - So on Verilator the top sees what the library was made with, and the run is equal to the direct run. Why Verilator does this was not investigated, and it is not reported.

## Proposal 1: the matrix on Verilator

`tests/embed/run_wrapper_matrix.py --host=verilator --verilator=<executable>` runs the M2 matrix with Verilator as H, in place of both tiers of kirimasim. The libraries are the same: both state modes and both tiers inside. Each row compares Verilator's direct run with its run of W and the library:

- The lines that H and M print, in order, and the exit code are the same, as in M2.
- Verilator's statistics are set aside. Its lines of an end are compared by their kind (`$finish`, `$stop`, `%Fatal`, `Aborting`), not their text, as their text names W's position (proposal 2).
- After `$fatal` in M, M's message and W's must both be there.
- **Parameters, on every host:** W refuses exactly the overrides that show the top other parameters, in the direct run on that host, than it shows with none. The design prints the value, width and signedness of N beside the other parameters.
  - On kirimasim, the table of M2 must agree with this rule.
  - On Verilator, a refusal is a build that fails with W's message.

CTest runs it as `embed/wrapper_matrix_verilator` where CMake finds `verilator`. The test exits with 77, CTest's skip, when Verilator is not there. In a build with sanitizers, the libraries carry the sanitizers' runtimes; a Verilator program built without them loaded an ASan library of the counter on macOS (2026-12-07).

## Proposal 2: amend LIB_EXPORT_SPEC and UNSPECIFIED_BEHAVIOR

- **Rule 6** gains: "M's held Postponed region and final procedures wait for the end of rule 10, so they run when and if the top's would in a direct run on H." This is what `bbf0e013` implements. The Postponed region of the time slot in which M ended does not run, as after `$finish` in a direct run.
- **Section 2** gains a note: the checks are elaboration severity tasks (20.10.1). A host that reports them as warnings refuses a value only while those warnings end its elaboration (Verilator 5.054: `USERFATAL`).
- **Section 6 and UNSPECIFIED_BEHAVIOR gain M14:** when M ends the run, H writes its own lines for that end in its own form, naming W's position, and M writes its message in kirimasim's form. What H's end then does is H's, as for the top in a direct run on H: for example, whether final procedures run after `$stop` or `$fatal`.
- **The state of M8 to M12** in UNSPECIFIED_BEHAVIOR moves from "not implemented yet" to what implements each:
  - M8: M1's two groups and M2's W.
  - M9: W's process, which wakes on each change of an input; no test yet has a loop through the boundary.
  - M10: M1.
  - M11: M2's W, whose outputs are variables.
  - M12: M1's entries for a two-state library, and the host's DPI-C on a two-state host. The Verilator rows show the latter.

## Proposal 3: M3's steps

1. The matrix on Verilator, on the maintainer's macOS machine, with the amendments of proposal 2.
2. The same on Linux, on the maintainer's Linux machine or in CI (step 3). Not confirmed: whether a Linux machine of the maintainer has Verilator 5.054.
3. CI, as M0's approval item 5 set it: the time of a Homebrew install of Verilator measured in one run on a macOS runner, from a workflow that runs only when started by hand, and then the decision whether CI runs the test. That run installs a tool on a runner once, as that approval allows; the decision comes back to the maintainer.

M3 ends when the matrix passes on Verilator on macOS and Linux, and the CI decision is made.

## Not confirmed

- Verilator versions other than 5.054.
- Whether Verilator's handling of the width override above is intended. It is not investigated (its source is not read) and not reported.

## Approvals this note needs

1. Proposal 1: the matrix on Verilator, with the rule for parameters on every host (recommended).
2. Proposal 2: the amendments of rule 6, section 2, section 6 (M14), and the state of M8 to M12 (recommended).
3. Proposal 3: the steps, and the run on a macOS runner of step 3 as M0's item 5 allows (recommended).
4. Starting M3 while M2's exit, the matrix in CI on Linux and macOS, waits for the release CI of 0.6.0 to free the runners. M3 changes nothing that M2's matrix checks on kirimasim (recommended).
