# SVG diagrams

[日本語](README.ja.md)

These original diagrams explain existing kirimasim behavior and boundaries.
The SVG files are the editable sources. They use text, paths and shapes, with
their own styles and a white background, so they display without a Mermaid
renderer, external fonts or scripts.

- [Development progress](development-progress.svg): the phases, and the milestones
  of the phase in progress, at the top of the [README](../../README.md).
- [Time of five test benches](p18-m0-shares.svg): the parts of the run on the
  interpreter tier, in the [P18 M0 measurements](../notes/native-testbench-m0-measurements.md).
- [Related repositories](related-repositories.svg): the 22 repositories that
  kirima-meta manages and how they connect, in the [README](../../README.md#related-repositories).
  It is taken from kirima-meta.
- [Debugging stages](debugging-stages.svg): the checks and diagnostic branches
  in the [Debugging Guide](../DEBUGGING.md).
- [VPI lifecycle](vpi-lifecycle.svg): compile-time registration and checks,
  followed by the mode-dependent runtime boundary in the
  [VPI execution note](../notes/vpi-execution.md).
- [Assignment capture](assignment-capture.svg): frame-owned snapshots versus
  independent pending operations, as described in
  [Architecture](../ARCHITECTURE.md#assignment-capture-and-suspension).
- [Execution tiers and the shared kernel](execution-tiers.svg) shows the source and saved-SIR entry points, the cache and VM fallback.
- [Timing VM and native runs](native-cache-runs.svg) shows how to include the first build when comparing one run or a series of runs in the [User Manual](../USER_MANUAL.md#native-workflow).
- [Levels of a static island](static-island-levels.svg) compares the ordinary path with level functions in [Architecture](../ARCHITECTURE.md#static-islands).
- [Rounds of a feedback loop in a level function](level-function-loop.svg) follows one loop through its rounds in the [proposal](../notes/loop-level-functions-proposal.md#2-the-rounds-of-a-feedback-loop) and in [Architecture](../ARCHITECTURE.md#static-islands).
- [Four flip-flops on one clock](level-function-clock.svg) compares the ordinary path with level functions in the [proposal](../notes/clocked-level-functions-proposal.md#2-one-pass-for-each-edge) and in [Architecture](../ARCHITECTURE.md#static-islands).
- [What the VM still runs on CVA6](native-body-locals.svg) counts VM instructions by reason, before and after generated code held locals, in the [proposal](../notes/native-body-locals-proposal.md#1-what-kept-cva6-in-the-vm).
- [Steps of P15 on 2026-12-26](p15-steps-2026-12-26.svg) shows the host instructions per cycle of Ibex and CVA6 after each step, in the [plan](../notes/p15-fewer-events-plan.md).
- [From kirimasim to Verilator on Ibex](two-state-gap-ladder.svg) and [the cost of small circuits](two-state-gap-circuits.svg) show host instructions per cycle in two-state mode, with scratch builds and a prototype, in the [analysis of the gap](../notes/two-state-verilator-gap.md).
- [Tests that another simulator passes and kirimasim does not](feature-gaps-2026-12-24.svg) counts them by feature in the [comparison of features](../notes/feature-gaps.md).
- [The order of a VPI array read](vpi-array-order.svg) numbers the elements that the example plugin in the [User Manual](../USER_MANUAL.md#read-an-array-from-a-vpi-plugin) reads.
- [Observing a nonblocking assignment](nba-observation.svg) follows a captured value through Active, NBA and Postponed in the [Reference Manual](../REFERENCE_MANUAL.md#hierarchy-procedures-and-scheduling).
- [Checking a fused island](fusion-tier-check.svg) follows the generated write trace and the live VM reference in [Architecture](../ARCHITECTURE.md#checking-correctness-and-performance).
- [Ibex / CoreMark runtime with 0.7.6](ibex-coremark-0.7.6.svg) shows [medians and ranges](../BENCHMARKS.md#ibex-0-7-6) for four-state and two-state runs.
- [CVA6 / CoreMark runtime with 0.7.6](cva6-coremark-0.7.6.svg) shows [medians and ranges](../BENCHMARKS.md#cva6-0-7-6) for four-state and two-state runs.
- [Ibex / CoreMark runtime with 0.7.5](ibex-coremark-0.7.5.svg) compares [kirimasim 0.7.5, 0.7.4 and 0.7.3](../BENCHMARKS.md#ibex-0-7-5) with Xezim 0.11.8 and Verilator.
- [Ibex / CoreMark runtime with 0.7.4](ibex-coremark-0.7.4.svg) compares [kirimasim 0.7.4 and 0.7.3](../BENCHMARKS.md#ibex-0-7-4) with Xezim 0.11.8, Icarus and Verilator.
- [Xezim 0.11.8 and kirimasim 0.7.4 native](daily25-xezim-0.7.4.svg) compares four-state speed on the [fixed workloads](../BENCHMARKS.md#daily-0-7-4) for two Xezim configurations.
- [Ibex / CoreMark runtime on December 26](ibex-coremark-2026-12-26.svg) compares [kirimasim 0.7.3 and Xezim 0.11.8](../BENCHMARKS.md#ibex-2026-12-26), with its JIT and with PGO + AOT, and the other simulators.
- [Xezim 0.11.8 and kirimasim 0.7.3 native](daily25-xezim-2026-12-26.svg) compares four-state speed on the [fixed workloads](../BENCHMARKS.md#daily-2026-12-26) for two Xezim configurations.
- [Ibex / CoreMark runtime on December 12 and 23](ibex-coremark-2026-12-23.svg) adds the [December 23 runs](../BENCHMARKS.md#ibex-2026-12-23) of kirimasim to the figure below.
- [Ibex / CoreMark runtime](ibex-coremark-2026-12-12.svg) shows the medians of [seven configurations](../BENCHMARKS.md#p7-ibex-2026-12-12), including Xezim, grouped by state mode.
- [Xezim and kirimasim native](daily25-xezim-2026-12-12.svg) compares four-state speed on the [fixed workloads](../BENCHMARKS.md#p7-daily-2026-12-12) where both engines matched the expected output.
- [Ibex/CoreMark wall time](ibex-coremark-p3-exit.svg) compares the VM and native with Icarus in four-state mode and single-threaded Verilator in two-state mode. [Conditions and P3 exit measurements](../BENCHMARKS.md#ibex-coremark-replay)
- [Ibex/CoreMark on Linux with Lyra](ibex-coremark-linux-lyra.svg) adds Lyra at its defaults and with `-O3` to Icarus, Verilator and kirimasim, measured in one Linux session on December 1. [Conditions and samples](../BENCHMARKS.md#ibex-coremark-linux-lyra-single-unit)
- [VM and native on 25 fixed workloads in 0.3.0](simulation-speed-0.3.0-vm-native-daily25.svg) shows warm speed and generated-code participation relative to the default VM.
- [VM and native on 25 fixed workloads in 0.2.2](simulation-speed-0.2.2-vm-native-daily25.svg) compares warm execution with the default VM at 1×.
- [0.1.3 and 0.2.2 on 25 fixed workloads](simulation-speed-0.1.3-0.2.2-daily25.svg) compares both releases against the Icarus timing from each measurement date.
- [0.1.3 and 0.2.1 on 25 fixed workloads](simulation-speed-0.1.3-0.2.1-daily25.svg) compares both releases against the Icarus timing from each measurement date.
- [0.1.3 and 0.2.0 on 25 fixed workloads](simulation-speed-0.1.3-0.2.0-daily25.svg) compares both releases against the Icarus timing from each measurement date.
- [0.2.0 and Icarus on 25 fixed workloads](simulation-speed-0.2.0-daily25.svg) shows speedup for the default four-state VM. [Per-workload timings and conditions](../BENCHMARKS.md#v020-daily25)
- [Simulation speed on 25 workloads](simulation-speed-0.1.3-daily25.svg) plots Icarus Δ divided by kirimasim 0.1.3 Δ. The [benchmark table](../BENCHMARKS.md#v013-daily25) gives the timings, definition of Δ and measurement conditions.

Figures of the plans P5 and P8 to P14 show what each plan proposes or has approved, not existing behavior; where a figure and its plan differ, the plan holds.

- [P5 milestones](p5-milestones.svg): the milestones of P5 in order, what each delivers, the decision each needs, and the work beside them, in the [P5 plan](../notes/p5-plan.md).
- [One design model, several views](p8-design-model.svg): the introspection model and its outputs in the [P8 plan](../notes/p8-design-introspection-plan.md#layers).
- [Controlling a run through a protocol](p9-control-protocol.svg): clients, the socket, the command queue and the pause points of the [P9 plan](../notes/p9-simulation-control-plan.md).
- [One result file per run](p10-result-file.svg): the stages that write `kirimasim.result/1`, read by kirimasim-regress, in the [P10 plan](../notes/p10-regression-outputs-plan.md).
- [Branches and the first difference](p11-checkpoint-branches.svg): branches from a checkpoint and per-slot digests in the [P11 plan](../notes/p11-checkpoint-triage-plan.md).
- [Code coverage flow](p12-coverage-flow.svg): where points are decided and counted, and the one coverage file, in the [P12 plan](../notes/p12-code-coverage-plan.md).
- [kirimasim and Surfer](p13-surfer-links.svg): waveform files, the WCP client and the CDSP bridge of the [P13 plan](../notes/p13-waveform-viewer-plan.md).
- [Integrated debug view](p14-debug-architecture.svg): the VS Code extension, the Python service and what it reaches, in the [P14 plan](../notes/p14-integrated-debug-plan.md).
- [Schematics in VS Code](p14-m1-flow.svg): from RTL through `inspect --schematic` to a view that opens the source, in the [P14 M1 proposal](../notes/p14-m1-proposal.md).

- [Feedback between generated code and the VM](p15-mixed-feedback.svg) traces a two-bit loop in [Architecture](../ARCHITECTURE.md#feedback-between-generated-code-and-the-vm).
- [Two flip-flops on the same edge](p15-clock-edge.svg) follows the sampled values through Active and NBA in the [P15 plan](../notes/p15-fewer-events-plan.md#m2-example-with-two-flip-flops).

Maintain the `.svg` and `.ja.svg` versions together. Keep the same connections,
ownership and scope in both languages. Edit labels and coordinates directly;
keep the root `viewBox`, arrow-line/head coordinates, accessible `title`/`desc`
and the embedding document's alternative text consistent. Check the displayed
text and edges after editing, including the Japanese font fallback.

The diagrams summarize the linked prose and approved contracts. Their arrows
show processing order or ownership; the assignment diagram has no time scale
or scheduler-region ordering. Keep the source/type limits and exceptional
cases in the accompanying text.
