# The Ibex performance gap between kirimasim and Xezim, and ThinLTO

[日本語](ibex-xezim-analysis.ja.md) · December 23, 2026 · [Worker counts](../measurements/2026-12-23/native-parallel/README.md)

**kirimasim native executed about 2.055 times as many host instructions per Ibex cycle as Xezim.** It retired about 1.8% more instructions per second. The instruction count accounts for most of the elapsed time gap. It depends both on how often each simulator performs an operation and on the code the compiler emits for it. This experiment cannot isolate the contribution of either language or compiler.

## 1. Accounting for the time difference

The [December 12 runs](../measurements/2026-12-12/ibex-coremark.json) used prebuilt models, four-state Ibex and one CoreMark iteration on an Apple M5 Max running macOS 27.2.1 on arm64. All seven runs per engine exited successfully at cycle 433,198 and matched all five CRCs. The instruction counts refer to the Mac CPU. Ibex runs a separate RISC-V instruction stream.

| Metric | kirimasim native 0.6.1 | Xezim 0.11.7 development build |
| --- | ---: | ---: |
| Revision | `2e638711` | `d79a26a4` |
| Median time to completion | 9.6961 s | 4.7916 s |
| Median time for one cycle | 0.0842 s | 0.0280 s |
| Difference | 9.6119 s | 4.7636 s |
| Host instructions per simulated cycle | 488,044 | 237,513 |
| Host instructions per second | 22.00 billion | 21.60 billion |

For both time and instructions, subtracting the one-cycle median from the full-run median reduces the effect of startup and loading. For the remaining 433,197 cycles, dividing the instruction ratio by the throughput ratio gives a time ratio of **2.0548 / 1.0184 ≈ 2.018** using the [unrounded measurements](../measurements/2026-12-23/native-parallel/measurements.json). At unchanged throughput, matching that time would require about 50.4% fewer instructions. This estimates the scale of the improvement required.

On the [25 fixed designs that day](../BENCHMARKS.md#p7-ibex-2026-12-12), kirimasim native was faster on 19 of the 24 with matching output. It was about 28.4 times as fast on `comb_chain`, while Xezim was about 4.46 times as fast on `nba_burst`. We excluded `gate_udp` because its output differed. The Ibex ratio does not generalize across designs.

## 2. Language and build settings

The kirimasim executable used C++ with Apple Clang 21 at `-O3`. Xezim used Rust with rustc 1.100.1 at `opt-level=3`. Its [Cargo profile](https://doc.rust-lang.org/cargo/reference/profiles.html#lto) also set `lto="thin"` and `codegen-units=1`, giving one code generation unit per crate. The engines use different data structures and execution strategies. These runs cannot predict the effect of porting kirimasim to Rust.

[The measured Xezim revision](https://github.com/aionhw/xezim/blob/d79a26a4fd0fb48aadbe785d97dae6566129713f/README.md#L113-L134) describes checking waiters on writes to watched signals and using two states until X or Z requires four. The time saved by each mechanism on Ibex is unknown. Switching kirimasim itself from four to two states shortened its run by about 1.7% under different conditions.

### What ThinLTO can see

The linker combines compiled files into an executable or library. Link-time optimization (LTO) lets the compiler examine calls between separately compiled files. It can run together with an optimization level such as `-O3`.

| Clang settings | Optimization scope and build cost |
| --- | --- |
| `-O3` alone | Usually one `.cpp` file and the headers it includes at a time. |
| `-O3 -flto=thin` | The compiler examines summaries of the files and imports selected function bodies. It can optimize files in parallel and limit memory use. |
| `-O3 -flto=full` | The compiler combines the participating intermediate code in a single module. Link time and memory requirements can grow with the design. |

[ThinLTO parallelism](https://clang.llvm.org/docs/ThinLTO.html) occurs during the build. The `--sim-threads` option controls a separate pool of workers during simulation.

For example, [armNative in the VM](https://github.com/kurochan001/kirimasim/blob/a1786103c6a7/src/vm/vm.cpp#L3363-L3369) takes another path if the wait count is zero. Its callee, [Scheduler::waitPrepared](https://github.com/kurochan001/kirimasim/blob/a1786103c6a7/src/kernel/sim.cpp#L2680-L2695), also tests the count. If the compiler inlines the callee and proves the value cannot change in between, it can drop the second test. Whether it does so here remains unconfirmed.

## 3. Where simulators use ThinLTO

The [recorded build settings](../measurements/2026-12-12/ibex-coremark.json) and the linked documentation distinguish the tool executable from the program built for each design. An unconfirmed entry means that the available evidence does not establish the setting.

| Tool | Tool executable | Design and runtime |
| --- | --- | --- |
| Xezim `d79a26a4` | **ThinLTO enabled** in the measured release build | The engine loaded a saved design with JIT disabled. |
| Verilator 5.054 | Unconfirmed for the translator | **Optional**. The default build below used no LTO flag. Passing flags to Clang enabled ThinLTO for generated C++ and the runtime. |
| Lyra `c5472293`, `a567cfd8` | Unconfirmed for the compiler | [Off by default](https://github.com/hankhsu1996/lyra/blob/a567cfd8d5ce30c930bd277d9741d2a5876644e7/docs/decisions/the-design-is-optimized-with-the-runtime-at-the-link.md#L16-L29). With [`--lto`](https://github.com/hankhsu1996/lyra/blob/a567cfd8d5ce30c930bd277d9741d2a5876644e7/docs/architecture/building_a_program.md#L161-L188), the LLVM backend uses ThinLTO across the design and runtime. The C++ backend tries ThinLTO, then GCC LTO, then a plain build if neither is available. |
| Icarus Verilog 14.0 development build `a2f4a3ac` | Recorded C/C++ flags were `-O2 -g0`, with no LTO flag recorded | In the [default flow](https://steveicarus.github.io/iverilog/usage/getting_started.html), `vvp` executes the output of `iverilog`. There is no native link per design. |
| kirimasim native `2e638711` | `-O3`, with no LTO flag recorded | [Generated C++20](https://github.com/kurochan001/kirimasim/blob/2e6387111581c5741685d76d24c0697f3fd941fc/src/driver/native_model.cpp#L155-L167) becomes a separate `-O2` shared library. ThinLTO on the executable alone cannot inline across the boundary to a model loaded later. |

### Verilator build check

The [Verilator guide](https://verilator.org/guide/latest/simulating.html#benchmarking-optimization) discusses potential benefits when linking DPI code and longer builds for large models. Its example uses GCC's `-flto`. We used Apple Clang 21 on macOS 27.3 to build a circuit that adds the numbers 1 through 32, with `--binary --timing --threads 1`.

| Additional options | All four compilations | Final link | Model object |
| --- | --- | --- | --- |
| None | `-Os` | No LTO flag | Mach-O (arm64) |
| `-CFLAGS -flto=thin -LDFLAGS -flto=thin` | `-Os -flto=thin` | `-flto=thin` | LLVM bitcode |

Both executables printed `sum=528` and exited successfully. This check did not measure speed.

### Reading the earlier Lyra results

The [December 1 revision](https://github.com/hankhsu1996/lyra/blob/c5472293f928684386ae131c5b16182055a8e96f/docs/architecture/building_a_program.md#L145-L172) already offered `--lto`. The [Linux Ibex runs](../measurements/2026-12-01/ibex-linux-engines-lyra-single-unit.json) omitted it in all three configurations, including `-O3` and the C++ backend. The [drop from 24.704 s to 20.878 s](../BENCHMARKS.md#ibex-coremark-linux-lyra-single-unit) measured a change in the LLVM backend's optimization level. A test of ThinLTO would compare `-O3` with `-O3 --lto` on the same host and input.

## 4. Where Ibex spent time and how much ran in parallel

In the [December 23 counts](../measurements/2026-12-23/native-parallel/README.md) at `1ec6d8bbd213`, only 7 of 833 Ibex processes considered for parallel evaluation were eligible. Each island, a group the scheduler evaluates together, had at most 3 candidates. This fell short of the threshold of 16, so workers handled no evaluations even with a limit of eight threads. A prototype that widened eligibility assigned about 0.063% of evaluations to workers over 50,000 cycles. In a separate 60,000-cycle test, it was slower in all six pairs and increased median time by 5.33%.

On four-state Ibex, 243 wire transfers accounted for 32,141,728 of about 130 million native calls inside islands (24.66%). Two sampling runs of the execution loop gave the following ranges.

| Work | Share of samples |
| --- | ---: |
| Signal writes including callees | 31.67–32.70% |
| Change notifications including callees | 19.84–20.97% |
| Wire transfers including callees | 12.52–13.27% |
| Generated transfer bodies alone | 3.57–4.14% |

A notification triggered by a transfer counts in both rows, so these shares overlap. Shortening the generated transfer bodies alone saved at most three instructions per call and reduced host instructions by 0.03% over the first 60,000 cycles.

## 5. A prototype shortening resumption and notification

A December 23 prototype based on `a1786103c6a7` shortened resumption of native continuous assignments with fixed wait targets. It also reused the last queue destination for consecutive notifications to the same island. **The 2.05% decrease in Ibex time measures these two changes together.** The effect of ThinLTO remains unmeasured. This note reports the experiment only. The implementation is separate.

| Runs within the load limit | Baseline → prototype | Time change | Observation |
| --- | ---: | ---: | --- |
| Four-state Ibex, full run | 9.988 s → 9.783 s | −2.05% | Faster in all six pairs, 2.99% fewer host instructions |
| Two-state CVA6, first 20,000 cycles | 6.010 s → 5.632 s | −6.28% | Inconclusive with 21–24% variation |
| Four-state fixed 25 | Geometric mean of time ratios 1.0020 | +0.20% | Within run variation |
| `bus_fabric` | 0.3368 s → 0.3154 s | −6.36% | Faster in all five pairs |
| `event_fanout` | 0.5168 s → 0.4898 s | −5.23% | Faster in all five pairs |
| `mem_rw` | 1.0498 s → 1.1641 s | +10.89% | Median of paired changes +0.11% |
| `clock_domains` | 0.0519 s → 0.0561 s | +8.02% | Median of paired changes −1.62% |

Each CPU configuration ran six times with the order reversed between pairs. On Ibex, median absolute deviation divided by the median was 0.23% for the baseline and 1.03% for the prototype. For each fixed design, we subtracted the one-iteration median from the prescribed-count median and reran designs whose one-minute load exceeded 9. Standard output matched across the 500 accepted runs. The last two rows need rechecking because the ratio of medians and the median of paired changes differ substantially.

We excluded further CVA6 runs and the eight-thread Ibex trial due to high load. The prototype passed 5,599 selected release tests, 97 selected dev tests and PerfCount in both builds. Sections 1 and 5 cover separate experiments. We did not time the prototype against Xezim.

## 6. What to measure next

1. **ThinLTO on the executable.** Build the same release revision twice in separate directories at `-O3`. Add [`-flto=thin` at compilation and final link](https://clang.llvm.org/docs/ThinLTO.html#basic-usage) to one build. Load the same `-O2` model in both. Record run time, host instructions, build time, peak memory during linking and executable size.
2. **Model optimization.** Keep the executable fixed and compare `-O2` and `-O3` for generated C++. Testing the cross-boundary effect seen in Lyra's build strategy requires a separate experiment linking the model with frequently called kernel functions.
3. **Profile-guided optimization (PGO).** Include designs outside the training set in the evaluation.

Follow the [trial criteria](p15-fewer-events-plan.md#how-each-trial-runs). Keep inputs, value mode, thread count and `-ffp-contract=off` fixed. Warm the cache, alternate order for at least five runs and report build and run times separately. Check output, waveforms, event order, exit status and logical counters. Acceptance requires an improvement beyond variation on Ibex or CVA6, with no regression beyond variation on either CPU or the geometric mean of the fixed 25.
