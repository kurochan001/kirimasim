# unr-targets: conditions of the line and branch points — proposal

[日本語](unr-targets-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-23. Base `a1786103`. Status: **approved on 2026-12-23**, with the recommended answer to each question. It answers decision D6 of [kirimasim-unr](https://github.com/kurochan001/kirimasim-unr), whose maintainer decided on 2026-12-23 that the tool belongs beside the simulator. `docs/spec/` does not change.

## Why the tool belongs here

kirimasim-unr asks two model checkers whether a line or branch that a simulation missed can be reached. It needs, for each point of `code-1`, the condition at the clock edge under which the point is counted. A table gives that condition with the position, ordinal and arm of the point.

These come from the measurement rules of this repository and from the elaboration of the pinned slang. A tool built elsewhere drifts: release 0.7.1 pins slang `79e5421f`, the base of this note `56f69139`, and kirimasim-formal-native (`350488c`) `1340a98f`. The prototype in kirimasim-unr therefore needs a checkout of this repository to build.

## Proposal

1. **A separate executable, `unr-targets TOP CLOCK DUT.sv`.** It writes the table to standard output. A design outside its subset gives exit code 2, a reason on standard error and no table. The command line of `kirimasim` does not change.
2. **A library `targets` in `src/targets/`**, which may depend on slang and on `analysis` (its SHA-256). It returns text. `src/driver/unr_targets.cpp` reads the file and writes the output, so no rule of `check_banned.py` needs a waiver.
3. **The format stays with its reader.** `kirimasim-unr.targets/1` is specified in kirimasim-unr. Each table names the SHA-256 of the design and of the producer's source, the slang pin and the slang version.
4. **A change to `code-1` changes this tool in the same commit.** The test below fails otherwise.

The subset is that of the prototype: one module without parameters, one clock, `always_ff` with `if` and ordinary `case`, `always_comb`, `assign`, `localparam` and enums. The [prototype's description (Japanese)](https://github.com/kurochan001/kirimasim-unr/blob/main/tools/targets/README.md) lists it. A wrong condition could make a reachable point look unreachable, so the tool refuses what it does not check.

## The test

`tests/cli/unr_targets.py` puts each condition of a table into a `cover property` on the line of `endmodule`, which moves no point. In one run, each cover must succeed as often as its point is counted. Every measured point without a target must be an event control or lie in `always_comb`. Six designs are accepted, one with counts worked out by hand, and 14 are refused. The test needs nothing from kirimasim-unr.

## What was checked

On macOS (Apple silicon, AppleClang 21), with a Release build of the base without Z3 and `KIRIMASIM_WERROR=ON`:

- The new test passes, and it fails for each of ten deliberately damaged tables or exit codes.
- The prototype and this version give the same table or the same refusal for its 20 designs, apart from the version field.
- With this version and the simulator of the base, 27 tests of the producer in kirimasim-unr pass, with its source hash taken from the new file. So do 38 tests that search, replay and prove with kirimasim-formal `8cc1215` and kirimasim-formal-native `350488c`.
- `check_banned.py`, `check_spdx.py`, `check_global_state.py`, clang-format and clang-tidy 23 on the new files.

**Not run for this note:** the presets and the rest of the test suite, which `tools/local_ci.py` runs before the push, and Linux, which CI runs after it.

## Questions for the maintainer

| Question | Recommended | Alternative |
| --- | --- | --- |
| 1. The form | A separate executable. The simulator stays free of a format that one reader uses | A subcommand `kirimasim unr-targets`, which needs a section in CLI.md |
| 2. The release archives | Ship it as `bin/unr-targets`. Users of an archive cannot otherwise get a tool that matches their simulator. On macOS it is 6.5 MB stripped and 2.5 MB compressed, beside 14.6 MB and 6.4 MB for `kirimasim`. This changes `release.yml`, so it is a separate commit | Build from source only |
| 3. The prototype | kirimasim-unr removes its copy after the first release that has the tool, and tests the released tool | Keep both, and keep them equal by hand |
