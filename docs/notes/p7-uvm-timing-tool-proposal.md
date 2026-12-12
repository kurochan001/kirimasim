# P7 W1: a timing tool for UVM workloads — proposal

[日本語](p7-uvm-timing-tool-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-12. Base `12506fb1`. Status: **approved on 2026-12-12**, all three questions (a). Item W1 of the [baseline note](p7-uvm-baseline.md), approved on 2026-12-12 as the first of five. This note gives the tool that the commit after it implements.

## Why

- **Every later item needs the same measurement.** W2 to W5 each come with a before and an after on the maintainer's host. The baseline series was taken with a scratch script outside the repository; this makes it a tool, so that the conditions, the checks and the record are the same each time.
- **Before and after belong in one series.** The baseline found that the cloud host's speed changed by 18 to 48% between two sessions, slang alone included. Two builds timed in separate sessions can differ by more than the change being measured, so the tool times both builds in one series, alternating.
- **The outcome comes before the time.** PERFORMANCE 2, as amended on 2026-12-11 (`c52e6bc4`), asks that the finish, the transaction counts, the scoreboard outcomes and the UVM diagnostics be verified before timing. A run that does not end as expected has no time worth keeping.

## What the tool does

`tools/uvm_workload_timing.py`, Python 3.10 and its standard library, as the README requires; `git` for the pin check. It reuses `machine()` and `text_of()` of `tools/bench.py`.

```sh
tools/uvm_workload_timing.py --manifest bench/uvm/spi_avip.json \
    --workload <spi_avip clone> --uvm <uvm-core clone> \
    --kirimasim build/release/src/driver/kirimasim [--compare <second kirimasim>] \
    [--runs 5] [--only SpiBaseTest SpiSimpleFd8BitsTest] --out <dir>
```

**The manifest,** one JSON file per workload under `bench/uvm/`, holds what is specific to it:

- the repository, the pinned commit and the licence of the workload; the UVM library's tag, commit and defines (`UVM_NO_DPI`);
- the run directory (`sim/synopsysSim`), the compile list (`-f ../SpiCompile.f`) and the elaboration options (`--compat=vcs --timescale=1ns/1ps`);
- the base test, used for the subtraction below;
- each test with its expected outcome: the exit code, the end time, the counts of the UVM report summary (`UVM_WARNING`, `UVM_ERROR`, `UVM_FATAL`), the number of transfers, and the scoreboard's lines as short patterns with their counts (for `spi_avip`, the byte comparisons passed and failed in each direction), all as the baseline record has them.

JSON rather than TOML: `tomllib` needs Python 3.11, and the README asks for 3.10.

**The pin check.** Before any run, `git rev-parse HEAD` of each clone has to equal the manifest's commit. If it does not, the tool stops with exit code 2 and names the commit it found.

**The conditions.** These are the baseline note's conditions, each one a process:

| Condition | Command |
| --- | --- |
| `parse` | `kirimasim parse` with the elaboration options and the sources: slang alone |
| `lower` | the same with `--dump-sir=0` to a file: slang, lowering, the verifier and the island tables |
| `source/<test>` | the whole run from source, with `--seed=0` and `+UVM_TESTNAME=<test>` |
| `save` | `--dump-sir=1` to a file |
| `saved/<test>` | `--load-sir=<file> --seed=0 +UVM_TESTNAME=<test>` |

When `save` refuses the design (exit code 2, as for `spi_avip` until W5), the record says so, and the `saved` conditions are left out rather than counted as failures.

**The method.**

- Each condition runs once without timing, so that the files are in the cache and the program has started once. Then `--runs` iterations follow, five by default, the order of the conditions reversed on alternate iterations.
- With `--compare`, each condition runs with both builds in each iteration, and which build goes first alternates too.
- Each sample records the wall-clock time, the CPU time and the peak RSS from `os.wait4`, and the one-minute load before and after. Linux gives the peak in KiB and macOS in bytes; the tool records MiB on both.
- **Checks.** Every run of a test is checked against the manifest. A sample whose outcome differs is kept with its outcome, and is not counted. Different standard output between runs of the same test and build is reported.
- **Labels.** A series in which the load passed 50% of the logical CPUs at the start or end of any sample is labelled exploratory (PERFORMANCE 5.3).

**What it computes.**

- The median and the range of each condition, for each build.
- The time per transfer of each test against the base test, `(median(T(test)) − median(T(base))) / transfers` (PERFORMANCE 5.3 allows the difference of medians for short workloads). It is taken from the saved conditions when the design can be saved, and from source otherwise.
- With `--compare`, the ratio of the two builds for every condition.
- The counters of `--stats=json`, once for each test and build, so that a change in work, as opposed to a change in speed, shows.

**The record.** `results.json` and `summary.md` go to `--out`, as `tools/bench.py` writes them. They hold:

- the fields of PERFORMANCE 5.3: CPU, cores, memory, OS, compiler, the kirimasim version line with its commit, the options, and the load;
- the manifest's pins, and the SHA-256 of the manifest and of each kirimasim binary;
- every sample.

The paths of the clones and of the output are written as `<workload>`, `<uvm>` and `<out>`, and no host name or user name is written. The files can go under `docs/measurements/<date>/` as they are.

**The exit code.** 0 when every check passed; 1 when an outcome differed or a build failed; 2 for a wrong pin or wrong arguments.

## What it does not do

- **Time stages inside one process.** The baseline's split of lowering, the island tables, the simulation and the collections came from scratch builds with timers. A built-in timing report would be a new CLI option, so it would be a proposal of its own, and nothing in W2 to W5 needs it: each item changes one stage, and the conditions above show it.
- **Fetch anything.** The person running it clones the workload and the library at the pinned commits.
- **Run other simulators.** The UVM reference of PERFORMANCE 2 is pending until a candidate runs equivalently (`c52e6bc4`). The manifest can carry the reference's outcome later; the timing of other simulators stays in `tools/bench.py`'s way of working.
- **Profile.** Sampled stacks stay a manual step, recorded in the note that uses them.

## Tests

- **A tool test** goes in `tests/tools/check_uvm_workload_timing.py`, registered in `tests/tools/CMakeLists.txt` with the label `Tools`. It runs the tool against a stand-in executable and a stand-in manifest, written by the test into a temporary directory. The stand-in prints the lines of a report summary and a scoreboard, and its exit code, end time and output are set by its arguments.
- **What the test checks:**
  - the pin check, and its exit code 2;
  - a sample with a wrong outcome is left out of the medians, and the exit code is 1;
  - the order of the conditions alternates, and so do the builds with `--compare`;
  - a refused `save` leaves out the saved conditions;
  - the labelling as exploratory, with the load given by the test;
  - the scrubbing of paths;
  - the conversion of the peak RSS on both systems.
- The test needs no UVM and no network; it runs in CI on Linux and macOS.
- **A real series is a manual step.** The tool is run once on `spi_avip` before its commit, and the result is compared with the baseline record (the same outcomes, and times within the host's variation). That record is not committed; the maintainer's host takes the first one that counts.

## Commits

1. The tool, `bench/uvm/spi_avip.json` and the tool test, in one commit, as nothing changes under `src/` or in an expected value.
2. The proposal of W2 follows, measured with the tool.

No new dependency, and nothing to install.

## Questions for the maintainer

1. **Where the manifest lives.** (a) One JSON file per workload under `bench/uvm/` (recommended: a second AVIP is a new file, not a change of the tool), or (b) inside the tool.
2. **A clone at another commit.** (a) Stop with exit code 2 (recommended: the outcomes in the manifest belong to the pinned commit), or (b) run and mark the record unpinned.
3. **Before and after.** (a) `--compare`, both builds in one series, alternating (recommended: the host's speed varies more between sessions than some items change), or (b) two separate series, compared afterwards.

**Answered on 2026-12-12:** (a) to all three: manifests under `bench/uvm/`, a clone at another commit stops the tool, and `--compare` alternates two builds in one series.

## Not confirmed

- The size of the cache effect on a cold first run, which the untimed run removes. It has not been measured on its own.
- The behaviour of `ru_maxrss` for a child process on macOS 26, against the unit the tool assumes. It is checked on the maintainer's host before the first record.
