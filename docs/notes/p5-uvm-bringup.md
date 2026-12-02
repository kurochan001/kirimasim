# P5.0: bring-up of the UVM library

[日本語](p5-uvm-bringup.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `0444094d`. This is the note of item 1 and the ledger of item 2 of the [P5.0 proposal](p5-uvm-inventory-proposal.md) (approved on 2026-11-29), carried out by work items 2 to 4 of the [P5 plan](p5-plan.md#p5-0). It records the pinned library, how the UVM suite is run against a build of kirimasim, and the first blocker of each bring-up stage on `main`. It changes nothing under `docs/spec/` and no code.

## The pinned library

kirimasim does not bundle, fetch or link the UVM library. The suite [kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests) pins it in its `third_party/uvm.lock`, fetches it with `tools/fetch_uvm.py` into `third_party/uvm/<version>/` (not committed) and checks its content. The fields of the lock file, read at the suite's commit `8d22fb4c`:

| Field | Value |
| --- | --- |
| Release | Accellera UVM 2020.3.1, for IEEE 1800.2-2020 |
| Repository | `https://github.com/accellera-official/uvm-core` |
| Tag and commit | `2020.3.1`, `78c06547a2a0a29b3dc9dcafae62b75b2ff61544` |
| Licence, as the lock file records it | Apache-2.0 |
| Files and the SHA-256 of their content | 326, `82e9ce0de0d8dfcae0fcc68a9115b5f3c79859af78443b88a4d754ffd918fb2b` |

**Licence review:** to be confirmed by the maintainer, from `LICENSE.txt` and `NOTICE.txt` of the library at the pinned commit. Until then the licence above is only what the lock file records. Since kirimasim neither bundles nor links the library, `THIRD_PARTY_NOTICES.md` does not change; committing the library would change that and needs approval first.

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
| 0 · `uvm_pkg` only | 1 | `src/base/uvm_comparer.svh:116:16`, unsupported type: an unpacked structure as the element of nested associative arrays (`state_info_t m_recur_states[uvm_object][uvm_object][...]`) | Containers of unpacked structures | 7.2, 7.8, 7.10 | None yet; written with the fix |
| 1 · minimal `run_test` | 5 | The same | The same | The same | The same |
| 2 · factory | 5 | The same | The same | The same | The same |
| 3 · `config_db` | 5 | The same | The same | The same | The same |
| 4 · sequences | 5 | The same | The same | The same | The same |
| 5 · TLM | 5 | The same | The same | The same | The same |
| 6 · register layer | 5 | The same | The same | The same | The same |

The stage table of kirimasim-uvm-tests lists associative arrays indexed by class handles under stage 2, where the library uses them in its own code; static storage makes them a need of stage 0. That is an override with a reason in that repository, not a change here.

### Everything each stage meets

Since one run reports every unsupported declaration it reaches ([proposal](p5-unsupported-declarations-proposal.md)), the ledger also counts the distinct places in the library that each stage's short set meets, by mechanism. A place is counted once per stage; the stages overlap.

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

### History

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

The first blocker is now a container of unpacked structures. By the number of places the next mechanisms are the semaphores and mailboxes, events as class properties and containers of unpacked structures; each is a proposal of its own, in the order of the [P5 plan](p5-plan.md#work-order).
