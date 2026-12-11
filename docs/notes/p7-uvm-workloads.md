# P7: the UVM workloads, first runs

[日本語](p7-uvm-workloads.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-07. [Decision 16 of P5](p5-exit.md#decisions) chose three AVIPs of mbits-mirafra, each under the MIT licence, as the UVM workloads of PERFORMANCE 2, and left to P7 whether they run on kirimasim. This note records the first runs and the two questions they raise. It times nothing: the runs used a dev build, and the measurements of PERFORMANCE 5.3 come after the questions.

## How they ran

- **The workloads:** `apb_avip` (`main` at `b9e0f885`), `spi_avip` (`main` at `04d4c3ad`) and `i3c_avip` (`production` at `1b0637b2`), the commits of decision 16, cloned outside the repository. Nothing of them is copied here.
- **The library:** Accellera uvm-core 2020.3.1 with `UVM_NO_DPI`, as [kirimasim-uvm-tests](p5-uvm-bringup.md) pins and runs it.
- **The command:** `kirimasim --timescale=1ns/1ps +incdir+<uvm>/src -DUVM_NO_DPI <uvm>/src/uvm_pkg.sv -f <the AVIP's compile list> +UVM_TESTNAME=<test>`, from the AVIP's `sim/` directory, on macOS with a dev build that has Z3.

## What was found

| AVIP | Result |
| --- | --- |
| `apb_avip`, `i3c_avip` | Both base tests call `uvm_test_done.set_drain_time`. uvm-core 2020.3.1 keeps the class `uvm_test_done_objection` but declares no `uvm_test_done`, so the name is undeclared with this library on any tool; slang reports it. They need a UVM 1.2 library, or an edit of their sources, which this project does not make (question 1) |
| `spi_avip` | Needs `--compat=vcs` (or `all`): two `$sformatf` calls end with an empty argument after the last one the format uses, which slang reports as too many arguments under the default profile. Three constructs then stopped compilation as unsupported, and are now implemented (below). `SpiBaseTest` runs to its end at 100 ns with code 0 and one `UVM_ERROR` of the AVIP's scoreboard, which saw no transfer to compare; the base test starts no sequence, and whether the AVIP reports the same on other tools is not confirmed. `SpiSimpleFd8BitsTest` ends with `UVM_FATAL` "Randomization failed" at 110 ns (question 2) |

The three constructs of `spi_avip`, each fixed at the one place its rule names, with a matrix:

| Construct | Rule | Commit | Matrix |
| --- | --- | --- | --- |
| `$` as a bound of a `dist` range: `[11:$] :/ 6` | 11.4.13, 18.5.3 | `e6451926` | `gen_constraint_unbounded_matrix.py`, 24 tests |
| `std::randomize(p)` of a class property `p` in a method | 18.12, 8.11; SIR_SPEC 5.8 amended | `be741710` | `gen_std_randomize_property_matrix.py`, 17 tests |
| A class-handle variable of an interface written through a virtual interface: `bfm.proxy = this` | 25.9; the P5.4 proposal, item 3 | `8d7209c1` | `gen_interface_class_handle_matrix.py`, 12 tests |

## Questions for the maintainer

1. **A UVM library for `apb_avip` and `i3c_avip`.** (a) Approve a UVM 1.2 library as a second external test library for these two, under the arrangement of uvm-core 2020.3.1; its licence and where to fetch it are not confirmed yet. (b) Measure `spi_avip` only, and record the other two as needing a library that the project does not use. Recommended: (b) now, and (a) only if one workload is too few for PERFORMANCE 2.
2. **Names through a handle in `randomize() with`.** The test writes `req.randomize() with { req.cs[0] == 0; req.masterOutSlaveIn.size() == 1; ... }`. By 18.7, `req.cs` does not resolve in the class of `req`, so it resolves from the scope of the call: through the handle `req`, which holds the object being randomized. kirimasim treats a property through any handle other than the object itself as a value of the state (`Lowerer::constraintName`), so `req.cs[0] == 0` compares the value `cs` had before the call, and the problem has no solution. Two readings: (a) as now, a name through another handle is a value of the state, and the test fails; (b) a property through a handle that holds the randomized object, or one of its `rand` handles' objects, when the call starts is that random variable. Reading (b) needs a check at run time, since the handle is known only then, and an amendment of RANDOMIZE_SPEC. Which reading the standard intends is not confirmed: 18.7 says where such a name resolves, not whether the variable it reaches is random. Recommended: decide before the measurements, as every transfer test of `spi_avip` randomizes this way.

**Decided 2026-12-07** (by the maintainer): question 2 takes reading (b). The rule, its change of RANDOMIZE_SPEC and its first slice are in the [proposal](randomize-handle-proposal.md), approved on 2026-12-08.

**Decided 2026-12-08** (by the maintainer, as recommended): question 1 takes (b). PERFORMANCE 2 measures `spi_avip` now; `apb_avip` and `i3c_avip` are recorded as needing a UVM 1.2 library, which the project does not use. Choice (a) comes back only if one workload proves too few.

## Rerun, 2026-12-11

The `2fc029a5` build stopped on `$countones(req.cs)` in 23 master sequence files. After the constraint lowering in `708df0c4`, both tests ran to `$finish` with exit code 0. The rerun used a macOS arm64 dev build with Z3, seed 0, `spi_avip` `04d4c3ad`, and Accellera UVM 2020.3.1 (`78c06547`) with `UVM_NO_DPI`. It used `--compat=vcs` and `--timescale=1ns/1ps`, with `-f ../SpiCompile.f` from `sim/synopsysSim`.

- `SpiBaseTest` finished at 100 ns. The scoreboard reported one `UVM_ERROR` because it had no MOSI transfer to compare. This matches the first run.
- `SpiSimpleFd8BitsTest` finished at 2,210 ns. The scoreboard reported five successful byte comparisons in each direction, MOSI and MISO, and no failed comparisons. The UVM summary reported zero errors and zero fatal messages. Four assertion attempts remained pending at finish.

The transfer test is ready for PERFORMANCE 5.3 measurements. This run checked behavior. The first timed series, of the same day and with three more transfer tests, is in the [baseline note](p7-uvm-baseline.md).

## Not confirmed

- Whether `SpiBaseTest`'s `UVM_ERROR` is what the AVIP reports on other tools.
- The other tests of `spi_avip`, after question 2.
- The licence and source of a UVM 1.2 library.
