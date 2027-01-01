# kirimasim User Manual

[日本語](USER_MANUAL.ja.md) · The English version is authoritative when the two versions differ.

This manual covers building kirimasim, running SystemVerilog designs, collecting
waveforms and diagnosing runs. The P3 options below were checked at `50c178cd` on 2026-11-23.
The counter, bit-query, memory, strength and VCD/FST smoke examples were checked
with `kirimasim 0.0.0 (commit 9113955914d8)`. The [integration record](notes/main-integration-2026-11-04.md)
separates these command checks from full CI and dated external measurements.
Save the output of `--version` for the build used to reproduce a result.

For lookup by option, system-task family or exit code, use the
[Reference Manual](REFERENCE_MANUAL.md). This user manual provides the setup
and step-by-step workflow.

For an existing simulator workflow, use the [Porting Guide](PORTING.md).
The [Documentation Guide](README.md) maps the remaining documents by purpose.

Version 0.7.6 defaults to the tier 1 four-state VM with static islands enabled. Use `--tier=native` to execute eligible RTL as generated C++. Both tiers use the shared kernel. Check the supported forms before using kirimasim on a production design. [P1 support inventory](P1_SUPPORT.md)

## Contents

- [Build and version](#build-and-version)
- [Run your first simulation](#run-your-first-simulation)
- [Choose inputs and execution modes](#choose-inputs-and-execution-modes)
- [Set macros and runtime arguments](#set-macros-and-runtime-arguments)
- [Control simulation time](#control-simulation-time)
- [Control execution and resource limits](#control-execution-and-resource-limits)
- [Record VCD waveforms](#record-vcd-waveforms)
- [Collect output and statistics](#collect-output-and-statistics)
- [Use system tasks and data files](#use-system-tasks-and-data-files)
- [Interpret exit codes](#interpret-exit-codes)
- [Troubleshoot a design](#troubleshoot-a-design)
- [Find support and report problems](#find-support-and-report-problems)

## Build and version

Run the commands below in a POSIX shell on Linux or macOS. You need:

- Git and network access for the initial source and dependency downloads.
- CMake 3.28 or later, Ninja, Python 3.12 or later, and `make`, which builds libffi.
- A supported C++23 compiler: GCC 13 or later; Clang 18 or later with libc++
  18 or later; Clang 19 or later with libstdc++ 13 or later; or Apple clang
  17 or later with Xcode 26. Clang 17/18 with libstdc++ cannot build the
  pinned slang dependency as C++23.
- zlib and bzip2 development headers and libraries. On Debian/Ubuntu the
  packages are `zlib1g-dev` and `libbz2-dev`; on macOS the build uses the
  Command Line Tools SDK.

```sh
git clone https://github.com/kurochan001/kirimasim.git
cd kirimasim
cmake --preset release
cmake --build --preset release
ctest --preset release --parallel 4
export KIRIMASIM="$PWD/build/release/src/driver/kirimasim"
"$KIRIMASIM" --version
"$KIRIMASIM" --help
```

A release carries the same executable in an archive with `svdpi.h` and the
counter example (D1). Unpack it and run `bin/kirimasim`; the VM needs no
compiler, and `--tier=native` needs a C++20 compiler named `c++` (or one given
by `--cxx=`). `kirimasim lib-create` needs a source build. Archives from 0.7.2 on also
hold `bin/unr-targets`, which writes target tables for
[kirimasim-unr](https://github.com/kurochan001/kirimasim-unr). Use the one from the
archive of the simulator that measures.

[Download the archive and SHA-256 sums](https://github.com/kurochan001/kirimasim/releases/tag/v0.7.6) together. Use Linux x86-64 with glibc 2.38 or later, or an arm64 Mac running macOS 14 or later. [Verified platforms](VALIDATION.md#p7-checks)

If you already have a checkout, start with `cmake --preset release` in its
root directory. `KIRIMASIM` is a shell variable used by this manual; kirimasim
does not read it as a configuration setting. The absolute executable path lets
you change working directories without changing the variable.

The first configure fetches pinned versions of slang, GoogleTest, standalone libfst,
Z3 and libffi 3.8.3 (for DPI-C). To build without Z3, use `cmake --preset release -DKIRIMASIM_WITH_Z3=OFF`; without libffi, `-DKIRIMASIM_WITH_DPI=OFF`. Native FST output uses the already pinned libfst. See
[FST dependency setup](notes/fst-dependency-setup.md) for build details.

Use `release` for ordinary runs, `dev` for debugging, or `asan` / `ubsan` for
sanitizer checks. Each preset has its own `build/<preset>/` directory; the
executable is at `build/<preset>/src/driver/kirimasim`. To use another preset,
configure and build it, then update `KIRIMASIM`. More contributor checks are
described in [CONTRIBUTING](../CONTRIBUTING.md).

The remaining examples assume the repository root is your working directory.

### Use a release in CI

A GitHub Actions workflow can install a release's archive with the setup
action that the same tag carries, and then run `kirimasim` from `PATH`.
This example runs the counter included in 0.7.6.

```yaml
- id: kirimasim
  uses: kurochan001/kirimasim/setup@v0.7.6
  with:
    version: '0.7.6'
- run: |
    EXAMPLE="${{ steps.kirimasim.outputs.path }}/share/kirimasim/examples/user_manual"
    kirimasim --top=tb -I "$EXAMPLE/include" "$EXAMPLE/counter.sv" "$EXAMPLE/tb.sv"
```

`version` takes a release such as `0.7.6` or `v0.7.6`, or `latest`, the
default. The action runs on Linux x86-64 runners with glibc 2.38 or later,
such as `ubuntu-24.04`, and on macOS 14 or later on arm64 runners. It checks the archive
against the release's SHA-256 sums before unpacking it, and gives the version
it installed and the directory of the archive as the outputs `version` and
`path`. It installs no compiler: `--tier=native` needs `c++` on the runner,
which GitHub-hosted runners have. For a reference that cannot move, name the
commit of the tag instead of the tag. Archives start with 0.6.2, so no earlier
release can be installed this way.

## Run your first simulation

The repository includes a complete example:

- [counter.sv](examples/user_manual/counter.sv): a parameterized counter with
  synchronous reset and a nonblocking update on each rising edge.
- [tb.sv](examples/user_manual/tb.sv): a testbench with a 10 ns clock period,
  reset release at 12 ns, and a configurable number of samples.
- [settings.svh](examples/user_manual/include/settings.svh): the default width.
- [files.f](examples/user_manual/files.f): the include directory and source files.

```sh
"$KIRIMASIM" --top=tb -f docs/examples/user_manual/files.f
```

The design writes this to standard output:

```text
width=4 cycles=4
t=20 ns q=1
t=30 ns q=2
t=40 ns q=3
t=50 ns q=4
```

Version, seed and termination messages go to standard error. The exit code is
0. The testbench samples on falling edges, after the preceding rising edge's
nonblocking updates have completed, and calls `$finish` after the last sample.
Its free-running clock would otherwise keep future events scheduled.

Try a longer run:

```sh
"$KIRIMASIM" --top=tb -f docs/examples/user_manual/files.f +cycles=6
```

The last sample is `t=70 ns q=6`. The example rejects a nonpositive cycle
count with `$fatal`, giving exit code 1.

## Choose inputs and execution modes

The command forms are:

```text
kirimasim [options] <file>... [+plusarg]...
kirimasim parse [options] <file>...
kirimasim --version
kirimasim --help
```

An ordinary source run elaborates the hierarchy, lowers it to SIR and simulates
it. Save verified SIR with `--dump-sir=1` and reuse it with `--load-sir` to skip
source elaboration on later runs. The native tier also caches compiled modules
for the eligible parts of a design.

Choose the mode by the last stage you need to check:

| Invocation | Last stage checked | Simulation | Main result |
| --- | --- | --- | --- |
| `kirimasim parse ...` | Frontend checks and elaboration | No | Frontend diagnostics |
| `kirimasim --dump-sir ...` | SIR lowering and verification | No | Diagnostic SIR text |
| `kirimasim --dump-sir=1 ...` | SIR lowering and verification | No | Verified SIR for later execution |
| `kirimasim --load-sir=design.sir` | SIR verification and execution | Runs the saved design | Design output and requested statistics/waveforms |
| `kirimasim ...` | Lowering, verification and execution | Yes | Design output and requested statistics/waveforms |
| `kirimasim parse --vpi=... ...` | Plugin registration, lowering, reflection and `compiletf` checks | No; plugin compile-time code runs | Compile-time diagnostics |

With `--vpi`, `--dump-sir` also performs the plugin compile-time checks.
The [VPI lifecycle](notes/vpi-execution.md#loading-and-calls) shows where those
checks stop and runtime calls begin. Successful parsing alone does not prove
that a design can execute.

Each source-based mode runs the stages up to its stopping point.

```mermaid
flowchart LR
    inputs["sources with<br/>--top, -I, -y, -D, -f"]
    fe["preprocessing, parsing,<br/>type checks, elaboration"]
    feout["frontend diagnostics (stderr)"]
    lower["lower to SIR<br/>and verify"]
    sirout["SIR text (stdout)"]
    exec["execute: VM or native C++<br/>with the shared kernel"]
    out["design output (stdout), messages (stderr),<br/>waveforms, exit code"]
    inputs --> fe
    fe -- "kirimasim parse stops here" --> feout
    fe --> lower
    lower -- "--dump-sir stops here" --> sirout
    lower --> exec
    exec --> out
```

### Check syntax and elaboration

[Elaboration](GLOSSARY.md#elaboration) expands instances and resolves parameters and
types before any simulation time advances.

Put `parse` before the input options:

```sh
"$KIRIMASIM" parse --top=tb -f docs/examples/user_manual/files.f
```

This checks preprocessing, syntax, types and elaboration without simulating.
Success does not establish that the design can be lowered or executed:
some constructs accepted by slang are not implemented by kirimasim.

### Inspect the hierarchy

Use `inspect` to find instance paths before choosing a coverage scope. From the repository root, run

```sh
"$KIRIMASIM" inspect --top=tb -f docs/examples/user_manual/files.f \
  --depth=all --format=json
```

The JSON lists `tb` and `tb.dut`. To inspect just the counter, use `--instance=tb.dut`. Inspection ends after elaboration, so a successful result does not guarantee that the design can run. `instanceLocation` and the `location` of each port hold the file, line and column where they are written.

Add `--schematic` to get a graph of each selected module: which assignment, register or child instance drives which signal. This lowers the design, so it fails like a run when a construct is not supported.


### Check lowering and inspect SIR

[SIR](GLOSSARY.md#sir) is the typed instruction and storage representation between the
frontend and execution, as shown in the [architecture
pipeline](ARCHITECTURE.md#pipeline).

```sh
"$KIRIMASIM" --dump-sir --top=tb -f docs/examples/user_manual/files.f > counter.txt
"$KIRIMASIM" --dump-sir=1 --top=tb -f docs/examples/user_manual/files.f > counter.sir
"$KIRIMASIM" --load-sir=counter.sir
"$KIRIMASIM" --tier=native --tier-check --load-sir=counter.sir
```

The first command prints the human-readable format-0 diagnostic dump. The second lowers and verifies the design and saves it in interchange format 1. The third verifies that file and runs it in the VM without reading the source again. To use condition diagnostics, a nonstandard initialization policy or VPI, enable the corresponding instrumentation when saving the design. [CLI specification](spec/CLI.md)

The fourth command runs the saved design on the native tier with `--tier-check`. Check that the save succeeded before reusing the file. Shell redirection with `>` can leave an empty file if the save fails.

From 0.6.2, the [format-1 limits](REFERENCE_MANUAL.md#saved-sir) are 256 MiB each for text and list storage, up from 64 MiB and 128 MiB respectively in 0.6.1. If several tests use the same design, you can save it once and pass different plusargs when loading it. See the [five SPI tests](BENCHMARKS.md#p7-spi-avip) for the cost of saving and running again.

<a id="native-workflow"></a>

### Choose between the VM and native C++

Start with the default VM (`--tier=vm`) for a small smoke test or while editing RTL between short runs. Try `--tier=native` when a run takes a long time or when many tests reuse the same design. A small circuit exercised for millions of cycles can benefit, while a large design that spends most of its time in VM processes may gain little. [What each kind of design gains](SPEEDUPS.md#what-this-means-for-your-design)

On the first native run, kirimasim compiles eligible RTL and caches the resulting modules. Later runs reuse matching modules. A change to the generated code or compiler can require a new build. `--cache-dir=<directory>` selects the cache. By default kirimasim uses `$XDG_CACHE_HOME/kirimasim` if `XDG_CACHE_HOME` is set and nonempty, or `$HOME/.cache/kirimasim` otherwise.

![For three comparable runs, the VM executes each time. Native builds on the first run and reuses the cached module on the next two.](diagrams/native-cache-runs.svg)

To decide for your workload, use the Release build and the same inputs, cycle count, and waveform settings. In the example below, read the elapsed (`real`) time for each command. The new directory makes the first native run include compilation. The second native run uses the cache.

```sh
cache=$(mktemp -d)
time "$KIRIMASIM" --tier=vm bench/comb_chain.sv +n=250000
time "$KIRIMASIM" --tier=native --cache-dir="$cache" bench/comb_chain.sv +n=250000
time "$KIRIMASIM" --tier=native --cache-dir="$cache" bench/comb_chain.sv +n=250000
```

Check that all runs print the same result. For a single run, compare VM time with the first native time. For a test suite that reuses the modules, count the first native run once and the cached time for each subsequent run. Repeat the timings before deciding. If native gains little, use `--report-tier=tiers.jsonl` in a separate native run and inspect `native_calls` and `vm_instructions` for each process.

### Generate, compile and inspect C++

One `--tier=native` invocation generates C++ for eligible RTL, builds and loads
its module, and runs the simulation. Give `--cache-dir` a directory to keep the
generated `model.cpp` files and the compiled modules together.

```sh
mkdir -p build/native-example
"$KIRIMASIM" --tier=native --cache-dir=build/native-example/cache \
  --report-tier=build/native-example/tiers.jsonl bench/comb_chain.sv +n=32
find build/native-example/cache -name model.cpp -print
```

Open a path printed by `find` to read the C++. A positive `native_calls`
value in `tiers.jsonl` confirms that the process actually ran generated code.
Use `--report-islands` to see island membership, or `--tier-check` to compare
eligible generated effects with the VM. [Native options](REFERENCE_MANUAL.md#p3-execution-options)

<a id="read-the-tier-report"></a>

### Read the tier report

`--report-tier=<file>` writes one JSON line per process after the run. Use it to see which processes run generated code and what keeps the others in the VM.

```sh
"$KIRIMASIM" --tier=native --report-tier=tiers.jsonl \
  docs/examples/islands/levels.sv
```

| Field | Meaning | What to do with it |
| --- | --- | --- |
| `native_calls` | Evaluations in the process's own generated function | A high count is good. In an island, it means the ordinary path was taken. |
| `fused_evals` | Evaluations inside a [level function](ARCHITECTURE.md#static-islands) or a fused region | The fastest path |
| `vm_entries`, `vm_instructions` | Entries into the VM and the SIR instructions run there | Sort by `vm_instructions` to find what limits a native run |
| `rejection`, `exclusions` | Why the process has no generated code, or is in no island | Look the construct up in [P1 Support](P1_SUPPORT.md) |
| `check_native_calls` | Comparison calls under `--tier-check` | Not part of ordinary execution |

In this example, the four combinational processes each show 1,000 in `fused_evals`. The `initial` process shows `native_calls`, because it waits between assignments. To list the processes that spend most in the VM:

```sh
python3 -c "import json; rows=[json.loads(x) for x in open('tiers.jsonl')]
for r in sorted(rows, key=lambda r: -r['vm_instructions'])[:10]: print(r['vm_instructions'], r['name'], r['rejection'])"
```

<a id="code-coverage"></a>

### Measure code coverage

```sh
"$KIRIMASIM" --top=tb -f docs/examples/user_manual/files.f \
  --tier=native --sim-threads=2 --coverage=coverage.json \
  --code-coverage=line,branch,toggle --coverage-scope=tb
```

The counter ends at `t=50 ns q=4`. The `code` section of `coverage.json` contains the measurements for `tb` and its descendants. Use `--coverage` alone for functional coverage. To replay an instrumented design, give `--dump-sir=1` and `--load-sir` the same code coverage kinds and scope roots. Supply the output file and thread count at run time.

Add `expression` to the list to count the terms in logical expressions with two or more operands. For example, in `ready && valid`, a false `ready` counts as `false@0` and the unevaluated `valid` as `skipped@1`. A true `ready` followed by a false `valid` counts as `true-masked@0` and `false@1`. An evaluated term whose truth is unknown counts as `unknown` with its term number. The file uses `code-3` and lists constant terms under `unmeasured`. These counts do not establish MC/DC.

Add `fsm` to count states and transitions of recognized registers. Look for an edge-triggered register with an enumeration or a `case` on its value. The simulator samples it at the end of each completed time slot. For example, samples `0, 0, 1` count one visit each to `state@0` and `state@1` and one transition `arc@0-1` if that arc is in the design's catalog. A value containing X or Z counts as `state@unknown` and breaks the sequence of transitions. With `fsm`, the file uses `code-4`. Check `unmeasured` for the reason a candidate was excluded, such as `partial` for a write to part of a register. See [FSM points](spec/ASSERTION_COVERAGE_SPEC.md#fsm-points-p12-m5) for the recognition rules.

You can also name the machines yourself, in the comments of IEEE 1800-2023 40.4. In a module with a `state_vector` comment, the machines are those of its comments, and the states are the parameters with the same enumeration name:

```systemverilog
parameter [1:0] /* tool enum link */ IDLE = 0, SEND = 1, WAIT = 2;
logic [1:0] /* tool enum link */ state, next;
/* tool state_vector state */
```

A comment can also name some bits (`state_vector ctrl[3:2] link_state enum link`) or a concatenation (`state_vector {busy, phase} link_state enum link`). See [State machine pragmas](spec/ASSERTION_COVERAGE_SPEC.md#state-machine-pragmas-approved-2026-12-25).

Add `assertion` to count what each assertion does. Its six rows are `attempt`, `success`, `vacuous`, `failure`, `disabled` and `killed`. For example, `assert property (@(posedge clk) req |-> ack)` counts one `attempt` for each clock edge, `vacuous` when `req` is 0, and `success` or `failure` when `req` is 1. An assertion with `vacuous` but no `success` has checked nothing yet. With `assertion`, the file uses `code-5`.

A testbench can read the counts while it runs and stop when there is enough coverage (IEEE 1800-2023, 40.3). This loop runs tests until 95% of the statements below `dut` have run:

```systemverilog
do run_one_test();
while ($coverage_get(`SV_COV_STATEMENT, `SV_COV_HIER, dut) * 100
       < 95 * $coverage_get_max(`SV_COV_STATEMENT, `SV_COV_HIER, dut));
```

| Function | What it does | Kinds it needs |
| --- | --- | --- |
| `$coverage_control` | starts, stops, resets or checks the coverage of an instance, a module or a hierarchy | `line` for `` `SV_COV_STATEMENT ``, `toggle` for `` `SV_COV_TOGGLE ``, `fsm` for `` `SV_COV_FSM_STATE ``, `assertion` for `` `SV_COV_ASSERTION `` |
| `$coverage_get_max`, `$coverage_get` | the number of items, and of covered items | the same |
| `$coverage_save`, `$coverage_merge` | write the counts of one type to `<name>.kirimacov`, and add those of an earlier run | the same |

Without `--code-coverage` these functions return `` `SV_COV_NOCOV `` (0), and the loop above ends after one test. `` $coverage_control(`SV_COV_CHECK, …) `` tells whether there is coverage. A design that calls them needs no `--coverage=<file>`. [The coverage functions](spec/ASSERTION_COVERAGE_SPEC.md#the-coverage-functions-ieee-1800-2023-403-approved-2026-12-25) gives every detail.

A C application reads and controls the same counts through VPI (40.5): the statements in a block, the bits of a signal, the states of a machine and the results of an assertion. [Coverage in VPI_SPEC](spec/VPI_SPEC.md#coverage) lists the properties.

For a row with `"source":[2,17,5]`, look up `sources[2]` at the top of the file. The position is line 17, byte column 5. Paths are relative to the working directory. Use `--coverage-root=<dir>` to choose another root. A file outside that directory has an empty name. Load saved SIR from the directory where you saved it so its relative names resolve correctly. A merge retains the table only when all inputs contain the same names in the same order.

The two-thread limit allows one worker in addition to the simulation thread. A small design can run entirely on the simulation thread. [Execution options](REFERENCE_MANUAL.md#p3-execution-options)

<a id="merge-coverage"></a>

### Merge coverage from several runs

Use the same design and coverage options for each run. For example, save the files from
`--seed=11` and `--seed=17` as `seed-11.json` and `seed-17.json` with `--coverage`.
From the root of the unpacked release, run the following with Python 3.12 or later.

```sh
python3 share/kirimasim/tools/merge_coverage.py -o merged.json seed-11.json seed-17.json
```

In a source checkout the script is at `tools/merge_coverage.py`. It adds the counts at
matching points and rejects incompatible files.

### Use a C plugin through VPI

```sh
"$KIRIMASIM" --vpi=./plugin.vpi design.sv
```

Repeat `--vpi=<file>` to load explicit paths in order. See the
[first subset and plugin build instructions](notes/vpi-execution.md). With this
option, `parse` and `--dump-sir` also lower SIR and execute compiletf checks,
without calltf or simulation callbacks. Since 0.5.0, VPI also covers the objects,
values, delay modes and callbacks that cocotb uses, and `-sv_lib` loads DPI-C libraries;
see the [reference manual](REFERENCE_MANUAL.md#dpi-c-function-imports), [VPI_SPEC](spec/VPI_SPEC.md)
and the forms left for later in the [P5 exit record](notes/p5-exit.md#left-for-later).

For a plugin built without a VPI edition, use e.g. `--vpi-default=1364v2001` to select IEEE 1364-2001 compatibility. The default is IEEE 1800-2023. Plugins built for a specific edition keep that edition even in the same run. See [available editions](spec/CLI.md).

### Read an array from a VPI plugin

`vpi_get_value_array` reads several elements of a static variable array or a net array in one call. `vpi_put_value_array` writes several elements at once. This plugin reads four elements of `int bank[2:1][0:2]` and then changes one:

```sh
cc -std=c11 -fPIC -shared -undefined dynamic_lookup -I"$KIRIMASIM_INCLUDE" \
  docs/examples/vpi/read_array.c -o read_array.vpi
"$KIRIMASIM" --vpi=./read_array.vpi docs/examples/vpi/read_array.sv
```

Set `KIRIMASIM_INCLUDE` to the directory of `vpi_user.h`, which is `src/kernel/include` in the source tree. The release archives do not include this header. On Linux, leave out `-undefined dynamic_lookup`. The design prints:

```text
21 22 10 11
bank[1][0] is now 99
```

[![A read of four elements that starts at bank[2][1] returns bank[2][1], bank[2][2], bank[1][0] and bank[1][1].](diagrams/vpi-array-order.svg)](diagrams/vpi-array-order.svg)

| Step | In the plugin |
| --- | --- |
| Choose the element format | `values.format = vpiIntVal` |
| Name the first element | One index per unpacked dimension, from left to right |
| Read | `vpi_get_value_array(bank, &values, start, 4)` |
| Check for an error | `vpi_chk_error(0)` returns 0 |
| Use the values before the next array read | kirimasim owns the buffer, unless `vpiUserAllocFlag` gives your own |

Writing a net array deposits on each element, and it does not take `vpiPropagateOff`. [Sources](examples/vpi/) · [VPI specification](spec/VPI_SPEC.md)

### Try the latest execution subsets

[P1 Features](P1_FEATURES.md) has runnable class/virtual-dispatch, named-fork
disable, always_ff expression-event and fixed-array element-port examples.
[Explicitly clocked class bodies](notes/class-clocked-execution.md) and
[simple conditional scalar specify paths](notes/specify-state-execution.md)
are also implemented within their documented limits.
Read each example’s limits: class execution does not imply class waveform or
all property-target support, and a static element port is different from an
arbitrary partial inout. The [FAQ](FAQ.md) explains common combinations.

### Name the top

`--top=tb` and `--top tb` select the top to elaborate. Repeat the option to
select several tops. Without it, a single top config in the input sources is
selected (a config that another config uses with `use ...:config` is not a top
config); more than one requires an explicit choice. Without a config, slang
selects modules that no other module instantiates. `--top=tb` uses the top
config whose design statement names `tb`, when there is one.

Use `--top=cfg:config` when explicitly selecting a config, including when a
module has the same name. Config selection and source library binding have
additional constraints; see the [CLI specification](spec/CLI.md).

### List sources and include directories

The supplied `files.f` contains:

```text
+incdir+docs/examples/user_manual/include
docs/examples/user_manual/counter.sv
docs/examples/user_manual/tb.sv
```

`-f <file>` reads frontend arguments from that file. Paths in this list are
relative to the process's working directory, not to the list's directory.
Keep kirimasim's execution options and runtime plusargs on the command line.

The same inputs can be given directly:

```sh
"$KIRIMASIM" --top=tb -Idocs/examples/user_manual/include \
  docs/examples/user_manual/counter.sv docs/examples/user_manual/tb.sv
```

`-I<dir>` and `-I <dir>` add include paths, as does the existing
`+incdir+<dir>` form in `files.f`. Repeated paths, including paths mixed with
`+incdir+`, retain their specified order. The working directory is searched
before them, and the directory of the file containing an include after them.
Quote paths containing spaces, such as
`-I "include dir"`. The common `-I`, `-D` and `-y` forms are available from
commit `dd2c0188`; check `--version` and `--help` when using an older build.

### Find library modules

For library modules, use `-y<dir>`, `-y <dir>` or `--libdir=<dir>`. Slang
looks for unresolved definitions using its library resolver and the configured
`+libext+<ext>` extensions. These paths do not add include paths; `-I` does
not add library paths.

The counter can be found as a library instead of listing `counter.sv` explicitly:

```sh
"$KIRIMASIM" --top=tb -Idocs/examples/user_manual/include \
  -DCOUNTER_WIDTH=8 -y docs/examples/user_manual \
  docs/examples/user_manual/tb.sv +cycles=6
```

Only `tb.sv` is an explicit source. The unresolved `counter` instance causes
`counter.sv` to be loaded from the library directory. The run prints
`width=8 cycles=6` and ends with `t=70 ns q=6`. The library option can also be
written as `-ydocs/examples/user_manual` or
`--libdir=docs/examples/user_manual`. These input forms work with `parse` too.

### Map files to libraries

A library map file (IEEE 1800-2023 33.3) puts files into named libraries, so
that a design can hold two modules with one name, such as an RTL and a gate
model. This is `lib.map`:

```systemverilog
library rtlLib rtl/*.sv;
library gateLib gate/*.sv;
```

```sh
kirimasim --libmap=lib.map tb.sv              # rtlLib first, then gateLib
kirimasim --libmap=lib.map -L gateLib tb.sv   # gateLib first
```

The map reads the files itself; only `tb.sv` has to be listed. A config can
choose a library for single instances (`instance tb.dut.alu liblist gateLib;`,
33.4.1.3). `%l` prints the library and the module of an instance. The
[command-line specification](spec/CLI.md) has the rules for paths, order and
tops.

The language version is fixed to IEEE 1800-2023; there is no language-version
switch. The kirimasim command line accepts a defined subset of frontend
options, not every option of the standalone slang tool. Frontend warnings
accept `-W<name>`, `-Wno-<name>` and `-Werror[=<name>]`, in user-specified
order. These do not switch off runtime errors or resource limits.
`--compat=default|vcs|all` also selects pinned frontend profiles; omission remains
strict. See [mode differences](REFERENCE_MANUAL.md#frontend-compatibility-modes),
including include search and the source-driver boundary. These are frontend
profiles, not a claim of execution equivalence to another product.
The four documented elaboration limits are available:

```sh
build/dev/src/driver/kirimasim parse --max-hierarchy-depth=64 --max-generate-steps=10000 design.sv
build/dev/src/driver/kirimasim --max-constexpr-depth=64 --max-constexpr-steps=100000 design.sv
```

They also apply to `--dump-sir`; defaults, numeric parsing and diagnostics remain
slang's. Limit rejection is a compilation error (exit 2), before simulation.
Zero does not disable these limits. See [frontend limits](REFERENCE_MANUAL.md#frontend-elaboration-limits)
for repeat-option behavior and the observed extreme hierarchy-value boundary.

## Set macros and runtime arguments

`-DNAME`, `-DNAME=value`, `-D NAME` and `-D NAME=value` set preprocessor macros.
The existing `+define+NAME` and `+define+NAME=value` forms are also supported.
Quote the entire shell argument if its value contains spaces, quotes or
wildcard characters.

An omitted value means `1`; `-DNAME=` explicitly defines
an empty replacement. Values containing `+` or additional `=` characters
are preserved. The pinned frontend keeps the first definition when a macro
is predefined more than once, including when the two spellings are mixed.
For commands shared with other simulators, write `-DNAME=1` explicitly:
bare `-DNAME` defaults differ between tools.

```sh
"$KIRIMASIM" --top=tb -DCOUNTER_WIDTH=8 \
  -f docs/examples/user_manual/files.f +cycles=6
```

This prints `width=8 cycles=6` before the samples. The header only defines
`COUNTER_WIDTH` when it has not already been defined.

The macro can equivalently be supplied using the existing plus form:

```sh
"$KIRIMASIM" --top=tb '+define+COUNTER_WIDTH=8' \
  -f docs/examples/user_manual/files.f +cycles=6
```

Other arguments beginning with `+` are runtime plusargs, except the reserved
frontend prefixes `+incdir+`, `+define+` and `+libext+`. The design reads them
with `$test$plusargs` or `$value$plusargs`. In the example:

```systemverilog
if (!$value$plusargs("cycles=%d", cycles)) cycles = 4;
```

Plusargs are passed in command-line order. A plusarg does not define a macro
or override a module parameter: the design must read and use it.

`--seed=<n>` sets the default seed used by `$urandom`, `$urandom_range` and
`randcase`. The default is 0; the argument is an unsigned 64-bit decimal
integer. Explicit seeds in the design and the older `$random` family have
their own rules; see [system tasks](spec/SYSTEM_TASKS.md).

```sh
"$KIRIMASIM" --seed=42 --top=tb -f docs/examples/user_manual/files.f
```

The counter example does not use random values, so its samples do not change.

### Override a parameter of the top module

`-G<name>=<value>` or `-G <name>=<value>` gives a parameter of the top module
another value, without a change of the source:

```sh
"$KIRIMASIM" inspect --top=counter -GWIDTH=16 docs/examples/user_manual/counter.sv
```

This shows `parameter WIDTH = 16`. The option works the same way for a
simulation, `parse`, `lib-create` and `--dump-sir`.

- The value is a constant expression: `16`, `4'b1x0z`, `1.25`, `pkg::FAST`.
  A string keeps its own quotes, so write `-GNAME='"fast"'` in a shell.
- Every top module that has the parameter gets the value. Instances below the
  top do not change.
- A name that no top module has is an error, and so are a `localparam`, a type
  parameter, a path such as `top.u.W` and the same name twice.

## Control simulation time

Simulation time belongs to the design, while wall-clock time measures the wait on your
computer; the [time glossary](GLOSSARY.md#simulation-wall-time) explains which limit to
use.

Use `timeunit` and `timeprecision` in the design, or a `` `timescale`` directive.
`--timescale=<unit>/<precision>` supplies the default for design elements
without their own timescale; its default is `1ns/1ns`. The example declares
`1ns` units and `1ps` precision explicitly. `$timeformat` changes displayed
times, not scheduling precision.

```sh
"$KIRIMASIM" --timescale=1ns/1ps --top=tb -f docs/examples/user_manual/files.f
```

`--mintypmax=min|typ|max` chooses the branch of `min:typ:max` expressions,
including delay expressions. Its default is `typ`.

### End at a simulation time

```sh
"$KIRIMASIM" --max-time=25ns --top=tb -f docs/examples/user_manual/files.f
```

The design prints its header and the 20 ns sample, then ends with reason
`time_limit` and exit code 4. When the limit ends a run, all events at or
before its boundary are processed and `final` procedures run. A design that
finishes or runs out of events earlier can end before the limit.

The value must be a nonnegative decimal number immediately followed by `s`,
`ms`, `us`, `ns`, `ps` or `fs`: for example, `10us` or `1.5ns`. It is rounded
to the design's time precision, to nearest with ties away from zero.

Add `--max-time-ok` to make a run ended by this simulation-time limit return 0:

```sh
"$KIRIMASIM" --max-time=25ns --max-time-ok --top=tb \
  -f docs/examples/user_manual/files.f
```

### Limit elapsed execution time

`--max-wall-time=<seconds>` limits elapsed simulation execution time, excluding
compilation. It takes whole seconds; 0, the default, disables it. Expiration
returns 4 with reason `wall_time_limit`, even with `--max-time-ok`.

Checks happen at simulation safe points. This is not a hard timeout for a
blocked host operation, and `final` procedures run without the expired budget.

## Control execution and resource limits

Execution limits help distinguish a long simulation from a loop that never
advances time. Counts are unsigned decimal integers:

- `--max-zero-delay=<n>`: moves of events into Active or Reactive during one
  time slot. Default: **1,000,000**.
- `--max-slot-events=<n>`: events executed across all regions of one time
  slot. Default: **100,000,000**. This also catches processes repeatedly
  waking each other without the region moves counted above.
- `--max-steps=<n>`: consecutive tier 1 instructions executed by one process
  without waiting. Default: **1,000,000,000**. This catches a loop with no
  delay or event wait.
- `--max-procs=<n>`: runtime child processes that have not ended. Default:
  **1,000,000**. Static elaborated processes and retained records of ended
  processes are excluded.
- `--max-call-depth=<n>`: nested task/function calls per process. Default:
  **10,000**. The runtime also guards the remaining simulation-thread stack.

The first three limits end with exit code 5; process and call/stack limits
end with code 6. A value of 0 disables each count limit except
`--max-call-depth`, which must be positive. `--max-scc-iter=<n>` limits convergence rounds within an island on either tier. The default is 65,536. A loop that reaches this limit reports `kirima-comb-not-converged` and exits with code 5.

For example, to use tighter limits during development:

```sh
"$KIRIMASIM" --max-steps=1000000 --max-slot-events=100000 \
  --max-procs=10000 --max-call-depth=1000 --top=tb \
  -f docs/examples/user_manual/files.f
```

The defaults normally suffice. If a limit fires, check the reported limit
and count, then inspect the reproducing design before raising it.
A `--max-steps` diagnostic also identifies the process.

### Stop policy and bounds warnings

- `--stop=finish`: `$stop` ends the simulation with code 0; the default.
- `--stop=ignore`: `$stop` returns and the calling process continues.
- `--stop=error`: `$stop` ends with code 1. The reason remains `stop`.
- `--stop=suspend`: `$stop` suspends the simulation until the standard input has a line
  `continue`, which goes on at the same simulation time, or `finish`, which ends it. The
  commands can come from a terminal or a file: `kirimasim --stop=suspend tb.sv < commands`.
- `--bounds-check=warn`: warn about invalid packed selections and fixed-array
  indices at runtime, once per source position, and report access counts at
  the end. `--bounds-check=off` is the default. Warnings do not change the
  values produced by these accesses or make the run fail.

```sh
"$KIRIMASIM" --bounds-check=warn --stop=error --top=tb \
  -f docs/examples/user_manual/files.f
```

These bounds diagnostics are not a check of every container operation.
Detailed coverage and examples are in [P1 features](P1_FEATURES.md).

### Report removed pulses

Use `--report-pulses` to see transitions removed by inertial delays in continuous
assignments, gates, UDPs and delayed strength/switch models. Each cancellation
prints a source-positioned stderr note with its exact time. The option preserves
values, event scheduling, stdout and counters. It is off by default; repeated
cancellations at one position are all reported. Identical pending values,
transport NBAs and ending the simulation produce no pulse notes. See the
[example](P1_FEATURES.md#report-removed-pulses).

## Record VCD waveforms

Waveforms record selected signals during execution, so a missing signal or transition
should be checked against the [selection and recording
limits](FAQ.md#why-is-a-signal-or-transition-missing-from-vcd).

```sh
"$KIRIMASIM" --wave=counter.vcd --top=tb -f docs/examples/user_manual/files.f
"$KIRIMASIM" --wave=counter-dut.vcd '--wave-scope=tb.dut' \
  --top=tb -f docs/examples/user_manual/files.f
```

Open the resulting VCD in a viewer that accepts VCD files. Output paths are
relative to the working directory. An existing file of the same name is
overwritten when dumping starts.

`--wave-scope=<pattern>[,<pattern>...]` selects scopes and their descendants.
Patterns match hierarchical scope names: `*` matches any characters, `?` one
character. A match on an enclosing scope also selects its descendants.
Quote patterns so the shell does not expand them:

```sh
"$KIRIMASIM" --wave=counter-filtered.vcd '--wave-scope=tb.dut*' \
  --top=tb -f docs/examples/user_manual/files.f
```

By default, VCD records the settled value at the end of each time slot.
`--wave-glitches` records intermediate changes within the slot too.

You can instead add this block to the example's `tb` module and run without
`--wave`:

```systemverilog
initial begin
  $dumpfile("counter-from-design.vcd");
  $dumpvars(0, tb);
end
```

`$dumpvars(0, tb)` includes the scope and all levels below it. The control
tasks `$dumpoff`, `$dumpon`, `$dumpall`, `$dumplimit` and `$dumpflush` are also
supported. With `--wave`, the command line supplies the file and selection,
so design calls to `$dumpfile` and `$dumpvars` are ignored with warnings;
the other control tasks still act. Without `--wave`, `--wave-scope` and
`--wave-glitches` apply to the design's own dumping.

The current VCD output covers supported static nets/variables and scopes;
unpacked arrays, automatic variables and dynamic data such as strings and
queues are omitted. Interface and program instances appear as VCD module
scopes for their supported static signals.
Use `--wave=counter.fst` for native FST, with the same selection and controls.
Without `--wave`, changing a source `$dumpfile` suffix to `.fst` still produces
VCD. FST uses native doubles for reals and a soft compressed-block `$dumplimit`;
the final file may exceed its requested limit. `$dumpflush` requests a flush,
and closing finalizes the readable file. Viewer interoperability and performance
remain unconfirmed; see [execution evidence](notes/fst-execution.md).
`$dumpports` writes the ports of module instances, with their strengths and the
side that drives them, to extended VCD files. A dump file that cannot be
opened produces a warning and simulation continues, so check that the file
was created. See the [waveform specification](spec/WAVEFORM.md).

## Collect output and statistics

Ordinary simulation output is separated into two streams:

- **stdout**: design output from `$display`, `$write`, `$strobe`, `$monitor`
  and related tasks directed to stdout.
- **stderr**: kirimasim's version/seed/argument line, diagnostics, reporting
  tasks such as `$error` and `$warning`, and termination messages.

Capture them separately when comparing design output:

```sh
"$KIRIMASIM" --top=tb -f docs/examples/user_manual/files.f \
  > design.out 2> diagnostics.log
```

`--autoflush` flushes stdout after each display/write/strobe/monitor task,
including file tasks targeting stdout. Use it when a pipe or interactive
reader needs to see output while the design is still running.

```sh
"$KIRIMASIM" --autoflush --top=tb -f docs/examples/user_manual/files.f
```

To keep a copy of the simulation output while still seeing it, name a new file:

```sh
"$KIRIMASIM" --logfile=sim.log --top=tb -f docs/examples/user_manual/files.f
```

The log holds stdout only. kirimasim refuses an existing file, so remove the old log or choose another name first.

### Get counters

```sh
"$KIRIMASIM" --stats=json --top=tb -f docs/examples/user_manual/files.f \
  > stats.out 2> diagnostics.log
tail -n 1 stats.out
```

`--stats=json` appends one JSON object as the last line of stdout. The preceding
design output is still present, so the entire file is not a JSON document.
Useful keys include `sim.end_reason`, `sim.end_time`, `sched.time_slots`,
`sched.events.active`, `nba.scheduled` and `vm.instrs`. `sim.end_time` is in
ticks of the design's global precision, not necessarily nanoseconds. These
are operation counts, not elapsed-time or memory measurements.

Counters are also available with `parse` or `--dump-sir`; the counters reflect
the work of that mode, not a simulation. See [performance counters](spec/PERFORMANCE.md).

## Use system tasks and data files

Implemented tasks include display/formatting, file input/output, memory-file
loading, time and type queries, random values and execution control.
Supported forms and argument types are listed in [P1 support](P1_SUPPORT.md).
Source `%p`/`%0p` support the [documented typed values](notes/source-pattern-formatting.md);
see the [runnable example](P1_FEATURES.md#assignment-pattern-formatting).
Resolved-strength [`%v`](notes/strength-format-execution.md) preserves supported nets’ complete strength intervals; non-net integral arguments use Strong formatting.

For a small memory-file example, save the following as `memory_demo.sv` in
your working directory:

```systemverilog
module memory_demo;
  logic [7:0] memory [0:3];
  initial begin
    $readmemh("memory.hex", memory);
    $display("first=%h last=%h", memory[0], memory[3]);
  end
endmodule
```

Create `memory.hex` beside it:

```text
10 20 ab ff
```

```sh
"$KIRIMASIM" --top=memory_demo memory_demo.sv
```

The output is `first=10 last=ff`. With no future events, the design ends
normally with reason `quiescent`; a clocked testbench usually needs an
explicit `$finish` instead.

Relative file names passed to `$readmemh`, `$fopen`, `$dumpfile` and similar
tasks are resolved from the process's working directory. Check descriptor
and return values when using file tasks. Fixed arrays, dynamic arrays and
queues have different supported operations; see the
[container examples](P1_FEATURES.md#dynamic-arrays-and-queues) before moving
code between them.

## Interpret exit codes

Normal simulator termination does not by itself prove that a design self-check passed;
see the [exit-0 FAQ](FAQ.md#does-exit-0-prove-my-self-check-passed) when writing test
scripts.

Capture the executable's exit status in your build or test script:

- **0**: normal `$finish`, no events left (`quiescent`), or the default
  `$stop`. A simulation-time limit also returns 0 with `--max-time-ok`.
- **1**: `$fatal`, `$stop` with `--stop=error`, or an otherwise successful run that reported `$error` with `--fail-on-error`.
- **2**: invalid command line or input, unsupported constructs, or a runtime
  design error.
- **3**: an internal kirimasim error, such as a SIR verifier failure.
- **4**: simulation-time or wall-clock limit reached, subject to the
  simulation-time-only exception above.
- **5**: a limit on execution without advancing time.
- **6**: runtime process, call-depth or simulation-stack resource limit.
- **130**: SIGINT, usually Ctrl-C.

For a self-check that must fail an automated run, use `$fatal`, for example
`if (actual !== expected) $fatal(1, "mismatch");`. To collect several failures, report them with `$error` and run:

```sh
kirimasim --result=result.json --fail-on-error tb.sv
```

The testbench continues through `final`. One or more errors change a successful exit to code 1.
The JSON records the first error, severity counts and the reason the simulation ended.
For errors at several places, read `error_places`. Each entry gives the first message and
time at that location and the number of reports there. Two instances of a module have
separate entries. After 100 places, `error_reports_omitted` counts the reports from other
places. The first 100 counts continue to grow.
Create the destination directory before starting the run.

The numeric argument to `$finish` or `$stop` selects a reporting level, not
an operating-system exit code. `$finish(2)` also requests statistics.

During simulation, a first Ctrl-C requests an orderly stop at a safe point
and execution of `final` procedures; a second ends the process immediately.
During compilation, SIGINT has the operating system's ordinary behavior.

## Troubleshoot a design

For stage-by-stage reduction, SIR inspection and worked diagnostic examples,
see the [Debugging Guide](DEBUGGING.md). For rerun scope and test-result
interpretation, see [Validation](VALIDATION.md).

### A header or data file cannot be found

Check the working directory and the paths in `-f`. Add the include directory
with `-I<dir>`, `-I <dir>` or `+incdir+<dir>`. Include search paths do not change
where runtime file tasks look for their data files.

### A module cannot be found

List its source explicitly, or use `-y <dir>` / `--libdir=<dir>` with a
matching filename, such as `counter.sv` for module `counter`. Use `+libext+<ext>`
when another library extension is needed. An `-I` directory only supplies
include lookup; a library directory does not supply headers. See the
[library example](#find-library-modules).

### Parse succeeds but simulation fails with code 2

`parse` only exercises slang's frontend. Run `--dump-sir` to check lowering,
then inspect the first positioned diagnostic. A legal SystemVerilog form
can still be unsupported by kirimasim. Reduce the example and check
[P1 support](P1_SUPPORT.md) for the particular form and storage type.

### Signals contain X or Z

kirimasim preserves four-state values. Uninitialized ordinary four-state
integral variables start as X; undriven ordinary wire nets resolve to Z
unless another driver or net kind determines a value. Check reset and
drivers, and use `%b` or `%h` to inspect values.

`--init-values=zero`, `one` or `random` changes defaults of uninitialized
four-state integral variables and fresh memory elements. Explicit initializers,
nets, two-state variables and invalid-read defaults keep their standard values.
`random` uses `--seed` independently of the design's `$random` and `$urandom` streams.
Non-X modes print a note after the version line; `--init-values=x` restores
the default. See the [example](P1_FEATURES.md#source-initial-values).

Use `--cond-x=warn` to report X/Z bits in `if` and `?:` conditions and `case`
selectors. It warns once per source position and prints the number of X/Z
evaluations at the end. A value such as `2'b1x` is reported even though its known 1 makes
the condition true. Values and branch selection are preserved. The default is
`--cond-x=off`; `--cond-x=error` raises a design runtime error and runs `final`.
Diagnostics reached inside `final` follow the existing final-termination
policy and retain the reason decided before `final` began.

### A run hangs or reaches a limit

Look for a loop without a wait, a repeated `#0`, processes waking one another,
or a free-running clock with no finish condition. For code 5, check the
reported limit and count; `--max-steps` also identifies the process.
For code 6, check recursion
and runtime fork creation. Use the time and resource options above to bound
an investigation.

### A waveform is missing a signal or a transition

Check dump-file warnings, scope patterns, the signal's storage/type and the
current VCD limitations. Try `--wave-glitches` for changes within one time
slot. A successful simulation exit does not imply that a dump file opened.

### An option from the specifications is rejected

The specifications also describe planned behavior. Options such as
`--log` and `--diag-format=json` remain planned. Use shell
redirection for log files. `--help` gives a short list; the sections above
describe the currently accepted interface, including frontend plus-options.

<a id="always-star-order"></a>

### Results with `always @*` changed after 0.7.1

Since 0.7.2, `always @*` runs in dependency order inside a static island, as `always_comb` already did. Settled values stay the same. What happens on the way to them can differ:

| What you see | 0.7.1 | 0.7.2 | To check |
| --- | --- | --- | --- |
| Changes of `y` in [comb_order.sv](examples/islands/comb_order.sv) when `a` rises | 2 | 0 | `--disable-pass=islands` gives 2 again |
| `always @* y = !(a & b)` with `--state=2`, while `a` and `b` stay 0 | `y=0` | `y=1` | The four-state default leaves `y` as before |

In the first case, `y = a ^ second` runs before or after `second` follows `a`. The standard allows both orders, so a testbench should not count such pulses. Sample after the signals settle, for example on a clock edge or with `$strobe`. In four-state mode, a result that changes with `--disable-pass=islands` depends on the evaluation order.

### Results differ from another simulator

Record both versions, input files, options, seed, stdout, stderr and exit
codes. Check races, initialization, time precision and unsupported forms
before comparing outputs. Check [P1 support](P1_SUPPORT.md) for remaining
restrictions on nets, switches and other constructs. Complete IEEE or Icarus
feature equivalence has not been established.

## Find support and report problems

The [Reference Manual](REFERENCE_MANUAL.md) collects the implemented CLI,
defaults, task index and runtime outcomes in one place.

The 2026-10-29 extension supports input-only clocking blocks with default or
explicit `#1step` and `@(cb)`, and strength-preserving static partial
input/output net ports. See [P1 support](P1_SUPPORT.md) for the exact subset;
broader partial-port forms remain unsupported. This extension is newer than
the manual's source baseline. P5.4 adds `#0` and `#d` skews, outputs, inouts,
synchronous drives, `##n` cycle delays with `default clocking`, and clocking
blocks through virtual interfaces (see the [Reference Manual](REFERENCE_MANUAL.md)).

- [P1 support](P1_SUPPORT.md): implemented forms and remaining restrictions.
- [P1 examples](P1_FEATURES.md): additional runnable language examples.
- [CLI specification](spec/CLI.md), [system tasks](spec/SYSTEM_TASKS.md) and
  [waveforms](spec/WAVEFORM.md): detailed contracts; check implementation
  status when a section describes planned work.
- [P1 exit report](notes/p1-m8-report.md) and [October 28 criteria audit](history/P1_CRITERIA_GAPS_2026-10-28.md).
- [CONTRIBUTING](../CONTRIBUTING.md): issue forms and participation rules.

Report a problem through the repository's issue forms. Include a minimal
original reproducer, the exact command and working-directory layout,
`--version`, expected and actual results, and the exit status. For timing or
random problems, include timescales and the seed. Do not include confidential
designs or copied standard text; describe the issue in your own words and
cite the relevant standard clause when known. The repository currently
accepts issues and specification proposals rather than pull requests.
