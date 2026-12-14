# P15: the scope of the source research on Xezim

[日本語](p15-xezim-research-scope.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Status: **approved on 2026-12-14**, with the recommended answer to each of the four decisions below. This is the first of the four steps in [AI_POLICY.md, "Clean room"](../spec/AI_POLICY.md#clean-room) ([#237](https://github.com/kurochan001/kirimasim/issues/237)): the maintainer approves and records the scope before the research starts. Claude Code wrote this draft at the maintainer's request, and the maintainer approved it as written. The research starts only in a session of its own, as "How the research runs" says.

While writing it, Claude Code opened no source file of Xezim or xezim-core. It read only GitHub's records of the two repositories (licence, commits, tags), their file trees (paths and sizes), the READMEs, the LICENSE files and the Cargo manifests. The files below are chosen by their names and sizes alone, so a name may not say what its file holds.

## Purpose

The research answers the questions of [the P15 plan](p15-fewer-events-plan.md#source-research-on-xezim-approved-2026-12-14):

1. Under which conditions two-state operations can be used while the four-state meaning is kept.
2. What can be left out when X or Z appears.
3. What can be left out in the fan-out of clocks.
4. What can be left out in nonblocking assignments.

It hands over one design note, `docs/notes/p15-xezim-research.md` and its Japanese version. The note holds the principles, the conditions under which they hold, their cost in time and space, the cases where they do not apply, hypotheses that kirimasim can check, and the sources. It names a source by repository, commit and path. It holds no code, no pseudocode that follows the source line by line, and no tests or expected values of Xezim.

## Repositories and commits

| Repository | Commit | Why this one | Licence found |
| --- | --- | --- | --- |
| [aionhw/xezim](https://github.com/aionhw/xezim) | [`d79a26a4fd0f`](https://github.com/aionhw/xezim/commit/d79a26a4fd0fb48aadbe785d97dae6566129713f), 2026-12-11, version 0.11.7 (development) | The revision that [BENCHMARKS](../BENCHMARKS.md#p7-ibex-2026-12-12) measured on 2026-12-12, so the code read is the code timed | `LICENSE`: Apache License 2.0. README: "Apache License 2.0". `Cargo.toml`: `MIT OR Apache-2.0`. GitHub's record: Apache-2.0 |
| [aionhw/xezim-core](https://github.com/aionhw/xezim-core) | [`204702267b3a`](https://github.com/aionhw/xezim-core/commit/204702267b3a303e0f1a765e3a909ace39c3e7e6), 2026-12-08 | The revision that `Cargo.toml` of `d79a26a4` pins. It holds the types of values | `LICENSE`: Apache License 2.0. `Cargo.toml`: `MIT OR Apache-2.0`. GitHub's record: Apache-2.0 |

The `license` fields of the manifests offer MIT as a choice that the LICENSE files do not contain. Under either reading, Apache-2.0 applies. The research copies no code, so no obligation of either licence arises from it.

The other choices are the tag `0.11.7` ([`76251c0944e7`](https://github.com/aionhw/xezim/commit/76251c0944e7), 2026-11-22), or `main` on the day the research starts. Neither matches a measurement in BENCHMARKS.

## Files in the scope

The scope is 30 files, 3,107 KiB, about 13% of the `src` directories of the two repositories.

| Group | Repository | Files | KiB |
| --- | --- | --- | ---: |
| A. Values | xezim-core | `src/value.rs`, `src/bits2.rs`, `src/packed_value.rs` | 380 |
| B. Two-state paths | xezim | `src/compiler/bytecode/two_state.rs`, `src/compiler/simulator/two_state.rs`, `src/compiler/simulator/ts_x.rs`, `src/compiler/bytecode/widths.rs`, `src/compiler/simulator/word_ops.rs` | 673 |
| C. Scheduling, edges and fan-out | xezim | Under `src/compiler/simulator/`: `event_loop.rs`, `scheduler_state.rs`, `sensitivity.rs`, `edges.rs`, `event_bits.rs`, `event_stamps.rs`, `event_waiters.rs`, `settling.rs`, `comb_network.rs`, `comb_compilation.rs`, `isolated_gates.rs`, `write_tracking.rs`, `processes/event_runs.rs`, `processes/scheduled.rs` | 1,358 |
| D. Nonblocking assignments | xezim | `src/compiler/simulator/signal_commits.rs`, `src/compiler/simulator/processes/intra_timing.rs`, `src/intra_delay.rs` | 192 |
| E. Dispatch of the bytecode | xezim | `src/compiler/bytecode.rs`, `src/compiler/dispatch.rs`, `src/compiler/bytecode/instructions.rs`, `src/compiler/simulator/bytecode_runtime.rs`, `src/compiler/simulator/processes/process_bytecode.rs` | 503 |

Documentation is not code, and the existing rule already allows it as a source of ideas. For xezim that is `README.md`, `NOTES.md`, `AGENTS.md`, `CONTRIBUTING.md` and `docs/*.md`; for xezim-core, `AGENTS.md`.

## Outside the scope

- **Tests and examples:** `tests/`, `examples/`, `bench/`, `reports/`, `simtest/`, `scripts/`, every file whose name ends in `_tests.rs`, and `src/compiler/bytecode/tests.rs`.
- **Third-party code:**
  - the crates that the Cargo manifests name;
  - `include/` (the C headers of the standards);
  - `dpi/`;
  - `contrib/`;
  - `xezim-parser/` of xezim-core, a parser whose package is named `sv-parser`. Its origin is not confirmed.
- **Away from the questions:**
  - the JIT and the ahead-of-time paths (`jit.rs`, `ts_jit.rs`, `jit_runtime.rs`, `aot.rs`); the measurements ran without the JIT;
  - the parser and elaboration;
  - randomization and constraints;
  - classes;
  - VPI and DPI;
  - coverage and assertions;
  - UVM;
  - file I/O and waveforms.
- **Any other file.** The research stops and asks. The maintainer adds a file with a dated line under "Changes to the scope".

## The licence check before reading

Before it reads any file, the research session runs the check below on the 30 files and records what it prints in this note. The check prints only the lines that name a licence or a copyright in the first 30 lines of each file. A file whose header names another licence or another holder is left out and reported.

```sh
for f in $FILES; do
  head -n 30 "$f" | grep -n -i -E 'spdx|licen|copyright' | sed "s|^|$f: |"
done
```

Claude Code did not run the check while drafting, so that a session that implements stays away from the files.

## How the research runs

- **Its own session.** A session of its own does the research. It starts in a directory outside every kirimasim checkout, with clones of the two repositories at the commits above. That way its conversation and its automatic memory are not shared with the sessions that implement.
- **What it writes.** It writes nothing into kirimasim except the design note. No code of Xezim goes into the note, into memory, into commit messages or into issues.
- **Review.** The maintainer reviews the note and commits it, or has it committed. Then a person approves a specification of kirimasim's own from it (step 3).
- **Implementing sessions.** Sessions that implement P15 do not open the clones or the research workspace (step 4).

## Decisions for the maintainer (answered on 2026-12-14)

1. **The commit:**
   - `d79a26a4` with xezim-core `20470226` (recommended, as BENCHMARKS measured it);
   - the tag `0.11.7`;
   - `main` on the day the research starts.
2. **The files:**
   - the 30 files above (recommended);
   - whole directories (`src/compiler/simulator/`, `src/compiler/bytecode/`, and `src/` of xezim-core without the parser);
   - fewer files.
3. **Who researches:**
   - a separate Claude Code session started outside the kirimasim checkouts (recommended);
   - Codex;
   - another tool.
4. **The licence check:** before reading, as above (recommended).

## Changes to the scope

None yet.

## Approval

Approved by the maintainer on 2026-12-14, with the recommended answers: 1 the commits `d79a26a4` and xezim-core `20470226`; 2 the 30 files above; 3 a separate Claude Code session started outside the kirimasim checkouts; 4 the licence check before reading.
