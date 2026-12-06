# P5.0: bring-up of the UVM library

[日本語](p5-uvm-bringup.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `0444094d`. This is the note of item 1 and the ledger of item 2 of the [P5.0 proposal](p5-uvm-inventory-proposal.md) (approved on 2026-11-29), carried out by work items 2 to 4 of the [P5 plan](p5-plan.md#p5-0). It records the pinned library, how the UVM suite is run against a build of kirimasim, and the first blocker of each bring-up stage on `main`. It changes nothing under `docs/spec/` and no code.

<a id="coverage-and-export-tasks"></a>

## Coverage exclusions and synchronous exported tasks

On each of macOS arm64 and Linux arm64, 52 wildcard designs ran 416 times and 78 exclusion and signed-range designs ran 1,872 times. For each of 1,248 illegal samples, all group counters matched the snapshot taken before the sample. Source and saved SIR agreed across both tiers.

The DPI matrix ran 32 designs 256 times per OS. Its 1,536 calls from C into synchronous SV tasks and functions checked scope restoration, output writeback and normal task status. Eighteen observations agreed with Verilator 5.054 on outputs and side effects. That tool’s generated header declares a void export-task return, so both kirimasim tiers checked the C integer status separately. [Measurements](../measurements/2026-12-04/p5-coverage-and-export-tasks.json)

<a id="exports-and-ordering"></a>

## Exported DPI functions and constraint ordering on 2026-12-04

On each of macOS arm64 and Linux arm64, 61 designs ran 488 times and checked 12,192 C-to-SV function calls. The cases cover scope changes, reentry, four-state packed values including 129-bit vectors, and aliased output storage. Rerunning the 61 Accellera UVM 2020.3.1 designs reproduced all 57 passes and the same four differences on both tiers.

Eight configurations of `solve before` made a total of 262,144 draws per OS. Disabling or overriding the declaring block reproduced the unordered control for each seed. The 81 cycle and acyclic runs included dynamic handle aliases and saved SIR. [Measurements and controls](../measurements/2026-12-04/p5-exports-and-ordering.json)

<a id="foreign-integration"></a>

## DPI-enabled runs on 2026-12-04

Using Accellera UVM 2020.3.1 and `--uvm-dpi`, we ran the 61 external fixtures marked for the HDL or command-line VPI backend. On each OS, the VM from source (seed 1) and native from saved SIR (seed 73) each passed 57 of 61. The same four designs differed. Twelve fixtures used the external HDL call counter. The separate DPI-disabled short suite passed 124 of 124 on each OS.

- The force fixture expects access to fail without a vendor-specific `__VforceEn` marker. Force, release and read all succeeded on the exposed design signal.
- The config DB fixture missed the expected digit match for a regular expression in the field name. In `uvm_resource_pool.svh`, UVM looks up the field by exact name before matching scopes.
- For an inaccessible register path, the fixture expects a warning. UVM's `uvm_reg_mem_hdl_paths_seq.svh` tried to read the path and emitted a UVM_ERROR.
- When a later request cannot override the maximum quit count, UVM's `uvm_report_server.svh` reports an information message. The fixture observed zero warnings.

With cocotb 2.1.0, all 60 runs on each of macOS arm64 and Linux arm64 agreed on ten values and times per run. Icarus 13.0 and kirimasim's VM and native tiers agreed on reset, clock edges, memory, selections, parameters and force/release. For imported DPI tasks, 30 designs ran 240 times on each OS, making 440 calls and checking 1,600 array elements. Task suspension and resumption, exports and the remaining constraint, assertion, coverage and VPI requirements are still open. [Per-test results and timing data](../measurements/2026-12-04/p5-foreign-integration.json)

<a id="rtl-tests"></a>

## RTL tests and short sets on 2026-12-05

kirimasim `4fb733d7` (Release, macOS 27.2.1 arm64), kirimasim-uvm-tests `761b6441`, UVM 2020.3.1 with `UVM_NO_DPI`, seeds 1 and 73, the VM and the native tier from source. [Record](../measurements/2026-12-05/p5-uvm-rtl-and-short-sets.json)

- **The 14 RTL tests** keep a virtual interface in a class property and drive the design through it. Before P5.4's [virtual interfaces and clocking blocks](p5-clocking-vif-proposal.md), each stopped at that property. After slice 3, each stopped at `src/base/uvm_resource.svh:93`, where `uvm_resource#(T)::m_value_as_string` formats a value with `%p` and `T` is a virtual interface; SYSTEM_TASKS 3.9 now gives that form (`bus@2`). Now 12 of the 14 match at both seeds on both tiers.
- **The other two** print the same lines in all four runs, and kirimasim-uvm-tests already lists both among its [known differences](https://github.com/kurochan001/kirimasim-uvm-tests/blob/main/docs/known-differences.md), with the lines kirimasim prints. In `test_rtl_field_frontdoor_write_preserves_unmodeled_byte`, the pinned `uvm_reg_map` also enables the low byte when it shifts a field of the high byte, so the write has mask 3 and clears the unmodeled byte (cause: the library). In `test_rtl_hw_reset_sequence_reads_the_register_file_through_the_adapter_134`, the pinned `uvm_reg_hw_reset_seq` does not read a register whose only field is volatile, so it reads three registers, not four (cause: an interpretation of 1800.2-2020 E.1; Verilator 5.052 and 5.054 read three as well, as that list records).
- **The 31 short-set tests** match at both seeds on both tiers, 124 of 124 runs, as on 2026-12-04.

## The pinned library

kirimasim does not bundle, fetch or link the UVM library. The suite [kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests) pins it in its `third_party/uvm.lock`, fetches it with `tools/fetch_uvm.py` into `third_party/uvm/<version>/` (not committed) and checks its content. The fields of the lock file, read at the suite's commit `8d22fb4c`:

| Field | Value |
| --- | --- |
| Release | Accellera UVM 2020.3.1, for IEEE 1800.2-2020 |
| Repository | `https://github.com/accellera-official/uvm-core` |
| Tag and commit | `2020.3.1`, `78c06547a2a0a29b3dc9dcafae62b75b2ff61544` |
| Licence, as the lock file records it | Apache-2.0 |
| Files and the SHA-256 of their content | 326, `82e9ce0de0d8dfcae0fcc68a9115b5f3c79859af78443b88a4d754ffd918fb2b` |

On 2026-12-03 the maintainer approved Accellera uvm-core 2020.3.1 under Apache-2.0 for use as an external test library under the existing arrangement. Bundling it with kirimasim requires separate approval. [LICENSE.txt](https://github.com/accellera-official/uvm-core/blob/78c06547a2a0a29b3dc9dcafae62b75b2ff61544/LICENSE.txt) · [NOTICE.txt](https://github.com/accellera-official/uvm-core/blob/78c06547a2a0a29b3dc9dcafae62b75b2ff61544/NOTICE.txt)

## Running the suite against a build

The suite's stages, their short sets and the language features of each stage are in its [kirimasim stages](https://github.com/kurochan001/kirimasim-uvm-tests/blob/main/docs/kirimasim-stages.md) document. From a checkout of kirimasim-uvm-tests, with the library fetched:

```sh
python3 tools/fetch_uvm.py
python3 tools/run_kirimasim.py --kirimasim <kirimasim>/build/release/src/driver/kirimasim -j 4 \
  --json results.json $(python3 tools/kirimasim_stages.py short)
```

The runner compiles each test as `kirimasim --timescale=1ns/1ps +incdir+<uvm>/src -DUVM_NO_DPI <uvm>/src/uvm_pkg.sv <test>.sv`, compares only the lines that begin with `UT: `, and reports a run that ends with code 2 and `error: unsupported:` as unsupported. It has no option for the seed. P5.1's checkpoints must match at seeds 1 and 73 ([P5.0 proposal](p5-uvm-inventory-proposal.md#p51s-three-checkpoints)); the runs below gave the runner, as its `--kirimasim`, a two-line shell script that runs kirimasim with `--seed=1` or `--seed=73` and the runner's arguments.

These runs are local. Fetching the library in kirimasim's CI needs approval first.

## The runs of 2026-12-02

kirimasim 0.4.0 at `4133d0df` (`src/` is unchanged up to the base), Release, macOS arm64. [Record](../measurements/2026-12-02/uvm-bringup-0.4.0.json)

- **The ten static-reach probes** of the P5.0 proposal give the same exit codes, output and diagnostics as on 0.3.0 on 2026-11-29: a class or method that nothing reaches costs nothing (v1, v2, v5, v9), a constraint that is never solved costs nothing (v4), and static storage is always lowered (v6).
- **The 31 short-set tests of the seven stages,** at seeds 1 and 73, all end with code 2 at the same declaration, `src/base/uvm_policy.svh:51:19`: `variable of type 'uvm_pkg::uvm_object$[uvm_pkg::uvm_object_wrapper]' (not implemented yet)`. None reaches its run-time checks.
- **What the declaration needs.** It is an associative array of object handles indexed by a class handle (1800-2023 7.8.3). The suite's own investigation of 2026-12-02 on 0.4.0 found that an associative array is rejected in simulation also with an integral index, as a class member and at module scope (`int values[int]`), while `parse` accepts them ([kirimasim stages](https://github.com/kurochan001/kirimasim-uvm-tests/blob/main/docs/kirimasim-stages.md)). The first blocker is therefore associative arrays as a mechanism, starting with the index kinds the library declares.

## Ledger of blockers by stage

For each stage, the first diagnostic that its short set meets on `main`, with the mechanism, the clause and the matrix that covers it. A row whose blocker is fixed moves to the history below, and the stage gets its next blocker.

| Stage | Short-set tests | First blocker on `main` | Mechanism | IEEE 1800-2023 | Matrix |
| --- | ---: | --- | --- | --- | --- |
| 0 · `uvm_pkg` only | 1 | None: every short-set test matches ([2026-12-05](#rtl-tests)) | | | |
| 1 · minimal `run_test` | 5 | The same | | | |
| 2 · factory | 5 | The same | | | |
| 3 · `config_db` | 5 | The same | | | |
| 4 · sequences | 5 | The same | | | |
| 5 · TLM | 5 | The same | | | |
| 6 · register layer | 5 | The same | | | |

The stage table of kirimasim-uvm-tests lists associative arrays indexed by class handles under stage 2, where the library uses them in its own code; static storage makes them a need of stage 0. That is an override with a reason in that repository, not a change here.

### Everything each stage meets

Since one run reports every unsupported declaration it reaches ([proposal](p5-unsupported-declarations-proposal.md)), the ledger also counts the distinct places in the library that each stage's short set meets, by mechanism. A place is counted once per stage; the stages overlap.

| Stage | Places | `randomize` | `rand_mode` |
| --- | ---: | ---: | ---: |
| 0 | 5 | 5 | 0 |
| 1 | 5 | 5 | 0 |
| 2 | 5 | 5 | 0 |
| 3 | 5 | 5 | 0 |
| 4 | 6 | 6 | 0 |
| 5 | 5 | 5 | 0 |
| 6 | 8 | 6 | 2 |
| All stages | 9 | 7 | 2 |

Measured on 2026-12-02 after [`%p` and the locator methods of containers of structures](p5-struct-container-values-proposal.md) ([record](../measurements/2026-12-02/uvm-unsupported-places-after-struct-values.json)). Every place the short sets still reach is constrained randomization, which P5.3 brings: no P5.1 mechanism is left that these sets report as unsupported. What they do when they run is the next measure of P5.1.

### History

- **2026-12-04, first blocker of every stage:** `src/seq/uvm_sequencer_base.svh:1474:39`, `seq.randomize()` of the default sequence (18.5, 18.6). Fixed by P5.3, constrained randomization ([proposal](p5-randomization-proposal.md)); the short sets then matched, 124 of 124 runs ([record](../measurements/2026-12-04/p5-uvm-short-sets.json)).

- **2026-12-02, after containers of structures as arguments:** ([record](../measurements/2026-12-02/uvm-unsupported-places-after-struct-arguments.json)):

  | Stage | Places | `randomize` and `rand_mode` | Containers of structures |
  | --- | ---: | ---: | ---: |
  | 0 | 7 | 5 | 2 |
  | 1 | 7 | 5 | 2 |
  | 2 | 7 | 5 | 2 |
  | 3 | 7 | 5 | 2 |
  | 4 | 8 | 6 | 2 |
  | 5 | 7 | 5 | 2 |
  | 6 | 10 | 8 | 2 |
  | All stages | 11 | 9 | 2 |

  Measured on 2026-12-02 after [containers of structures as subroutine arguments](p5-struct-container-arguments-proposal.md) ([record](../measurements/2026-12-02/uvm-unsupported-places-after-struct-arguments.json)). The two argument places are gone; passing them shows two more places of randomization behind them in the register layer (`uvm_mem_mam.svh:717`, `uvm_reg_field.svh:706`). The containers of structures left are `find` on a queue of structures (`uvm_factory.svh:2260`) and `%p` of a queue of structures (`uvm_queue.svh:233`).

- **2026-12-02, the first blocker of stage 6 fixed:** `src/reg/uvm_reg_map.svh:68:55`, a queue of unpacked structures as a `ref` argument (`order(ref uvm_reg_bus_op q[$])`; 13.5.2), fixed by [containers of structures as subroutine arguments](p5-struct-container-arguments-proposal.md), matrix `tools/gen_struct_container_argument_matrix.py`. Every stage now first meets `randomize` (P5.3).
- **2026-12-02, after streaming:** ([record](../measurements/2026-12-02/uvm-unsupported-places-after-streaming.json)):

  | Stage | Places | `randomize` and `rand_mode` | Containers of structures |
  | --- | ---: | ---: | ---: |
  | 0 | 8 | 5 | 3 |
  | 1 | 8 | 5 | 3 |
  | 2 | 8 | 5 | 3 |
  | 3 | 8 | 5 | 3 |
  | 4 | 9 | 6 | 3 |
  | 5 | 8 | 5 | 3 |
  | 6 | 10 | 6 | 4 |
  | All stages | 11 | 7 | 4 |

  Measured on 2026-12-02 after [streaming of dynamically sized data](p5-dynamic-streaming-proposal.md) ([record](../measurements/2026-12-02/uvm-unsupported-places-after-streaming.json)). No streaming place is left; passing the stream cast of the register map shows one more place of a queue of structures as a `ref` argument (`uvm_reg_map.svh:1926`). Containers of structures are `find` on a queue of structures, `%p` of a queue of structures, and a queue of structures as a `ref` argument (two places); none of them is reached by an input argument of that type either, so the mechanism is containers of structures as arguments and as values of methods and `%p`.

- **2026-12-02, the first blocker of stages 0 to 5 fixed:** `src/base/uvm_misc.svh:740:30`, a streaming concatenation of a queue of strings into a string (`{>>{i}}`; 11.4.14), fixed by [streaming of dynamically sized data](p5-dynamic-streaming-proposal.md), matrix `tools/gen_dynamic_stream_matrix.py`.
- **2026-12-02, in the evening, before streaming:** ([record](../measurements/2026-12-02/uvm-unsupported-places-evening.json)):

  | Stage | Places | `randomize` and `rand_mode` | Streaming | Containers of structures |
  | --- | ---: | ---: | ---: | ---: |
  | 0 | 11 | 5 | 4 | 2 |
  | 1 | 11 | 5 | 4 | 2 |
  | 2 | 11 | 5 | 4 | 2 |
  | 3 | 11 | 5 | 4 | 2 |
  | 4 | 12 | 6 | 4 | 2 |
  | 5 | 11 | 5 | 4 | 2 |
  | 6 | 13 | 6 | 4 | 3 |
  | All stages | 14 | 7 | 4 | 3 |

  Measured on 2026-12-02 in the evening ([record](../measurements/2026-12-02/uvm-unsupported-places-evening.json)), after [references to class properties](p5-property-ref-arguments-proposal.md), class handles that no format specifier takes ([proposal](p5-display-handles-proposal.md)), [waits on fields of objects](p5-object-field-waits-proposal.md), `$cast` into container elements (a fix), and [ordering keys that call functions](p5-ordering-keys-proposal.md). `randomize` and `rand_mode` belong to P5.3 (constrained randomization, with the solver chosen before its work item 4). Streaming is the packing of dynamically sized operands and targets (11.4.14.4, 6.24.3): a queue of strings into a string, a dynamic array of bits into and out of an integral, and a stream cast to a queue type. Containers of structures are `find` on a queue of structures, `%p` of a queue of structures, and a queue of structures as a `ref` argument.

- **2026-12-02, after the afternoon's mechanisms:** the table of everything each stage met before the evening's ([record](../measurements/2026-12-02/uvm-unsupported-places-afternoon.json)):

  | Stage | Places | Waits on instance properties | `randomize` and `rand_mode` | References to class properties and entries | Streaming | Other |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: |
  | 0 | 29 | 11 | 4 | 5 | 3 | 6 |
  | 1 | 29 | 11 | 4 | 5 | 3 | 6 |
  | 2 | 29 | 11 | 4 | 5 | 3 | 6 |
  | 3 | 29 | 11 | 4 | 5 | 3 | 6 |
  | 4 | 30 | 11 | 5 | 5 | 3 | 6 |
  | 5 | 29 | 11 | 4 | 5 | 3 | 6 |
  | 6 | 31 | 11 | 5 | 5 | 3 | 7 |
  | All stages | 32 | 11 | 6 | 5 | 3 | 7 |

  Measured on 2026-12-02 after the afternoon's P5.1 mechanisms ([record](../measurements/2026-12-02/uvm-unsupported-places-afternoon.json)): `$cast` to enumerations and into class properties, `$typename` of classes, `foreach` over strings, the array locator methods, `%p` of class handles, equality of queues and dynamic arrays, whole copies and conditionals of structures, time literals, event assignment into class properties, and the fix of comparing a derived with a base handle. The "instance class property outside a method" places are all waits (`wait (...)`, `@...`) on fields of objects, which need the monitors of object fields that SCHEDULER_SPEC 9.5 plans for P5. "Other" is single places: sorting with method-call keys, `%p` and `find` of a container of structures, a struct-typed `ref` queue argument, `$swrite` of a class handle, and one cast of a stream to a queue.

- **2026-12-02, after associative arrays as values:** the table of everything each stage met before the afternoon's mechanisms ([record](../measurements/2026-12-02/uvm-unsupported-places-after-associative-values.json)):

  | Stage | Places | Instance properties outside a method | `$typename` | References to class properties | `randomize` and `$cast` as functions | Other |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: |
  | 0 | 58 | 10 | 8 | 6 | 8 | 26 |
  | 1 | 58 | 10 | 8 | 6 | 8 | 26 |
  | 2 | 58 | 10 | 8 | 6 | 8 | 26 |
  | 3 | 58 | 10 | 8 | 6 | 8 | 26 |
  | 4 | 59 | 10 | 8 | 7 | 8 | 26 |
  | 5 | 59 | 10 | 8 | 7 | 8 | 26 |
  | 6 | 59 | 10 | 8 | 6 | 8 | 27 |
  | All stages | 61 | 10 | 8 | 8 | 8 | 27 |

  Measured on 2026-12-02 after [associative arrays as values](p5-associative-values-proposal.md) ([record](../measurements/2026-12-02/uvm-unsupported-places-after-associative-values.json)). Of the 16 places of associative arrays one is left, the reference to an element of a class type. "Other" is 23 kinds with up to 4 places each: `foreach` over a dynamic dimension, methods of dynamic containers, containers of structures used as a whole, streaming of containers, `%p` of some types and single places.

- **2026-12-02, after the generic-class statics:** the first blocker did not change; [associative arrays as values](p5-associative-values-proposal.md), with `gen_associative_values_matrix.py`, took 15 of the 73 places. The table before ([record](../measurements/2026-12-02/uvm-unsupported-places-after-generic-statics.json)):

  | Stage | Places | Instance properties outside a method | `$typename` | Associative arrays as references, read-modify-write and whole | References to class properties | Other |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: |
  | 0 | 66 | 10 | 8 | 13 | 5 | 30 |
  | 1 | 67 | 10 | 8 | 13 | 5 | 31 |
  | 2 | 67 | 10 | 8 | 13 | 5 | 31 |
  | 3 | 67 | 10 | 8 | 13 | 5 | 31 |
  | 4 | 69 | 9 | 8 | 15 | 6 | 31 |
  | 5 | 70 | 10 | 8 | 15 | 6 | 31 |
  | 6 | 68 | 9 | 8 | 14 | 5 | 32 |
  | All stages | 73 | 10 | 8 | 16 | 7 | 32 |

  Measured on 2026-12-02 after [static properties of parameterized classes](p5-generic-class-statics-proposal.md) ([record](../measurements/2026-12-02/uvm-unsupported-places-after-generic-statics.json)). The 35 places of static properties are gone; lowering now reaches 13 places it did not reach before. "Other" is 25 kinds with up to 4 places each: `$cast` and `randomize` as functions, `foreach` over a dynamic dimension, methods of dynamic containers, containers of structures used as a whole, streaming of containers, `%p` of some types and single places.

- **2026-12-02, after the containers of structures: first blocker of stages 0 to 5:** `src/base/uvm_callback.svh:593:9`, a static property of a parameterized class. Fixed by the [proposal of static properties of parameterized classes](p5-generic-class-statics-proposal.md) with `gen_generic_class_statics_matrix.py`. The table of everything each stage met before ([record](../measurements/2026-12-02/uvm-unsupported-places-after-struct-containers.json)):

  | Stage | Places | Static properties of parameterized classes | Instance properties outside a method | `$typename` | Associative arrays as references, read-modify-write and whole | Other |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: |
  | 0 | 91 | 35 | 10 | 8 | 12 | 26 |
  | 1 | 92 | 35 | 10 | 8 | 12 | 27 |
  | 2 | 92 | 35 | 10 | 8 | 12 | 27 |
  | 3 | 92 | 35 | 10 | 8 | 12 | 27 |
  | 4 | 93 | 35 | 9 | 8 | 14 | 27 |
  | 5 | 94 | 35 | 10 | 8 | 14 | 27 |
  | 6 | 92 | 35 | 9 | 8 | 12 | 28 |
  | All stages | 95 | 35 | 10 | 8 | 14 | 28 |

  Measured on 2026-12-02 after the rest of that day's P5.1 work (semaphores and mailboxes, events as class properties, [containers of unpacked structures and virtual methods that return aggregates](p5-struct-containers-proposal.md)) and the fix of the virtual tables ([record](../measurements/2026-12-02/uvm-unsupported-places-after-struct-containers.json)). Every short-set test now gets past class discovery and through lowering, and ends with code 2 and its list of places; none stops at a first blocker. The stages share almost all places, as the package's own static storage and classes come first. "Other" is 28 kinds with up to 4 places each: `$cast` and `randomize` as functions, `foreach` over a dynamic dimension, methods of dynamic containers, references to class properties, containers of structures used as a whole, `%p` of some types and single places.

- **2026-12-02, after the semaphores, mailboxes and event properties: first blocker of every stage:** `src/base/uvm_comparer.svh:116:16`, an unpacked structure as the element of nested associative arrays. Fixed by the [proposal of containers of unpacked structures and virtual methods that return aggregates](p5-struct-containers-proposal.md) with `gen_struct_container_matrix.py` and `gen_virtual_aggregate_return_matrix.py`; the run then met a trap while the tables of virtual methods were filled, fixed in `Lowerer::lowerClasses`. The table of everything each stage met before the semaphores, mailboxes and event properties ([record](../measurements/2026-12-02/uvm-unsupported-places-after-p51.json)):

  | Stage | Places | `std::semaphore` | `std::mailbox` | Event properties of classes | Unpacked structures |
  | --- | ---: | ---: | ---: | ---: | ---: |
  | 0 | 15 | 5 | 1 | 4 | 5 |
  | 1 | 15 | 5 | 1 | 4 | 5 |
  | 2 | 15 | 5 | 1 | 4 | 5 |
  | 3 | 16 | 5 | 1 | 5 | 5 |
  | 4 | 33 | 5 | 18 | 5 | 5 |
  | 5 | 34 | 5 | 18 | 6 | 5 |
  | 6 | 55 | 24 | 18 | 6 | 7 |
  | All stages | 56 | 24 | 18 | 7 | 7 |

  Measured on 2026-12-02 after the P5.1 work of that day (associative arrays with every key kind, class-handle keys and elements, containers held by objects, entries that hold containers; unpacked structures as class properties and as arguments of virtual methods; the `process` class) ([record](../measurements/2026-12-02/uvm-unsupported-places-after-p51.json)). Associative arrays and `std::process` no longer appear; the unpacked structures are elements of containers (queues and associative arrays) and the return value of a virtual function of a parameterized class (`uvm_queue#(T)::get`). By the number of places, P5.1 next needs the built-in semaphores and mailboxes (15.3, 15.4), events as class properties (15.5) and containers of unpacked structures.

- **2026-12-02, first blocker of every stage:** `src/base/uvm_policy.svh:51:19`, an associative array indexed by a class handle. Fixed by the three [associative-array proposals](p5-associative-arrays-proposal.md) ([class handles](p5-associative-class-handles-proposal.md), [entry references](p5-associative-entry-references-proposal.md)) with the matrices `gen_associative_methods_matrix.py`, `gen_associative_class_matrix.py` and `gen_associative_entry_matrix.py`. The table of everything each stage met before that work ([record](../measurements/2026-12-02/uvm-unsupported-places.json)):

  | Stage | Places | Associative arrays | `std::process` | `std::semaphore` | `std::mailbox` | Event properties of classes | Other |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
  | 0 | 43 | 34 | 8 | 0 | 0 | 0 | 1 |
  | 1 | 88 | 41 | 41 | 1 | 0 | 4 | 1 |
  | 2 | 54 | 34 | 19 | 0 | 0 | 0 | 1 |
  | 3 | 88 | 41 | 41 | 1 | 0 | 4 | 1 |
  | 4 | 134 | 45 | 79 | 4 | 1 | 4 | 1 |
  | 5 | 98 | 45 | 41 | 1 | 6 | 4 | 1 |
  | 6 | 108 | 62 | 32 | 5 | 1 | 5 | 3 |
  | All stages | 176 | 62 | 92 | 8 | 6 | 5 | 3 |

  "Other" is an unpacked structure type with `string` members (`uvm_printer.svh:339`, `uvm_reg_model.svh:373`) and an element type of an associative array (`uvm_reg_map.svh:130`). The mechanisms for P5.1 are therefore, by the number of places: the `process` class (9.7), associative arrays (7.8, 7.9), the built-in semaphores and mailboxes (15.3, 15.4), events as class properties (15.5), and the two unpacked structure types.

## What comes next

No stage meets a blocker: the 31 short-set tests and 12 of the 14 RTL tests match at both seeds on both tiers, and the other two RTL tests print what the pinned library computes ([2026-12-05](#rtl-tests)). The tests of kirimasim-uvm-tests beyond the short sets and the RTL tests are not run here as a whole, and the [P5 exit](p5-exit.md#left-for-later) leaves that run for later. The UVM workloads of PERFORMANCE 2 come with the P5 exit.
