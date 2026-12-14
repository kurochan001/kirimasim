# P12 M5: FSM coverage — proposal

[日本語](p12-m5-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-14. Base `280775f7`. Status: **approved on 2026-12-14**, with the recommended answer to each question. This is item A4 of the [handoff of 2026-12-14](claude-code-handoff-2026-12-14.md), which asks M5 to follow M4 in the same two steps. It covers milestone M5 of the [P12 plan](p12-code-coverage-plan.md), whose approval item 7 asks for a separate proposal on the rule that recognizes FSMs. Its form follows the [approved M4 proposal](p12-m4-proposal.md). This note leaves `docs/spec/`, the code and the tests unchanged. The wording proposed below would go into `docs/spec/` with the specification commit of M5, before its code. At the base, M4's rule is approved and none of its code is in `main`.

**What ran.** The survey used three tools:

- kirimasim 0.6.1, built at the base with the release preset. `--version` reports commit `280775f7f110` and AppleClang 21.0.0. The SHA-256 of the binary begins `96d6170b`.
- slang 12.2.0+1340a98f4, the pinned commit, for the elaborated trees.
- Python scripts in a scratch directory. They are not committed. Their method is described here.

The host was an Apple M5 Max with 18 CPUs and macOS 27.2.1. Other work held its load average between 19 and 100, so **no timing was taken**. Every number below is a count from a run or from the trees.

## Summary

- **Rule.** The recommendation is rule R.
  - A **candidate** is a variable written in an edge-controlled process that has an enumerated type or is selected by a `case` statement.
  - A candidate is **recognized** when it meets four conditions:
    - it is written whole, only in edge-controlled processes;
    - its next value is always a constant, itself, or one next-state variable whose own values are constants or hold;
    - a constant is written under a condition that reads the register;
    - at least two distinct constants are written.
  - **Every candidate not recognized gets an unmeasured row**, with the first condition it fails as the reason.
  - **States** are the constants written, the constant `case` items on the register, and the members of its enumerated type.
  - **Transitions** are the arcs that the next-state logic names. Each arc goes from the states of the enclosing `case` item to the constant written.
- **Counting.** The register is sampled where M3 samples toggles: at the end of each completed time slot.
  - The first sample, and every sample that differs from the one before, counts as an entry into its state, into `unknown` (x or z), or into `other` (a value that is not a state).
  - A change between two states counts its arc, or `arc@other` when the code names no such arc.
  - Self-transitions are not points.
- **Survey.**
  - **Ibex** (34 instances, 69 registers in the design): 7 candidates, 5 recognized with 28 states and 58 arcs, and 2 not recognized.
  - **CVA6 synthesis view** (333 instances, 402 registers): 20 candidates, 14 recognized with 76 states and 182 arcs, and 6 not recognized.
  - Of the other rules surveyed, the enumerated-type rule finds nothing in the Ibex view, which has no enumerations, and takes 4 data registers in CVA6. Any register with constant next values would take 1-bit flags: 1 in Ibex, 4 in CVA6 and 3 in the CVA6 adapter.
- **Same counts on every tier.** 16 runs of 8,192 cycles covered both designs, both state modes, and four routes: VM with islands off, VM with islands on, native, and `--tier-check`.
  - The waveforms of the FSM scopes, which record the values at the end of each time slot, were byte-identical across the four routes. So were the FSM counts derived from them.
  - Line and branch counts were equal on the three routes with islands and differed on the VM without them, as M2 found.
  - CVA6 toggle counts also differed without islands, in 12 rows. These rows are not FSM registers; see section 6.
- **Cost.**
  - The 8,192-cycle runs have 16,386 time slots. FSM sampling reads 5 registers in each slot on Ibex and 14 on CVA6, against 17,292 and 204,627 toggle bits.
  - The FSM rows counted 4,540 and 7,205 entries, first samples included. That is 0.044% and 0.035% of the line and branch hits.
  - The file gains 99 and 289 measured rows.
- **kirimasim-unr.**
  - U4c gets separate state and transition points, whose names carry the encodings, and a counting rule its monitors can reproduce.
  - Its example L0 keeps its state in two 1-bit registers with no `case` and no enumeration. No rule surveyed recognizes it.

## 1. The rule: what the standard fixes and the choices

### What IEEE 1800-2023 says

The following are paraphrases. Nothing here quotes the standard. The session that wrote this note did not have the licensed text. Each item says where it comes from.

- **Clause 40, as the M4 proposal recorded it from the licensed text** ([section 1](p12-m4-proposal.md#what-ieee-1800-2023-says)):
  - FSM coverage is one of the four kinds that the API supports at least (40.2.1), and 40.2.2 defines only those four.
  - 40.4 recognizes FSMs through comments in the source. P12 decision 10 reads no coverage pragmas from comments.
- **The standard's VPI header, as the pinned slang ships it** (`external/ieee1800/sv_vpi_user.h`, checked here):
  - The coverage type properties are assertion, FSM state, statement and toggle coverage: `vpiAssertCoverage`, `vpiFsmStateCoverage`, `vpiStatementCoverage` and `vpiToggleCoverage`.
  - The FSM properties are an FSM's states, `vpiFsmStates`, and its state expression, `vpiFsmStateExpression`.
  - `vpiFsm` and `vpiFsmHandle` are object types.
  - No name in the header refers to a transition, although 40.2.1 lists FSM transitions beside FSM states among the kinds the API supports at least (checked below). How transitions are counted is kirimasim's own definition, like branches and expressions.
  - These names belong to M6, access during a run. M5 does not use them.
- **Checked against the licensed text on 2026-12-14** (paraphrased; after the survey, by the session that reviewed it):
  - 40.2.1 lists, among the kinds of coverage the API supports at least, FSM coverage with two parts: FSM states and FSM transitions.
  - 40.2.2 defines FSM coverage as the number of states of an FSM that the simulation reached. It requires no automatic FSM extraction, and points to a standard way to force extraction.
  - 40.4 expects tools to recognize common FSM coding idioms automatically but prescribes no such mechanism. It prescribes comments that identify an FSM: the vector that holds the current state (a part-select or a concatenation of signals is allowed), an enumeration naming the states, and optionally the signal that holds the next state. When such comments are present, they take precedence over the tool's own extraction.
  - Clause 40 says nothing about x or z in a state.
- **Other clauses used below.** kirimasim's specifications already cite three of them as checked: edge events (9.4.2), the `case` statement (12.5) and enumerations (6.19). The other two were checked on 2026-12-14 in the licensed text's table of contents: `always_ff` (9.2.2.4) and constant expressions (11.2.1).
  - Edge events and `always_ff` define an edge-controlled process.
  - The `case` statement matches the first item and falls to `default`.
  - An enumeration without a base type takes `int`.
  - A constant expression is one that elaboration can evaluate.
- **Sampling.** [SCHEDULER_SPEC](../spec/SCHEDULER_SPEC.md#sampling-for-toggle-and-fsm-coverage-p12-m3-m5) "Sampling for toggle coverage" fixes one sample at the end of each completed time slot, after Postponed. [VALUE_SEMANTICS](../spec/VALUE_SEMANTICS.md#toggle-coverage-p12-m3) "Toggle coverage" adds three rules:
  - the first sample sets the baseline;
  - an unknown sample is kept;
  - values are taken after state conversion in the selected mode.

  M5 reuses that sampling point and adds the classification of a sample.

### The choices

| Question | Options | Recommended |
| --- | --- | --- |
| What a state register is | **E**: a register of an enumerated type. **C**: a register selected by a `case` whose next values are constants. **K**: any register whose next values are constants chosen by its own value. **O**: one-hot patterns, `case (1'b1)` with bits of the register as items. **R**: candidates (E or selected by a `case`) that meet the conditions of K | R |
| A register outside the rule | Left out, or listed as unmeasured with a reason | Listed: one unmeasured row for each candidate not recognized, with the first condition it fails |
| States | The members of the enumerated type, the constants written, the constant `case` items, or every value of the type | The union of the first three |
| Transitions | **T2**: the arcs that the next-state logic names, with `arc@other` for the rest. **T1**: every ordered pair of distinct states | T2 |
| When counted | At the end of each completed time slot, as toggles are. Or at each committed write | End of time slot |
| The first sample | A baseline only, as for toggles. Or an entry into its state | An entry, with no arc |
| x, z and values that are not states | Their own rows, or ignored | `state@unknown` for a four-state type and `state@other` when the type holds other values. No arc passes through them |
| Self-transitions | Counted from writes, or not points | Not points |

**Grounds.**

1. **Rule R.**
   - On both designs R takes exactly the registers that rule C takes (section 2). It wrongly takes none, and misses only an array of state registers, which it reports.
   - E alone finds nothing in the Ibex view and takes data registers of enumerated types in CVA6.
   - K alone takes 1-bit flags that are set and cleared.
   - O found no one-hot FSM in either design.
   - R's candidates come from the type and the `case` statements, which are in slang's semantic model (P12 decision 3).
   - The candidates keep the list of registers "not recognized" short and meaningful: 2 in Ibex and 6 in CVA6, against 69 and 402 registers in all.
   - R also covers an enumerated register written by `if` chains, which C would refuse. Neither design has one.
2. **T2.**
   - The arcs are those that the code can take. Ibex has 58 of them against 166 ordered pairs, and CVA6 182 against 424.
   - In every run of section 3, every change between two states was a named arc: `arc@other` stayed 0.
   - T1 lists pairs that the code never makes. Without `force` or VPI they stay 0, and a reader must exclude them, or kirimasim-unr must prove them unreachable.
   - The cost of T2 is a rule in `front` that reads the `case` items around each write (section "The rule proposed", item 5).
3. **End of time slot.**
   - It is M3's sampling point. It needs no probe in generated code, and the kernel samples committed values once (CODEGEN_SPEC "Toggle observation").
   - A register written only in edge-controlled processes changes at most once per edge, from the values its process reads at that edge. Its samples depend on the order of evaluation only when those values do, as `data_ft_n` does in section 6. Section 3 found no such case among the recognized registers.
   - Counting at each write would need a probe at every write site in every tier. It would see a write that keeps the value, which is a self-transition, but also writes that a later write in the same slot replaces.
4. **The first sample counts.**
   - A register often sits in its reset state from the first sample and never leaves it.
   - As a baseline only, that state would show no entry although the register was in it. That happened over the whole CoreMark run to `ls_fsm_cs` in Ibex and to 9 of CVA6's 14 registers.
   - The first sample counts no arc, since there is no state before it.
5. **`unknown` and `other`.**
   - An x or z in the register, or a value that the code never names, is something a reader wants to see.
   - Neither is a state, so no arc passes through them. A→x→B counts `state@unknown` and the row of B, and no arc.

## 2. Survey: state registers in Ibex and CVA6

**Inputs.**

- The views are those of the [M2 measurements](../measurements/2026-12-13/p12-m2/summary.md) and of M4:
  - 37 Ibex files with the Ibex adapter;
  - the 165-file synthesis view of CVA6 with its adapter.
- Each file's SHA-256, the adapters' and the firmware image's match the [input inventory](../measurements/2026-11-27/p4-coremark-profile.json).
- The Ibex view has no enumerated types. Its state registers are `reg` vectors with `localparam` states. The README beside the files says they were converted from the SystemVerilog core to Verilog. That README was not checked against the upstream commit.

**Method.**

- slang (pinned) wrote the elaborated tree as JSON with source positions and detailed types, from the same files and arguments as M2.
- A script walked the instance tree and resolved the shared bodies. It found 34 instances in Ibex and 333 in CVA6, the same as `kirimasim inspect --depth=all`.
- For each procedural block, continuous assignment and `case` statement, it recorded each write. A write records:
  - its target, whole or part;
  - its value: a constant, through parameters and enumeration members, a variable, or another expression, with `?:` arms taken apart;
  - the conditions, `case` expressions and items around it;
  - whether the process has an edge event.
- A **register** is a variable written only in processes with an edge event.
- **The reference, read by hand:** an explicit state machine is a register whose states the designer named, by an enumerated type or by parameters, and whose next value the code chooses among those names from its current value.
  - Ibex has 5.
  - CVA6 has 12 declarations with 15 instances. One of them is an array of 8 state registers.
  - 1-bit flags written with literals, data registers of enumerated types and counters are not in the reference.

**What each rule takes, design without its adapter, per instance.** Declarations are in parentheses where they differ.

| Rule | Ibex: taken / right / wrong / missed | CVA6: taken / right / wrong / missed |
| --- | --- | --- |
| E: enumerated type | 0 / 0 / 0 / 5 | 18 (15) / 14 / 4 / 1 |
| C: `case` on the register, constant next values | 5 / 5 / 0 / 0 | 14 (11) / 14 / 0 / 1 |
| K: constant next values chosen by the register's own value | 6 / 5 / 1 / 0 | 18 (15) / 14 / 4 / 1 |
| K with two bits or more | 4 / 4 / 0 / 1 | 13 (10) / 13 / 0 / 2 |
| O: one-hot patterns | 0 / 0 / 0 / 5 | 2 / 0 / 2 / 15 |
| **R: recommended** | **5 / 5 / 0 / 0** | **14 (11) / 14 / 0 / 1** |

- **E's wrong takes** in CVA6 are data registers of enumerated types: `priv_lvl_q`, `icache_ex_valid_q`, `operator_q` and `amo_op_q`.
- **K's wrong takes** are 1-bit flags: `nmi_mode_q` in Ibex, and `fence_active_q`, `cmoh_flush_req_valid_q`, `reset_address_q` and `unaligned_q` in CVA6. In the adapters K also takes three flags of the CVA6 adapter. Neither adapter has a candidate.
- **K with two bits or more** misses the 1-bit FSMs `id_fsm_q` in Ibex and `miss_req_fsm_q` in CVA6.
- **O.**
  - Its two takes are a scoreboard and a commit queue, written by element.
  - No `case` with a constant expression has bits of a register as items: Ibex has 7 such `case` statements and CVA6 15, and none does.
  - So neither design has a one-hot FSM of that style.
- **The one miss of C and R** is `wbuf_dir_state_q` in `hpdcache_wbuf.sv`. It is a packed array of 8 enumerated entries, each a state machine, selected element by element in a `case` inside a loop. R reports it with the reason `array`.
- No state register is a field of a structure: no `case` selects a member of a register.

**The registers R recognizes.** "Own writes" are arcs from constants written to the register itself in its edge-controlled process, beside a next-state variable: the reset.

| Design | Module | Register | Width | States named by | States | Arcs (own writes) | Ordered pairs |
| --- | --- | --- | ---: | --- | ---: | ---: | ---: |
| Ibex | `ibex_controller` | `ctrl_fsm_cs` | 4 | parameters | 10 | 18 (+9) | 90 |
| Ibex | `ibex_id_stage` | `id_fsm_q` | 1 | parameters | 2 | 2 | 2 |
| Ibex | `ibex_load_store_unit` | `ls_fsm_cs` | 3 | parameters | 5 | 9 (+1) | 20 |
| Ibex | `ibex_multdiv_fast` | `mult_state_q` | 2 | parameters | 4 | 5 (+1) | 12 |
| Ibex | `ibex_multdiv_fast` | `md_state_q` | 3 | parameters | 7 | 8 (+5) | 42 |
| CVA6 | `serdiv` | `state_q` | 2 | enum, `logic` | 3 | 4 | 6 |
| CVA6 | `store_unit` | `state_q` | 2 | enum, `logic` | 4 | 8 | 12 |
| CVA6 | `load_unit` | `state_q` | 4 | enum, `logic` | 9 | 37 (+2) | 72 |
| CVA6 | `cva6_icache` | `state_q` | 3 | enum, `logic` | 6 | 10 (+4) | 30 |
| CVA6 | `cva6_hpdcache_if_adapter` | `flush_fsm_q` | 32 | enum, `int` | 2 | 2 | 2 |
| CVA6 | `hwpf_stride`, each of 4 instances | `state_q` | 32 | enum, `int` | 6 | 12 (+2) | 30 |
| CVA6 | `hpdcache_rtab` | `pop_try_state_q` | 32 | enum, `int` | 3 | 5 | 6 |
| CVA6 | `hpdcache_miss_handler` | `miss_req_fsm_q` | 1 | enum, `logic` | 2 | 2 | 2 |
| CVA6 | `hpdcache_miss_handler` | `refill_fsm_q` | 32 | enum, `int` | 4 | 6 | 12 |
| CVA6 | `hpdcache_uncached` | `uc_fsm_q` | 32 | enum, `int` | 9 | 15 (+6) | 72 |
| CVA6 | `hpdcache_cmo` | `cmoh_fsm_q` | 32 | enum, `int` | 10 | 22 (+3) | 90 |
| **Ibex** | | **5 registers** | | | **28** | **42 (+16) = 58** | **166** |
| **CVA6** | | **14 registers** | | | **76** | **159 (+23) = 182** | **424** |

Other observations:

- In every recognized register, the constants written are all its states. In CVA6 they are exactly the members of the enumerated type, so no member is a state the code never writes.
- The constant `case` items name fewer states than are written in `load_unit` (5 of 9) and `store_unit` (3 of 4), whose `default` items cover the rest. States from the items alone would miss them.
- No recognized register writes a constant with x or z bits.
- Six CVA6 enumerations, nine registers by instance, have no explicit base type. They take `int`, so they are two-state, 32 bits wide, and have no `unknown` row.

**Candidates R does not recognize.**

| Design | Module | Register | Width | Reason | What it is |
| --- | --- | --- | ---: | --- | --- |
| Ibex | `ibex_load_store_unit` | `data_type_q` | 2 | `computed` | Data, selected by a `case` |
| Ibex | `ibex_load_store_unit` | `rdata_offset_q` | 2 | `computed` | Data, selected by a `case` |
| CVA6 | `hpdcache_wbuf` | `wbuf_dir_state_q` | 8 × 2 | `array` | 8 state registers in one array |
| CVA6 | `csr_regfile` | `priv_lvl_q` | 2 | `computed` | Privilege level, enumerated |
| CVA6 | `hpdcache_memctrl` | `init_q` | 1 | `computed` | A flag selected by a `case`, next value a comparison |
| CVA6 | `multiplier` | `operator_q` | 8 | `computed` | Operation, enumerated |
| CVA6 | `frontend` | `icache_ex_valid_q` | 2 | `no-self` | Exception kind, enumerated |
| CVA6 | `store_unit` | `amo_op_q` | 4 | `no-self` | Atomic operation, enumerated |

**Other designs of the series.** kirimasim-unr's example L0 ([`docs/example/fsm.sv` at `b9e2bd5`](https://github.com/kurochan001/kirimasim-unr/blob/b9e2bd50cb14a461f11a51e9c236b7267b9b354c/docs/example/fsm.sv)) is not a candidate under any rule above:

- its state `{hi, lo}` is two 1-bit registers;
- their next values are expressions, not constants;
- no `case` selects them.

Its example L1 carries comment attributes of another simulator, which P12 decision 10 does not read. Its state register is enumerated, so R would read it like CVA6's; that was not run.

## 3. The same counts on every tier

**How.** M5 adds no probe to any tier. The FSM registers are bindings that the kernel samples at the end of each completed time slot, like M3's toggle bindings:

- the kernel reads committed values, once, also during tier checking;
- generation and fusion preserve the value or fall back before effects;
- the counts are in the Context.

For a given schedule the counts cannot depend on the tier, since no tier counts anything. Whether they depend on the island setting depends on the design: a stored value at the end of a slot can still depend on the order of evaluation if the design lets it (section 6).

**What ran.**

- The runs used the saved SIR with `line,branch,toggle` and seed 1, over 8,192 cycles.
- They covered both designs in both state modes, each by four routes: VM with islands off, VM with islands on, `--tier=native` and `--tier-check`. That makes 16 runs.
- Each run dumped a VCD of the instances that hold the recognized registers. The waveform writer writes, at the end of each time slot, the values that differ from those last written (WAVEFORM 4). So the VCD gives the same sequence of end-of-slot values that the M3 sampler sees. The counts below were derived from it by the rule proposed.
- Then native runs of the whole CoreMark iteration in both modes: Ibex to firmware exit at cycle 433,198, and CVA6 to firmware exit at cycle 1,051,805. In all four runs the CRCs were `e9f5 e714 1fd7 8e3a e714` and the firmware exit was 0.

| Design | Mode | VCD after the header | Derived FSM counts | Line and branch | Toggles |
| --- | --- | --- | --- | --- | --- |
| Ibex | 2 | identical on 4 routes | identical | equal on the three routes with islands, different on the VM without them | identical on 4 routes |
| Ibex | 4 | identical on 4 routes | identical | as above | identical on 4 routes |
| CVA6 | 2 | identical on 4 routes | identical | as above | equal with islands, 12 rows differ without them |
| CVA6 | 4 | identical on 4 routes | identical | as above | equal with islands, 12 rows differ without them |

- Generated code ran in every native and check run:

  | Design | Generated calls, two-state | Generated calls, four-state |
  | --- | ---: | ---: |
  | Ibex | 2,861,543 | 2,876,997 |
  | CVA6 | 5,483,272 | 5,499,032 |

  Neither design uses fusion (M2).
- The derived counts were also the same in both state modes. In four-state mode too, the VCDs show every recognized register at its reset value at time 0, and no sample was x or z. Why the reset branch runs in the first time slot was not traced.

| | Ibex 8,192 cycles | Ibex CoreMark | CVA6 8,192 cycles | CVA6 CoreMark |
| --- | ---: | ---: | ---: | ---: |
| States entered / states | 18 / 28 | 18 / 28 | 29 / 76 | 30 / 76 |
| Arcs taken / arcs | 17 / 58 | 17 / 58 | 26 / 182 | 31 / 182 |
| Entries counted | 4,540 | 269,453 | 7,205 | 1,027,143 |
| `arc@other`, `state@unknown`, `state@other` | 0 | 0 | 0 | 0 |

**Several changes in one time slot.** Only the value at the end of the slot counts. If a register goes A→B→C within one slot, that counts as C entered and A→C taken, or `arc@other` when the code names no such arc. A register written only in edge-controlled processes changes once per edge, so this needs two edges in one slot or a write from outside the code, such as `force` or VPI. It could not occur in these runs: both adapters toggle the clock every 50 time units, and no `force` statement or VPI call is in the sources.

**x and z.** A sample with any bit x or z is `unknown`. No arc passes through it.

- In two-state mode the stored value has no x or z after state conversion, so `state@unknown` stays 0.
- The row exists by the type, as M4's `unknown` arm does, so the rows are the same in both modes.

**Can the M2 comparison check it?**

- The method applies unchanged: byte-identical files at each island setting, and the comparison of schedules.
- Of its 98 conditions, only the four CoreMark ones were surveyed here. Whether the fixed 25 hold recognized registers is **not confirmed**: their sources would need the same script.
- The matrix of section "Tests" carries correctness: x and z, several changes in one slot, and fused neighbours.

## 4. Cost before the kind is promised

These are counts from the runs above. Time was not measured.

| | Ibex 8,192 cycles | Ibex CoreMark | CVA6 8,192 cycles | CVA6 CoreMark |
| --- | ---: | ---: | ---: | ---: |
| Completed time slots | 16,386 | 866,398 | 16,386 | 2,103,612 |
| FSM registers read per slot | 5 | 5 | 14 | 14 |
| Toggle bits read per slot (M3) | 17,292 | 17,292 | 204,627 | 204,627 |
| Entries counted (first samples and changes) | 4,540 | 269,453 | 7,205 | 1,027,143 |
| Line and branch hits, two-state native | 10,352,627 | 555,892,751 | 20,526,394 | 2,757,534,427 |
| Entries per line and branch hit | 0.044% | 0.048% | 0.035% | 0.037% |

- The slot counts:
  - For 8,192 cycles they come from `--stats=json` (`sched.time_slots`).
  - For CoreMark they come from `--stats=json` of native runs of the saved SIR without coverage.
  - The line and branch hits are those of the two-state native runs of section 3.
- **Work per slot.** With toggles off, FSM sampling reads 5 or 14 stored values and compares them with the previous sample. The work on a change is one lookup of a state and one of an arc, both in sorted tables. Changes are rare: 0.035% to 0.048% of the line and branch hits.
- **Rows.**

  | | Ibex | CVA6 |
  | --- | ---: | ---: |
  | Measured rows (T2) | 99 | 289 |
  | Measured rows (T1) | 202 | 517 |
  | Unmeasured rows | 2 | 6 |
  | Rows at the base with `line,branch,toggle` | 37,753 + 764 | 423,486 + 10,827 |

  - Ibex's T2 rows are 28 states, 3 `other`, 5 `unknown`, 58 arcs and 5 `arc@other`.
  - CVA6's are 76 states, 12 `other`, 5 `unknown`, 182 arcs and 14 `arc@other`.
  - T1's rows are the states, `other`, `unknown` and every ordered pair.
- **What counts cannot show.** The binding keeps the register observable at the end of each slot. M3 already requires that of toggles, which every run above selected. Whether a register held only inside a fused region would make the region fall back is not tested here, since neither design fuses. So the kind is promised only after the measurement in "Measurement".

## 5. kirimasim-unr's requests

Read at kirimasim-unr `b9e2bd5`: its specification section 7, the acceptance tests C03, C07 and C13, its development priorities and its handoff of 2026-12-14. The two later commits on its `main`, through `1eed7d5`, change U3a, U4a and the mapping of verdicts, not U4c or the FSM row.

- **What U4c asks.**
  - States and transitions are judged separately (C03).
  - A transition is reached with its previous and next state, under reset and enable.
  - Encodings and self-transitions must be matched.
  - Its generated monitors must reproduce kirimasim's count at every point over several runs, random stimulus included (C07).
  - A witness must reproduce the first hit at kirimasim's time of observation (C13).
- **What this proposal gives.**
  - Separate rows: `state@<value>` for states and `arc@<from>-<to>` for transitions. The decimal values are the encodings a monitor compares with.
  - The time of observation is the end of the time slot, the same as for toggles (U4a).
  - Self-transitions are not points. A monitor of a self-transition has nothing to match.
  - Arcs from the register's own constant writes, the reset, are ordinary arcs from every other state.
  - The rule of counting is in VALUE_SEMANTICS (proposed text below), complete enough for C07: first sample, entries only on change, no arc through `unknown` or `other`.
- **The example L0.**
  - Its state `{hi, lo}` has no row under any rule surveyed. C03 cannot run on it as written.
  - kirimasim-unr would need a variant with one 2-bit register selected by a `case`, or an enumerated one.
  - In that variant the code names 00→01, 01→10, 10→00 and 11→00:
    - Under T2, the pair 10→01 has no row. The states 10 and 01 have their own rows. The arc 11→00, never taken, is a point that kirimasim-unr can prove unreachable.
    - Under T1, 10→01 is a row with count 0, as C03 is worded.
  - This is question 2.
- **K1** (a source table): unchanged since M4. The approved answer is a proposal of its own before M4's code. It is not written at the base.
- **K4** for FSMs:
  - names `state@<v>`, `state@other`, `state@unknown`, `arc@<v>-<w>` and `arc@other`;
  - the version `code-4`;
  - the counting rule;
  - the reasons `array`, `mixed`, `partial`, `computed`, `no-self`, `one-value` and `no-storage`.
- **Readers.**
  - kirimasim-unr accepts only `code-1` and `code-2` and rejects unknown fields (M4, section 5). It needs `code-4` and the arm patterns before it reads an M5 file.
  - kirimasim-regress has no reader yet.

## 6. The handoff note at the base

There are 10 commits since M4's base `84430350`, among them the M4 proposal and its approval. The A4 state holds, with these points:

- **M4 is approved and not implemented.** K1 has no proposal yet.
- **No record of M3's toggle cost** is in `docs/measurements` at the base, as M4 noted.
- **New: toggle counts depend on the island setting in CVA6.**
  - Over 8,192 cycles, in both state modes, 12 toggle rows (14 counts) differ between islands off and on. Native and tier check, which ran with islands, agree with the VM with islands.
  - All 12 rows are bits of `data_ft_n` in one `cva6_fifo_v3` instance under the instruction queue.
  - Its `always_comb` writes `data_ft_n` only when the FIFO pops. Its default write sits under a parameter that is false here. So the variable keeps the value of the block's last evaluation.
  - A VCD of that instance differs first at time 22,050 µs, in that variable.
  - The attribution is: the two schedules evaluate the block a different number of times during settlement, as M2 found for branches. This was read from the source and not checked with an independent control (**not confirmed**).
  - TEST_SUITE "P12 M2 tier comparisons" asks for such differences to be explained. M3's matrix compares tiers only under each fixed schedule.
  - For M5 it shows that end-of-slot sampling is schedule-independent only where the design's stored values are. The recognized registers in these runs were.

## The rule proposed

1. **Candidates.** A candidate is a static variable of an instance (a module or interface, including active generate blocks) that is written by a procedural assignment in at least one edge-controlled process, and that:
   - has an enumerated type, or is an array whose elements have one; or
   - is the expression of a `case`, `casez`, `casex` or `case inside` statement, whole or by element.

   An edge-controlled process is an `always_ff` procedure, or an `always` procedure whose event control has an edge event. Other variables are not candidates and have no `fsm` rows.
2. **Recognition.** A candidate `q` is recognized when it meets all the conditions below. Otherwise it has one unmeasured row with an empty arm and the reason of the first condition it fails, in this order:

   | Reason when it fails | Condition |
   | --- | --- |
   | `array` | `q` is not an array, and no `case` selects an element of it |
   | `mixed` | Every write of `q` other than its declaration initializer is in edge-controlled processes |
   | `partial` | Every write of `q`, and of `n` below, targets the whole variable |
   | `computed` | Every value written to `q` is a constant, `q`, or one variable `n` written only in processes without edge events and in continuous assignments. Every value written to `n` is a constant, `q` or `n`. The arms of `?:` are taken separately |
   | `no-self` | At least one write of a constant to `n`, or to `q` when there is no `n`, lies under an `if` condition, a `?:` condition, a `case` expression or a `case` item that reads `q` |
   | `one-value` | At least two distinct known constants are written |
   | `no-storage` | `q` has a readable stored value, as for toggles |

   A constant is a constant expression after elaboration (11.2.1), parameters and enumeration members included. A constant with x or z bits may be written. It names no state.
3. **The next-state logic** is the writes of `n`, or of `q` when there is no `n`, together with the constant writes of `q` itself.
4. **States** are the union of:
   - the known constants written in the next-state logic;
   - the known constant items of every `case` whose expression is `q`;
   - the members of `q`'s enumerated type.

   Each state is named by its value as an unsigned decimal without leading zeros.
5. **Arcs.** For each write of a known constant `t` in the next-state logic, take the innermost `case` item around it whose `case` expression is `q`. The arcs are (s, t) for each state s ≠ t in the from-set:
   - for an item whose expressions are all known constants, the states they name;
   - for the `default` item, the states that no other item of that `case` names;
   - with no such item, or with an item that is not a known constant, every state.

   Self-arcs are not points.
6. **Counting.** At the sampling points of SCHEDULER_SPEC, read `q`'s stored value after state conversion in the selected state mode, and classify the sample:
   - `unknown` when a bit is x or z;
   - the state with its value;
   - otherwise `other`.

   Count as follows:
   - The first sample, and each sample whose value differs from the previous sample in any bit, adds one to the row of its class.
   - When such a sample and the previous one are both states, add one to the row of their arc, or to `arc@other` when they form no arc.
   - Equal samples count nothing.
7. **Rows.**
   - `source` is the declaration of `q`. Instances are as in M1. Ordinals follow M1, from zero per kind, instance and position.
   - The rows, in order:
     - `state@<v>` for each state in increasing value;
     - `state@other` when `q`'s type can hold a known value that is not a state;
     - `state@unknown` when `q`'s type is four-state;
     - `arc@<v>-<w>` for each arc in increasing (v, w);
     - `arc@other`.
8. **Not MC/DC, no paths.** The counts are entries and arcs. Sequences of arcs, dwell times and goals stay with the readers (P12 decision 10).

## What the coverage file gains

- `code.kinds` may contain `fsm`. It comes after `line`, `branch`, `toggle` and `expression`.
- **`code.definitions`:**

  | Selection | Version |
  | --- | --- |
  | `fsm` selected | `code-4` |
  | `expression` without `fsm` | `code-3` |
  | `toggle` without either | `code-2` |
  | otherwise | `code-1` |

  `code-4` defines all five kinds.
- A file without `fsm` stays byte-identical to one written before M5. The merge rule (identical versions and point metadata, saturating sums) applies unchanged.
- The rows keep the form `kind`, `instance`, `source`, `ordinal`, `arm` and `count` or `reason`. No field is added.
- **For the readers.** The schema number `kirimasim.coverage/1` and the functional section do not change. A reader that knows `code-1` to `code-3` meets an unknown version only when `fsm` is selected.

## Implementation outline

This is for the size of the work. The specification text follows.

- **`front`** finds candidates and applies the rule on slang's semantic model before lowering: procedural blocks and their timing controls, assignments, `case` statements and constant evaluation. It makes the rows and the SIR list `codeFsms` after `codeExpressions`. Each record holds:
  - the slot;
  - the index of its first row;
  - the state values in increasing order;
  - the arcs as pairs of state indices;
  - two flags: `other` present and `unknown` present.
- **`valsem`** holds the reference classification of a pair of samples. **`kernel`** samples bindings beside `sampleToggles`, after Postponed. It keeps the previous sample in the Context, finds the state and the arc by binary search, and counts with saturation. Tests cross-check the kernel against `valsem`.
- **`vm`** and **`codegen`** do nothing new. A binding is a time-slot-end observer, as a toggle binding is. RUNTIME_ABI is unchanged.
- **`--tier-check`** needs nothing new: only the kernel samples, once.
- **With FSM coverage off**, nothing is emitted, no previous values are allocated, and the canonical SIR bytes and PerfCount stay unchanged.

## Tests

A generator, `tools/gen_fsm_coverage_matrix.py`, makes the matrix. Its expected counts come from the end-of-slot value sequences that the generator itself drives, through a small model of the rule. A unit test cross-checks that model with `valsem`. The matrix covers:

- **Styles the rule recognizes:**
  - an enumerated register with a separate next-state variable, and one written in one process;
  - parameter states with `case`, `unique case`, `priority case`, `casez` and `case inside`;
  - a `default` item, a hold before the `case`, and `?:` in the next value;
  - synchronous and asynchronous reset;
  - `if` chains over an enumerated register.
- **Shapes it refuses**, one for each reason, and variables that are not candidates: two 1-bit registers like L0, and a counter.
- **Widths and types:** 1, 2, 32 and 65 bits; two- and four-state types; enumerations without a base type; states named by parameters.
- **Values:**
  - a value that is not a state;
  - x and z reaching the register: no reset, an x constant written, and `force`;
  - two edges in one time slot;
  - the first sample in both state modes;
  - interrupted slots and saturation.
- **Containers:** module, interface, active and inactive generate, instance arrays, two parameterizations with different states, and scope selection.
- **Tiers:**
  - VM, `--tier=native` and `--tier-check`, with islands on and off;
  - a register next to a fused region;
  - from source and from saved SIR;
  - `--sim-threads=2`;
  - both state modes.
  - Files are byte-identical within each schedule. Differences between schedules are explained as TEST_SUITE "P12 M2 tier comparisons" requires.
- **Merging:** two runs merged equal one run that covers both.
- **Mutants:** count a self-arc, drop the first sample, bridge an `unknown`, send a named arc to `arc@other`, recognize a refused shape, misorder the states, and count tier checking twice.

The M2 comparison is rerun with `line,branch,toggle,fsm` on Ibex and the CVA6 synthesis view in both modes.

## Proposed specification text

Each section goes after M4's section, or after M3's if M4's has not landed.

### ASSERTION_COVERAGE_SPEC: new section after "Expression points (P12 M4)"

> ### FSM points (P12 M5)
>
> Use `code-4` for `definitions` when `fsm` is selected; otherwise keep the version above. Keep the envelope, identity, ordering, merge and saturation rules of "Code points in the coverage file".
>
> A candidate is a static variable of an instance, written by a procedural assignment in at least one `always_ff` procedure or `always` procedure whose event control has an edge event, that has an enumerated type, is an array whose elements have one, or is the expression of a `case`, `casez`, `casex` or `case inside` statement, whole or by element. Other variables have no `fsm` rows. Recognize a candidate `q` when all of the following hold, and otherwise emit one unmeasured row with an empty arm and the reason of the first condition that fails: `array`, `q` is no array and no `case` selects an element of it; `mixed`, every write of `q` apart from its declaration initializer is in such procedures; `partial`, every write of `q` and of `n` targets the whole variable; `computed`, each value written to `q` is a constant, `q` or a single variable `n` written only in processes without edge events and continuous assignments, and each value written to `n` is a constant, `q` or `n`, taking the arms of `?:` apart; `no-self`, some write of a constant to `n`, or to `q` without `n`, lies under a condition, `case` expression or `case` item that reads `q`; `one-value`, at least two distinct known constants are written; `no-storage`, `q` has a readable stored value. A constant is a constant expression after elaboration; one with x or z bits names no state.
>
> The states are the known constants written to `q` or `n`, the known constant items of `case` statements on `q` and the members of `q`'s enumerated type, each named by its unsigned decimal value. For each write of a known constant `t` take the innermost `case` item on `q` around it: the states its expressions name when all are known constants, for `default` the states no other item of that `case` names, and otherwise every state; each state s ≠ t of that set forms the arc (s, t). Use the declaration of `q` as `source` and emit, in this order, `state@<v>` for each state in increasing value, `state@other` when the type can hold a known value that is not a state, `state@unknown` for a four-state type, `arc@<v>-<w>` for each arc in increasing order and `arc@other`. Count by VALUE_SEMANTICS "FSM coverage".

### VALUE_SEMANTICS: new section after "Expression coverage (P12 M4)"

> ## FSM coverage (P12 M5)
>
> Classify each sample of a recognized register as `unknown` when a bit is x or z, as the state with its value, or as `other`. The first sample, and each sample whose value differs from the previous sample in any bit, adds one to the row of its class. When that sample and the previous one are both states, add one to the row of their arc, or to `arc@other` when they form no arc. Equal samples count nothing, so a register that keeps its value counts no arc. Use the stored value after state conversion in the selected state mode. The reference operation belongs to `valsem`.

### SCHEDULER_SPEC: in "Sampling for toggle coverage (P12 M3)"

> Retitle to "Sampling for toggle and FSM coverage (P12 M3, M5)". Add: FSM bindings are sampled at the same point under the same rules, whether or not toggles are selected.

### SIR_SPEC: new section after "Expression instrumentation in format 1 (P12 M4)"

> ### FSM bindings in format 1 (P12 M5)
>
> When `fsm` is selected, append it last in `codeKinds`. Append the optional Design list `codeFsms` after `codeExpressions`; omit it when empty. Each `codeFsm` contains `slot` (SlotId), `first` (uint32 index into `codePoints`), `states` (strictly increasing known constants of the slot's width), `arcs` (strictly increasing pairs of distinct state indices) and the flags `other` and `unknown`, in that order. Its rows follow `first` in the order of ASSERTION_COVERAGE_SPEC "FSM points". Verify selection, integral storage without unpacked dimensions, instance, a location common to the rows, arm texts, reasons, bounds and flags against the type, and that the ranges cover all and only the measured `fsm` rows. Reject overflow and any `code.hit` targeting an `fsm` row. Preserve all prior canonical bytes without FSM bindings.

### CODEGEN_SPEC: new section after "Expression coverage (P12 M4)"

> ## FSM observation (P12 M5)
>
> Treat each FSM binding as a time-slot-end observer, as toggle bindings are. Preserve its value through generation and fusion or use the existing fallback before effects. Include bindings in the design digest and cache identity. Only the kernel samples committed values, once, also during tier checking. Use no new generated service. With FSM coverage off allocate no previous values and run no sampling pass.

### CLI 2.10

> Retitle to "Code coverage (P12 M1–M5, P10 M2a)". The kinds are `line`, `branch`, `toggle`, `expression` and `fsm`.

### TEST_SUITE: new section after "P12 M4 expression matrix"

> ### P12 M5 FSM matrix
>
> Generate the coding styles that ASSERTION_COVERAGE_SPEC "FSM points" recognizes, one shape for each reason it refuses, and variables that are not candidates. Cover widths 1, 2, 32 and 65, two- and four-state types, states named by enumerations and parameters, values that are not states, x and z, two edges in one time slot, the first sample, interrupted slots, saturation, containers, instances and scope selection. Derive expected counts from the end-of-slot sequences the generator drives and cross-check its model with `valsem`. Compare source and saved SIR, every tier of "P12 M2 tier comparisons" under each fixed schedule, a register beside a fused region and `--sim-threads=2`, in both state modes, and compare the two schedules. Include merging and mutants that count a self-arc, drop the first sample, bridge an unknown sample, misroute a named arc to `arc@other`, recognize a refused shape or count tier checking twice.

### PERFORMANCE: new section after "P12 M4 expression cost"

> ### P12 M5 FSM cost
>
> Before the kind is declared complete, use the P12 measurements with `line,branch` against `line,branch,fsm`, and with `fsm` alone against off, for Ibex/CoreMark and the CVA6 synthesis view in both state modes, at one revision. Record recognized registers, states, arcs, unmeasured rows by reason, completed time slots, changed samples, output bytes, generated calls, VM entries and fallbacks. No new performance gate is set; a human decides any budget.

### RUNTIME_ABI

> No change.

### Notes on approval

- Update the P12 plan: the M5 row, with the rule chosen.
- The P12 plan's "Not confirmed" item on clause 40 was answered with M4; section 1 adds what 40.2.1, 40.2.2 and 40.4 say about FSMs.
- CHANGELOG gets its line with the implementation.

## Measurement

The protocol is that of M2 and M4:

- native, warm cache, saved SIR, the first 8,192 cycles;
- one warm-up, then five alternating pairs, taking medians;
- a load limit of 9, in both state modes, at one revision.

| Mode | Selection |
| --- | --- |
| off | none |
| B | `line,branch` |
| F | `line,branch,fsm` |
| Y | `fsm` |

**Recorded:** the counts in the PERFORMANCE text above, recomputed from the run's own file.

**Tracked number:** the ratio of medians F/B and Y/off, for each CPU and state mode, together with the generated calls in F and B.

## Questions for the maintainer

**Answered on 2026-12-14:** (a) to all four: 1 rule R, with the registers outside it listed with a reason; 2 T2, the arcs that the next-state logic names, with `arc@other`; 3 counted at the end of each completed time slot, the first sample counting as an entry; 4 P12 decision 10 kept, so kirimasim reads no comments of 40.4 (accepting them may come as a later, separate proposal).

1. **The rule that recognizes a state register.**
   - (a) Rule R: candidates of an enumerated type or selected by a `case`, recognized under the conditions above, the rest listed with a reason. **Recommended.**
   - (b) Rule C: a `case` on the register only, with constant next values.
   - (c) Rule E: an enumerated type only.
   - (d) Rule K: any register with constant next values chosen by its own value.

   Grounds: section 2. On both designs (a) and (b) take the same 19 registers and wrongly take none. (a) also reads `if` chains over an enumeration and lists 8 candidates as not recognized. (c) misses all of Ibex's view and takes 4 data registers. (d) takes 1-bit flags.
2. **Which transitions are points.**
   - (a) T2: the arcs that the next-state logic names, with `arc@other`. **Recommended.**
   - (b) T1: every ordered pair of distinct states.

   (a) keeps the denominator to what the code can do: 58 against 166 in Ibex, 182 against 424 in CVA6. No run saw a change outside the named arcs. (b) matches the wording of kirimasim-unr's C03, at the price of rows for changes the code never makes (section 5).
3. **How entries and arcs are counted.**
   - (a) At the end of each completed time slot, as toggles are. The first sample counts as an entry, `unknown` and `other` have rows, and self-transitions are not points. **Recommended.**
   - (b) As (a), but the first sample only sets the baseline, as for toggles.
   - (c) At each committed write, with self-transitions, which needs probes in every tier.

   Grounds: section 1, grounds 3 to 5, and section 3.
4. **The comments of clause 40.4.**
   - (a) Keep P12 decision 10: kirimasim reads no pragmas. A design like L0 has no FSM rows, and kirimasim-unr codes its U4c example as one register in a `case` or of an enumerated type. **Recommended.**
   - (b) Amend decision 10 and also accept 40.4's comments as a way to name a state register.

   Note: 40.4 makes such comments take precedence over a tool's own extraction when they are present. With (a), kirimasim's FSM coverage does not honour them; a design that names its FSM only through those comments gets no FSM rows, and nothing tells the user why. (b) could also be a later, separate proposal.

## Not proposed now

- Arrays of state registers, counted element by element. CVA6 has one, with 8 entries.
- One-hot styles with `case (1'b1)` over bits of the register. Neither design has one.
- A state split over several registers or a concatenation, as in L0.
- Self-transitions, time spent in a state, and sequences of arcs.
- Names of states (enumeration members or parameters) in the file. Readers get the values. A later optional field could carry names without changing identities.
- Telling reset arcs apart from other arcs.
- Access during a run through the FSM objects of the VPI header: M6.

## Not confirmed

- Whether the README of the Ibex view describes its upstream commit. Its files match the inventory; the README was not checked.
- The time and memory cost. The numbers are counts. No timing was taken, under load averages of 19 to 100.
- Whether keeping the register observable costs a design its generation or fusion. Neither design fuses, so the runs could not show it.
- The cause of the CVA6 toggle difference between island settings (section 6). It was attributed by reading the source, not with process entry counts.
- Why, in four-state mode, every recognized register already holds its reset value at the end of the first time slot (section 3). It was seen in the VCDs, not traced.
- FSMs in the fixed 25 and in the UVM workloads. They were not surveyed.
- kirimasim-unr's example L1 was not run through the survey script.
- How `front` would find the next-state variable when it is also written inside a function called from the process. The survey script did not follow calls.
- That rule R and rule C differ on any real design. On these two they take the same registers.
