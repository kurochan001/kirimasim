# Documentation review of 2026-12-06: what is left

[日本語](doc-review-handoff-2026-12-06.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06, at commit `ae90751c`. Written at the maintainer's request by Claude Code (claude-opus-5-5), the session that reviewed the documentation changed since `0444094d`. No file under `src/`, `tests/` or `tools/` was changed by the review.

## What was done

| Commits | What | Approval |
| --- | --- | --- |
| `36040a8a`, `feeb2711`, `b90ec203`, `abc2f57c`, `56865c48` | The user documentation, the changelog, and the P5, P6 and SIR v1 notes: counts, links, claims that had gone stale | None needed |
| `e95ec951`, `38ba9ba9` | Corrections of `docs/spec/`: stale statements, missing rows and names, citations, and paragraphs filed under the wrong dated heading | `Approved-by` |
| `6da684b7` | The status lines of four P5 proposals now say approved and name the commits that took them into the specifications | `Approved-by` |
| `ae90751c` | The P6 timing plan places the window references in `tools/`, as the M2 and M3 proposals do | `Approved-by` |

## Held: the specification and the code disagree

Each item needs the maintainer's choice of side first. A change to `docs/spec/` then needs approval and `Approved-by`. A change to the code follows CLAUDE.md, "Decide meaning in one place": the rule, the one place, the other entries, and a matrix test. "Recommended" is the review's opinion, not a decision. Every result below was rerun by this session on 2026-12-06 with a dev build whose `src/` is that of `208bb03d`, unless it says otherwise.

### 1. Coverage options out of range end with code 3

- **The rule:** ASSERTION_COVERAGE_SPEC, "Sampling, arguments and options of P5.5": a negative `weight` is a run-time error, and an `at_least` below 1 is unsupported. CLI.md 5 keeps code 3 for faults of kirimasim itself.
- **What happens:** `g.option.weight = z - 1;` (with `int z = 0`) prints `internal error: … a negative coverage weight` and ends with code 3. `g.option.at_least = z;` prints `internal error: … unsupported: a coverage at_least below 1` and ends with code 3.
- **Where:** `src/vm/coverage_interpreter.inc`, `coverageCall`, the two messages above.
- **Recommended:** the code. The weight becomes a run-time error with exit code 2, and `at_least` an unsupported error at its place.

### 2. `$assertoff` naming a `restrict` property ends with code 3

- **The rule:** SIR_SPEC 5.12, the `$assertcontrol` syscall: a list item `"site"` takes `kNone` for an assertion without a site, as a `restrict` property is.
- **What happens:** `r1: restrict property (@(posedge clk) a);` with `initial $assertoff(0, r1);` prints `internal error: SIR verifier: … names a scope or assertion that is no row of its table` and ends with code 3. The front writes `kNone`, as the specification says; the verifier refuses it.
- **Where:** `src/sir/verify.cpp`, the check with that message.
- **Recommended:** the verifier.

### 3. Structure entries of associative arrays as `ref` actuals end with code 3

- **The rule:** SIR_SPEC, the `assoc.cell` paragraph, as corrected in `38ba9ba9`: unpacked-structure entries or their members as `ref` actuals stay unsupported. Writes to their members through a select run (checked).
- **What happens:** with `s_t aa[int]`, a call `set(aa[3])` to `task automatic set(ref s_t s)`, or `bump(aa[1].a)` to `task automatic bump(ref int x)`, prints `internal error: SIR verifier: … ref.make: ref result does not describe its target` and ends with code 3. A class-handle entry as a `ref` actual gives the unsupported error at its place, as it should.
- **Where:** the front's `ref.make` for an associative entry, and the verifier's check with that message.
- **Recommended:** the code: an unsupported error at the place, or the feature.

### 4. `object.ref` with indices

- **The rule:** SIR_SPEC, "P5.1 associative arrays with integral and string keys", `object.ref`, and [p5-associative-class-handles-proposal](p5-associative-class-handles-proposal.md): one integral index for each fixed dimension of the field.
- **What happens:** the verifier (`src/sir/classes.cpp`, the `object.ref` check) refuses a field with fixed dimensions and any operand after the receiver. Not rerun by this session; read in the code.
- **Recommended:** first check whether any construct needs a fixed-dimension field by reference. If none does, amend the specification to the verifier; if one does, the feature is missing.

### 5. `timing_violations` in the `--result` file

- **The rule:** CLI.md 2.8, the `reports` field: from P6 M3 it holds `timing_violations`, with no condition.
- **What happens:** `src/driver/result.cpp` writes it only when the design has timing checks (`Scheduler::timingChecksConfigured`). A run of a design without checks writes `reports` without it, and one with a `$setuphold` that is violated once writes `"timing_violations": 1`.
- **Recommended:** the specification: "from P6 M3, for a design with timing checks, `timing_violations`". Omitting the field keeps the files of other designs unchanged.

### 6. `kirima-constraint-unsupported` at run time

- **The rule:** RANDOMIZE_SPEC, "Not yet", and UNSPECIFIED_BEHAVIOR 7.3: a constraint wider than 64 bits is a compile-time error.
- **What happens:** from source, the front reports both forms at compile time (`rand bit [99:0] x` and `x < big` with a 100-bit state variable; checked). The VM keeps its own check, `a constraint wider than 64 bits [kirima-constraint-unsupported]` in `src/vm/vm.cpp`, which only SIR carrying such a row can reach, for example through `--load-sir`.
- **Recommended:** the verifier refuses constraint rows wider than 64 bits, so that the VM's check is not needed. Low priority.

### 7. `--compat=all` and writes to `always_comb` variables through tasks

- **The rule:** SCHEDULER_SPEC, the paragraph on upstream slang `54666003`: "In `--compat=all`, parsing succeeds and both execution and SIR emission diagnose conflicting drivers."
- **What happens:** on the current pin, a task called from `initial` that writes a variable assigned by `always_comb` runs, and `parse`, the run and `--dump-sir` all end with code 0, with or without `--compat=all`. The same paragraph says the pin accepts these designs.
- **Recommended:** the specification: the sentence holds once the pin includes `54666003`.

## Code faults found on the way

- Items 1, 2 and 3 above end with code 3, the code for kirimasim's own faults.

## Tests missing

- **`detect_overlap` (UNSPECIFIED_BEHAVIOR L16).** The warning is given (`coverpoint 'v' has overlapping bins (detect_overlap): 'a' and 'b'`), but no test under `tests/` or `tools/` names `detect_overlap`. For this reason the assertion test group of UNSPECIFIED_BEHAVIOR 8 names generated names, not overlap warnings.

## Planned, not a disagreement

- **`-W` with kirimasim's names.** Of kirimasim's own names, the driver takes only `kirima-race-blocking` (`-Wkirima-race-blocking` and the like); `-Wno-kirima-negative-timing-limit` gives `unknown warning option`. CLI.md 6 lists the scheme of names under "Not confirmed, to be written later", and UNSPECIFIED_BEHAVIOR 4 approves `-W` for lint warnings without saying it is in force. The four front warnings of P6 sit in the lint row of 7.3 with the other lint names.

## Left as they are, on purpose

- **Missing base commits.** The proposals that name `b99046f3`, `81339c10` or `8d255bf1` as their base cite commits found neither locally nor on GitHub. The right values are not known, so they were not changed.
- **Plans that differ from what was built.** Some approved proposals planned a test path, an operand order or a file differently from what was built (the pattern-handle matrix, the operands of `clocking.drive`, the SVA reference evaluator in its own file). The specifications describe what was built; the proposals stay as the plans they were.
- **Not confirmed.** Whether Icarus 13.0 or the cell-library survey is right about conditional edge-sensitive paths in IHP sg13g2; the count of 119 places in the process-class proposal, whose listed parts add up to 109.
