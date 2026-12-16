# Preparing P4–P7 for P8

[日本語](p8-preparation.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-11-29. Base `83deb3ad`. Decisions are made by item. See [P7](#p7) for 7a and 7b. This note adds items to P4–P7 so that [P8](p8-design-introspection-plan.md) does not have to undo their work. It does not change the approved P4 gates or any part of the [P3–P7 roadmap](p3-p7-roadmap-revision.md) that is already approved; each item becomes part of its phase only when a person approves it, through that phase's own proposal.

P0–P3 are complete and need nothing: P8 reuses P2's SIR name table, which already keeps the parent's and the child's names when ports collapse (SIR_SPEC 3.5), and the SHA-256 that `analysis` has for the native model's identity.

## Summary

| Phase | Item | Why P8 needs it | P8 milestones |
| --- | --- | --- | --- |
| P4 | 4a. Keep the name table complete under fusion and direct slot access | Values are found by declared name | M2, M7, M8, P9 |
| P4 | 4b. Measure the front end's time on Ibex and CVA6 | The format of the saved database is chosen from these times | M1b |
| P5 | 5a. Divide static VPI objects with P8 M2, and give the VPI host objects without storage | Avoid building two VPI object models | M2 |
| P5 | 5b. Make one elaboration serve SIR, VPI reflection and introspection | No second elaboration, and the database describes what was simulated | M1b, M2, P9 |
| P5 | 5c. Dispatch `cbEndOfCompile` | A plugin must be able to read static objects right after elaboration | M2 |
| P5 | 5d. Parameter values through `vpi_get_value`, with the value text rules of P8 | One definition of how values are written | M2, M3 |
| P5 | 5e. Make cocotb an acceptance target of the remaining VPI | cocotb uses the same handles, iteration and parameter values, and tests written with it for other open-source simulators could run on kirimasim | M2, P9 |
| P6 | 6a. Decide whether `lib-create` exposes the introspection model | Its interface is designed once, without slang's types | M1, P9 |
| P6 | 6b. Reserve the saved database in the compiled model's directory | One elaboration for simulation and introspection | M1b |
| P7 | 7a. Keep the name-table check of 4a as a regression gate | Final tuning must not drop declared signals silently | M2, M8, P9 |
| P8 M1b | 7b. Measure the saved database on the UVM environments of P5 and P7 | The database's format must also hold for testbenches | M1b |

## P4

### 4a. Keep the name table complete under fusion and direct slot access

P4 fuses static islands and reads and writes slots directly; a signal inside a fused island may no longer have storage of its own. P8 finds a value by the declared name of a net or variable: the low connection of a port (M2), a value read during simulation ([P9](p9-simulation-control-plan.md)), the end of a chain through ports (M7), a signal in a VCD file (M8).

Every net and variable that the source declares keeps an entry in SIR's name table, and the entry says where its value lives:

- its own slot;
- a slot it shares with other names (collapsed ports and `alias`, as SIR_SPEC 3.5 already does), with the bit position where that differs;
- no storage, because a fused island keeps it only inside its evaluation; its value can be had only by the observation path that P4's pillar 2 defines.

A check compares the name table with the nets and variables that slang declares in the fixed 25 circuits and Ibex, for each tier, and fails on any declared signal without an entry. This adds to pillar 2's requirement to state when the conventional path is chosen: the outcome is recorded per name, so that a P8 tool can say "not stored, observe it" instead of failing without a reason.

### 4b. Measure the front end's time on Ibex and CVA6

Run `kirimasim parse` (parse and elaboration, no lowering or execution) on Ibex and on the CVA6 synthesis view next to the existing measurements, under the same recording rules (host, versions, five runs and the median). M1b chooses the saved database's format by comparing this time with the time to load the database. This needs no change of specification: `parse` exists already.

## P5

### 5a. Divide static VPI objects with P8 M2

P5's "remaining VPI" and P8's M2 both reach the static objects of IEEE 1800-2023 clause 37: ports, parameters, ranges, typespecs, and the low and high connections. Before P5's VPI milestone starts, its proposal says which of the two implements them. Whichever does, the VPI host gets:

- objects that have no run-time storage, and relations between objects (`vpiLowConn`, `vpiHighConn`, `vpiTypespec`, `vpiLeftRange`, `vpiRightRange`);
- iteration kinds taken from a table rather than the fixed list in `vpi_iterate` (`src/kernel/vpi_api.cpp`), so that M2 adds `vpiPort`, `vpiParameter` and `vpiRange` without restructuring.

### 5b. One elaboration for SIR, VPI reflection and introspection

`front::compile()` creates slang's `Compilation`, lowers it to SIR, builds the VPI reflection (`buildForeignReflection`) and then drops the `Compilation`. P8's builder must read that same `Compilation`: a second elaboration for introspection would double the front end's time, and a database written by `build` (6b) must describe exactly the design that was simulated. P5 adds a way for `front::compile()` to build the introspection model from its `Compilation` before dropping it, and returns the model with the SIR design. The model's types are slang-free, so the change to `CLAUDE.md`'s dependency table is the one P8 already lists (a library of model types that `front` may use).

### 5c. Dispatch `cbEndOfCompile`

The VPI host dispatches `cbStartOfSimulation` today; `cbEndOfCompile` was not found in `src/kernel/`. Adding it (the callback reasons of `vpi_register_cb`, IEEE 1800-2023 clause 38; the exact subclause is not confirmed) lets a plugin read the static objects as soon as elaboration ends, which is what M2's run without simulation needs.

### 5d. Parameter values through `vpi_get_value`

`vpi_get_value` on a `vpiParameter` returns the effective value after overrides, in the formats of P8: decimal and binary strings for integral values (the binary string keeps X and Z), `vpiRealVal`, and `vpiStringVal`. The text of each format is defined once and shared by VPI and P8's JSON, so that the two cannot disagree.

### 5e. cocotb as an acceptance target of the remaining VPI

cocotb (BSD licence; 2.0.1 was released on 2025-11-15, the version is checked again when P5 starts) runs Python testbenches inside a simulator through VPI. It supports open-source simulators such as Icarus Verilog and Verilator, so tests written for them could run on kirimasim too, and it reaches much of the VPI that 5a and 5d add: iterating over the hierarchy, handles of nets, variables and parameters, value changes, timed callbacks and writes. kirimasim's documents already say that cocotb needs P5's wider VPI ([P1_SUPPORT](../P1_SUPPORT.md)) and that it does not work yet ([FAQ](../FAQ.md)).

- Acceptance: a set of cocotb tests written anew for kirimasim (`CLAUDE.md`: tests of other projects are not copied), over the mechanisms cocotb uses (clock and reset, edges and timers, reads and writes of nets and variables, arrays and packed selects, parameters, `force` and `release`), gives the same results on kirimasim as on Icarus Verilog 13.0, which the project already uses as a reference. Where Icarus disagrees with the standard, the case is excluded and the reason recorded, as for the existing comparisons.
- Finding what is missing: run cocotb against kirimasim and collect the diagnostics kirimasim already gives for VPI routines and object kinds it does not support (VPI_SPEC). cocotb is under the BSD licence, so its source may be read where a diagnostic is unclear; GPL and LGPL code stays unread.
- Integration: cocotb chooses a simulator by a makefile per simulator and a Python runner. Whether kirimasim's makefile and runner are proposed to cocotb or kept in kirimasim's repository is decided in the P5 proposal.
- Time: record the time of each test on kirimasim and on Icarus, as P5 records the cost of each testbench feature.
- cocotb is a new tool for the project's tests, so installing it in CI needs a person's approval first.


## P6

On 2026-12-06 the maintainer judged P6 complete; 6a and 6b moved to P7 with the embedding part, and returned to P6 with it on 2026-12-07. LIB_EXPORT_SPEC 1 settles both: the library holds no introspection model (6a), and `<dir>/<name>.kdb` is reserved for 6b's database (embedding M4).

### 6a. Whether `lib-create` exposes the introspection model

LIB_EXPORT_SPEC decides whether the library that `lib-create` makes exposes the introspection model (a slang-free C++ or C interface), or explicitly not. Either way, P8 keeps slang's types out of the model's headers from M1, so that the interface is designed once.

### 6b. The saved database in the compiled model's directory

CLI.md lists `build` and `run <model>` under P3, but they are not implemented yet. Whichever phase implements them reserves a place in the compiled model's directory for the saved database of M1b. Its fingerprint is computed from the same inputs as the native model's identity (`design_sha256`), so that one elaboration serves simulation and introspection, and a stale database is found by the same rule as a stale model. The item is listed under P6 because P6 handles the packaging of compiled artifacts; if `build` comes earlier, the item moves with it.

## P7

The [P7 exit criteria](p7-exit-proposal.md) approved 7a as G9 on 2026-12-15. The [implemented regression](../VALIDATION.md#p7-checks) covers the fixed 25 and Ibex. Item 7b moved to P8 M1b.

### 7a. The name-table check as a regression gate

P7's final tuning of RTL and testbench performance keeps the check of 4a passing on every gate it measures. An optimization that removes storage records it in the name table, as in 4a; it does not drop a declared signal silently.

### 7b. The saved database on UVM environments

This measurement is now part of P8 M1b.

On the UVM environments that P5 and P7 measure, record the size of the saved database and the times to write and load it. Class objects are out of P8's scope, but these testbenches have large module and interface hierarchies, and M1b's format must hold for them too.

## Approvals this note needs

1. This note, and the short section in the [P3–P7 roadmap](p3-p7-roadmap-revision.md) that points to it.
2. Each item, through the proposal of its phase: P4's next proposal for 4a and 4b, P5's VPI proposal for 5a to 5e, LIB_EXPORT_SPEC and the proposal for `build` and `run` for 6a and 6b, and P7's gates for 7a and 7b.
