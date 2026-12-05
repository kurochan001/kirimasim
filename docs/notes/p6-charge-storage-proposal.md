# P6 M5: charge storage and the rest of switch-level modeling

[日本語](p6-charge-storage-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. Base `14a6b240`. Status: **approved on 2026-12-06** under the maintainer's standing approval of the recommended choices, all eight items of section 12. This is the specification proposal for M5 of the [P6 timing plan](p6-timing-plan.md), which comes after M2 ([record](p6-pulse-control-execution.md)) by the amended order. The clauses are 6.6, 6.7.1, 10.11, 23.3.3, 28.8, 28.12 to 28.16.2 and Annex E of IEEE 1800-2023. They are paraphrased here, never quoted. With this note, VALUE_SEMANTICS 5.7, SIR_SPEC 3.5, SCHEDULER_SPEC and UNSPECIFIED_BEHAVIOR (E7, N7, O16) record the approved rules, each saying that they wait for M5's implementation.

## 1. What it adds

- **`trireg` nets** with their charge strength (`small`, `medium`, `large`; medium by default), their driven and capacitive states, and charge decay (6.6.4, 28.15.2, 28.16.2). Today every `trireg` is reported as unsupported (VALUE_SEMANTICS 5.7, UNSPECIFIED_BEHAVIOR E7).
- **Capacitive networks**: charge shared between `trireg` nets joined by switches (6.6.4.1).
- **`inout` connections that are not collapsed** (N7): ports of different widths or signedness, a forced bit, a port expression.
- **`alias`** of parts, concatenations and arrays of nets (10.11), which are reported as unsupported today.
- **Nets with a delay joined both ways**, by a switch, an `alias` or an `inout` connection; M1 left them to M5 ([record](p6-module-paths-execution.md)).
- **Errors** for switch terminals that 28.3.6 and 28.8 forbid and slang accepts.

What runs today stays: MOS and bidirectional switches with the P1 contract ([proposal](mos-switch-proposal.md)), the solver of a network by worlds of uncertain switches, and Table 28-8 for resistive devices. The P6 [cell-library survey](p6-cell-library-survey.md) found none of these constructs in gf180mcu, IHP sg13g2 or sky130: M5 is for the standard and for designs written at the switch level.

## 2. `trireg` nets

- **Declaration.** A `trireg` net, scalar or vector, of a 4-state integral type, with an optional charge strength. Each bit is a node of the strength network (VALUE_SEMANTICS 5), and its charge strength is its **size**: small 1, medium 2, large 4 on the scale of 5.2. A drive strength on a `trireg` belongs to its net declaration assignment, as on any net; slang reports a charge strength on any other net.
- **Its value before anything drives it** is x at its size (6.6.4, and the default initialization of nets in 6.7.1).
- **The stored value.** Each bit keeps a stored value: 0, 1, x or z.
- **The driven value.** After each resolution, the bit has the range that its drivers give it, through the network, as today. Drivers are processes, gates, pulls, MOS outputs and forces: everything but the charge of `trireg` nets.
  - The range is not z (a driver gives 0, 1 or x): the bit is **driven**. Its value is that range.
  - The range is z: the bit is **capacitive**. Its value is the charge of section 3 that reaches it, which for a lone `trireg` is its stored value at its size.
  - The range is L or H, a driver that is 0 or 1 or off: the value is the hull of the range without its z end and the value it would have if capacitive. It is never z when the stored value is not z.
- **The stored value after each resolution** is the 4-state value of the bit's new value (L and H count as x). In the capacitive state this changes the stored value only through charge sharing.
- **z** is stored only when the bit is forced to z, or when it is capacitive and no charge reaches it after holding z (28.16.2). A force is a driver, so the forced value is stored, and kept after the release while the drivers stay off.
- **Several drivers** resolve as on a `tri` net (28.12). A `trireg` that is not in a network and has one driver is still a strength net, since it must keep its value.
- **Ports.** Table 23-1 gains its `trireg` row and column. When a collapsed net is a `trireg`, it takes the size of the `trireg` that dominates, which is the external one when both are (23.3.3.7). A `trireg` whose connection is not collapsed keeps its own node, joined as in section 5.

## 3. Capacitive networks

- **Charge is a source.** In each world of the network (the P1 contract's section 3), each capacitive `trireg` bit adds a source at its node: its stored value at its size (z adds nothing). The source reaches other nodes through the switches that conduct in that world, reduced by Table 28-8 through resistive ones (large to medium, medium to small, small stays small), and through nonresistive ones unchanged. It does not cross a MOS switch backwards, as a MOS output is directed (Figure 6-1).
- **Only where nothing drives.** In one world, the nodes that conduct to each other either all have a driver or none has; charge sources are used only in groups with no driver. A driven `trireg` adds no charge.
- **Resolution.** At each node the ranges that reach it resolve as today, and the result is the hull over the worlds. A larger charge wins over a smaller one; equal charges with different values give x; a wire node in the group shows the charge.
- **One resolution per change.** The stored values used as sources are those from before the change; the new stored values come from its result. No further pass is made at the same time: the next change uses them. Figures 6-2 and 6-3 come out as the standard states them.

## 4. Delays and decay

- **Delays of a `trireg`** (28.16.2): with three values, the first two delay transitions to 1 and to 0 as a net delay does (O13), and a transition to x takes the smaller. The third is the **decay time**, not a turn-off delay. With one or two values there is no decay. `min:typ:max` follows `--mintypmax`.
- **Decay.** It starts when a bit's drivers all turn off, that is when its driver range becomes z in every world, while its stored value is 0 or 1. It ends when a driver gives 0, 1 or x again. When the decay time has passed, the stored value becomes x and the bit is resolved again; the x is published then, without the rise or fall delay. Charge sharing during the decay does not restart it.
- **Directives.** `` `default_decay_time `` and `` `default_trireg_strength `` belong to Annex E, which is informative. kirimasim does not apply them. Whether the front can see them through slang is not confirmed; if it can, they give the warning `kirima-directive-ignored`.

## 5. `inout` connections (N7)

- **Rule.** A port connection that is not collapsed into one net is, for `inout`, a bidirectional connection that does not reduce strength (23.3.3): each bit of the port is joined to its bit of the connection, as by a `tran`. P1 already runs this for parts of nets.
- **Widths.** The bits are paired from the right end (LSB). The bits of the wider side with no partner are not joined (Icarus 13.0 does the same and warns; checked 2026-12-06).
- **Signedness** does not matter to a bit-by-bit connection (23.3.3.8 is about the values of expressions).
- **Now joined:** different widths, different signedness, a forced bit of the outer net, and an `inout` port declared with a port expression (`.p({a, b})`).
- **Still unsupported:** nets that are not integral (an unpacked structure as an `inout` port) and arrays of nets, which have no M5 matrix. `uwire` stays an error in slang.

## 6. `alias`

- An `alias` makes its members the same physical bits (10.11). Members that are whole nets of one type keep sharing one slot, as today. Every other member, a part-select, a concatenation or an array of nets with the same shape, is joined bit by bit by identity edges, as in section 5. A net may appear in several `alias` statements; the joins add up.
- slang reports the errors of 10.11: nets of different net types, and a bit aliased to itself or twice.

## 7. Switch terminals

- **A vector terminal on a single switch** is an error (28.8 allows only scalar nets and bit-selects as bidirectional terminals, and 28.3.6 makes vectors part of arrays of instances). Today it is reported as unsupported; slang accepts it. Icarus 13.0 rejects it.
- **An array of switch instances** whose terminal has neither one bit nor one bit per instance is an error (28.3.6). slang reports it for `rtranif1` and `nmos` but accepts it for `tran` and `tranif1`; why is not confirmed. kirimasim reports it for all.
- The other checks of `Lowerer::lowerPassive` and `Lowerer::lowerMos` stay as they are. Delays on `tran` and `rtran`, and selects that are not constant, are already slang's errors.

## 8. Nets with a delay joined both ways

- **Rule.** The network is solved from undelayed values. A net with a delay that is a node of the network publishes its own value after its delay (O13); its readers see the delayed value, and the network does not. The rule covers switches, `alias` and `inout` connections.
- A `trireg` with delays in a network keeps its stored value on the undelayed side, and the delays of section 4 apply to what its readers see.
- **Still unsupported:** drivers of a delayed net that meet through an `input` or `output` port, and nets of unpacked types with a delay, which need M1's per-bit rows extended to arrays. They have no milestone.

## 9. Rows of UNSPECIFIED_BEHAVIOR

- **E7** becomes "Strengths and resolution", in force, with `trireg` by this note.
- **N7** becomes: an `inout` connection not collapsed joins its bits from the LSB as a `tran` would, whatever the signedness; unpaired bits stay unjoined.
- **A new row O16**, the readings of 6.6.4 and 28.16.2:
  - a driver range of L or H is a driver that may be off, so the `trireg` takes the hull of its driven and capacitive values;
  - the stored value is the 4-state value of each new value;
  - charge is used only in groups of nodes with no driver, with one resolution per change;
  - decay needs every world off, is not restarted by sharing, and publishes x without the rise or fall delay;
  - with fewer than three delays there is no decay;
  - Annex E's directives are not applied;
  - nets with a delay in a network delay only what their readers see.

## 10. SIR, the kernel, valsem and the VM

- **SIR.** `SlotKind` gains `Trireg`. A `trireg` slot carries its size and decay time (optional fields of SIR v1; the reviewed contract `docs/spec/sir-v1-contract.txt` takes them). The verifier checks that the size is 1, 2 or 4, and that only `trireg` slots have them.
- **valsem** holds the meaning: the resolution of a network with charge sources (an extension of `valsem::resolvePassive`) and the update of the stored value. The kernel is cross-checked with it, as the P1 network is.
- **Kernel.** `NetKind` gains `Trireg`. The stored values and the decay deadlines live in the Context. The network solver adds charge sources per world, and a decay is an event of the kernel's queue. Designs without `trireg` keep their cost.
- **VM** passes the slot fields; native code reaches the same kernel calls.

## 11. Tests

- **`trireg` matrix**, a generator run on both tiers: size × driver kind (continuous assignment with each strength, gate, three-state gate with a control of 0, 1 and x, `nmos`, `rnmos`, pull) × sequences of driver values (0, 1, x, z, L and H) × delays (none, rise and fall, with a decay time) × force and release. The expected values come from a new plain reference written from sections 2 to 4, which shares no code with the kernel.
- **Network matrix:** pairs and chains of `trireg` nets of every size and stored value, joined by `tran`, `rtran`, `tranif0/1`, `rtranif0/1` with controls of 0, 1 and x, and by MOS switches, with a wire node between them.
- **`inout` and `alias` matrices:** widths, signedness, forced bits and port expressions; parts, concatenations and arrays.
- **Delayed nets in networks:** each joining kind × a delay on either side.
- **Separate cases:** designs written anew after Figures 6-1, 6-2, 6-3 and 28-26; the new errors; the directives' warning.
- **Expectation changes**, in their own commit first: the unsupported cases that now run (`gen_net_delay_matrix.py`: `switch`, `alias`, `inout_port`; `gen_unsupported_matrix.py`: the `alias_*` rows; the `trireg` case of `run_result_tests.py`; the unit tests that expect "inout port"), and the vector-terminal cases that become errors.
- Unit tests for the kernel and the verifier, new mutants in `tools/mutants.py`, and PerfCount values unchanged.

### Steps

1. `trireg` alone: sections 2 and 4.
2. Capacitive networks: section 3.
3. `alias` and switch terminals: sections 6 and 7.
4. `inout` connections: section 5.
5. Nets with a delay joined both ways: section 8.

Each step comes with its matrix, its expectation changes and its record.

## 12. Approvals this proposal needs

1. **`trireg` states and the stored value** (section 2, O16).
2. **Charge sharing** (section 3, O16).
3. **Delays, decay and the directives** (section 4, O16).
4. **`inout` connections** (section 5, N7).
5. **`alias`** (section 6).
6. **The errors for switch terminals** (section 7).
7. **Nets with a delay joined both ways** (section 8, O16).
8. **SIR, the kernel, valsem, the VM, the tests and the steps** (sections 10 and 11).

## Not confirmed

- **No simulator at hand is a reference.** Icarus 13.0 and 14.0 (devel, `ca6b8d3`) reject `trireg` ("trireg nets not supported") and net delays ("net delays not supported"); checked on 2026-12-06. Verilator does not model strengths. How other simulators treat a driver of L or H on a `trireg`, the strength of a decayed x, and charge sharing among more than two nets is not confirmed.
- Whether slang keeps `` `default_decay_time `` and `` `default_trireg_strength `` where the front can see them.
- Why slang accepts an array of `tran` or `tranif1` instances whose terminal width matches neither rule of 28.3.6. A report upstream waits for the maintainer.
- The standard gives no result table for its decay example (28.16.2.2); the expected values of the case written after it come from section 4.
