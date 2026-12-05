# P6 M5: charge storage runs

[日本語](p6-charge-storage-execution.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. This records step 1 of the [approved proposal](p6-charge-storage-proposal.md), M5 of the [P6 timing plan](p6-timing-plan.md): `trireg` nets alone, sections 2 and 4 of the proposal. The expectation change went first in a commit of its own: `cli/result` used `trireg` as its construct that lowering reports as unsupported, and `trireg` now runs, so it uses `interconnect`.

## What runs

- **`trireg` nets** on both tiers (6.6.4, 28.15.2). Each bit is a node of the strength network with its size, small 1, medium 2 (the default) or large 4, and a stored value, x at first. When its drivers give it a range other than z it is driven and takes that range; when they give z it shows its stored value at its size; with L or H it takes the hull of their driven end and that charge (O16). After each resolution it stores the four-state value of its new value.
- **Decay** (28.16.2). The third delay of a `trireg` is its decay time. It starts when the drivers turn off with a 0 or 1 stored, a driver that turns on before it ends cancels it, and at its end the stored value becomes x at the size, published at once, without the rise or fall delay. The time is scaled and rounded as other delays are, and `--mintypmax` chooses among `min:typ:max`. With one or two delays there is no decay.
- **The other delays** delay the net as O13 delays a net: to 1 the rise delay, to 0 the fall delay, to x and z the smaller.
- **Forces.** A force on a `trireg` with no declared delay drives its node: it is shown, stored, held after the release, and a decay starts at the release. On a `trireg` with a declared delay the force is on the net after the delay (O13), and the held charge does not change.
- **Ports** (23.3.3.7). Table 23-1's `trireg` row and column apply to collapsed ports, and the dominating `trireg` gives the net its size; when both sides are `trireg`, the external one dominates.
- **Charge shared through switches** runs too: the kernel's network solver, shared with the passive switches, takes the charge of capacitive `trireg` bits as sources in each world. The random cross-check below covers it; its matrix came with step 2 (below).
- **A net declaration assignment** (`trireg (pull0, pull1) t = 1'b0;`) is a driver with its strengths.
- **Warning** `kirima-directive-ignored` for `` `default_decay_time `` and `` `default_trireg_strength `` (Annex E, informative), which are not applied. slang keeps them in the syntax tree, so the front finds them.
- **Still unsupported:** a `trireg` with a delay joined by a switch (step 5) and a `trireg` joined through part of a port (step 4). An `alias` of a `trireg` and a net of another type is slang's error (10.11).

## Where the rules live

- **Front:** `netKindOf` and `triregCharge` (`src/front/lower.cpp`) give the kind and the size; `Lowerer::newSlot` makes every `trireg` a strength net; `initialRanges` (`src/front/lower_strength.cpp`) starts a bit as x at its size; `mergeNetKinds` and `Lowerer::mergePorts` apply Table 23-1 and the dominating size; `Lowerer::delayNets` (`src/front/lower_module_path.cpp`) takes the third delay as the decay time and gives the private net before the delay the charge; `Lowerer::lower` reports the directives.
- **SIR:** `SlotKind::Trireg`, and the optional fields `charge` and `decay` of `sir::Slot` in SIR v1; the reviewed contract `docs/spec/sir-v1-contract.txt` takes them. The verifier checks that a `trireg` slot, and only one, has a size of 1, 2 or 4 and strength nodes of its kind.
- **Kernel:** the Context's `StrengthDrivers` holds each node's charge. `Scheduler::computeStrengthComponent` resolves a lone node with its charge; `Scheduler::solvePassiveStrengthIsland`, through `Scheduler::routeStrengthRoot`, routes the drivers and then, in each world, the charges among the nodes that nothing may drive; `detail::withCharge` combines them. `Scheduler::commitStrengthCharges` stores the values after each committed publication and starts or cancels the decay; `Scheduler::deliverStrengthDecay` ends it; `Scheduler::driveNetDelay` publishes a decay's x with no delay.
- **valsem:** `valsem::resolveCharged` is the reference of one resolution.
- **VM:** it maps the kind and passes the size, the decay time and the node that holds each delayed bit's charge to the kernel, for both tiers.

## Found during the implementation

- **A charge strength cannot be written in an ANSI port declaration:** the grammar of `net_port_type` has none (A.2.2.1), and slang reports a syntax error. The tests of ports declare the nets in the module.
- **Before a net delay first publishes**, a `trireg` with a delay shows its drivers' x as a wire does (O13, VALUE_SEMANTICS.md 5.3). One rule changed for it: a device's output bit starts the relay of a `trireg` at x, as it starts a wire's; it started at x at the size.
- **Charge sharing** came with step 1, as the network solver is shared. What step 2 adds is its matrix.
- **Routing charge only among nodes that nothing may drive** cannot change a result, in the kernel or in valsem: a node joined by a conducting switch to a node that cannot be z cannot be z itself, as no transfer of Table 28-8 takes a strength to 0, and no resolution with a point other than 0 gives one that may be z. The choice of sources alone keeps charge among such nodes. The check stays, as the proposal words the rule so, and its two mutants are not listed, as no test can catch them.

## Tests

- `tools/gen_charge_matrix.py`, run by `cli/charge` on both tiers: 60 cases and 2,673 expected lines.
  - Kind of driver × declared delays: `bufif1` strong and weak, `nmos`, a conditional continuous assignment, a `bufif1` with a `pullup`, and two `bufif1` of different strengths; no delay, one, two, three with decay 0, 7 and 30, and rise and fall with decay. Each case has a `trireg` of each size and one with none, through one stimulus that turns the drivers on and off, to L and H, z data and z control, and off for less and for more than the decay times.
  - Six ports of Table 23-1, with each side dominating, both `trireg`, and `tri0`, `tri1` and `supply0`.
  - Separate cases: undriven sizes and net declaration assignments; forces without a delay, with a decay and with a delay, and on a `trireg` joined to another by a `tran`, whose expected lines are written from O16, as the reference models one node; the decay time scaled, rounded and chosen by `--mintypmax`; the start of a net delay; the directives; the two forms left unsupported.
- The expected values come from `tools/charge_reference.py`, written from the texts of VALUE_SEMANTICS.md 5.2 to 5.4, O13 and O16. It shares no code with the kernel or valsem.
- Unit tests: three `ChargeNetwork` tests, the kernel against `valsem::resolveCharged` on 400 random networks of wires, a wand, a uwire and `trireg` nodes of every size joined by switches on, off and uncertain, through seven resolutions each with the stored values carried; the times of a decay, its cancelling and its end; and the charges the kernel refuses. One `ChargeSir` test of the fields and the rows the verifier refuses.
- `tools/mutants.py` gains 17 mutants, and two existing mutants were moved onto the rewritten code. Each was caught when it was added.

## Step 2: capacitive networks

Date: 2026-12-06. Step 2 adds the matrix of capacitive networks (section 3 of the proposal). It ran with no change to the implementation: step 1's solver already took charge as sources in each world.

- `tools/gen_charge_network_matrix.py`, run by `cli/charge` with step 1's matrix: 34 cases and 9,322 expected lines.
  - Joining device × shape: `tran`, `rtran`, `tranif1`, `tranif0`, `rtranif1`, `rtranif0`, `nmos`, `pmos`, `rnmos` and `rpmos`; two `trireg` nets joined directly, through a wire, or through a third `trireg` of medium size that nothing drives. Each case has a network for each of the nine pairs of sizes, each `trireg` with its own `bufif1`, through one stimulus that changes one register at a time: it stores different values on the two sides, joins and separates them with controls of 0, 1 and x, drives one side through the join, and drives x.
  - Four designs written anew after Figures 6-1, 6-2, 6-3 and 28-26: the same kinds of connection and events, with other names, times and observation. Figure 28-26's design adds a second `nmos` that passes the held charge on to a small `trireg`.
- The expected values come from `tools/charge_reference.py`'s new `Network`, written from O16, section 3 of the proposal, the meaning of a network in `docs/notes/mos-switch-proposal.md` section 3 and Table 28-8. It shares no code with the kernel or valsem. Its results for Figures 6-2 and 6-3 were checked by hand against what 6.6.4.1 states.
- What the matrix shows: through a resistive switch a large charge arrives as medium and wins over a small one but ties with a medium one, giving x (`21X` where a small `trireg` holding 1 is joined, in one world only, to a large one holding 0); a MOS switch carries a held charge one way and drives the other side at the charge's strength, so a large `trireg` gives a medium 1 through `rnmos`; a control of x gives the hull of the joined and the separated values, and the stored value is its four states, x where the two differ.
- No new mutant: the matrix tests no new code. Step 1's mutants of the charge pass are caught by the unit tests already.

## Step 3: `alias` and switch terminals

Date: 2026-12-06. Step 3 implements sections 6 and 7 of the proposal. The expectation change went first in a commit of its own: the four `alias_*` inputs of `tools/gen_unsupported_matrix.py` (a part, an array, different signedness, nets joined apart) move to the accepted inputs and must run silently.

- **What runs:** the members of an `alias` are the same physical bits (10.11). Whole nets of one type, kind and charge size still share one slot. Every other member is joined bit by bit by identity edges, which do not change strength (a supply driver stays supply): parts and indexed parts, bit-selects, concatenations, arrays of nets of one shape (whole, an element that is itself an array, or a slice), nets of different signedness, `trireg` nets of different sizes, and nets that other aliases joined apart. Bits pair from the least significant bit; arrays pair element by element from their left bounds. Every name of a bit reads the resolution of all the drivers of all its names, and joined `trireg` bits share charge as one node, so the larger size shows.
- **Errors (section 7):** a vector terminal of a single bidirectional switch (28.8, 28.3.6), and a terminal of an array of switch instances that has neither one bit nor one bit for each instance (28.3.6), reported once for the array. slang itself reports the second for `rtran`, `rtranif0` and `rtranif1` ("cannot connect"); for `tran`, `tranif0` and `tranif1` kirimasim does.
- **Still unsupported:** a forced net among members joined bit by bit, as an identity edge does not make a force override the drivers of every name of the bit (MOS/port contract 5 makes a force a strong root, which another strong driver ties); parts of `uwire` nets; arrays of different shapes, whose overlay the proposal does not set; and an `alias` of a net with a delay (step 5).
- **Where:** `Lowerer::aliasNets` shares the slot or records the joins, with `Lowerer::aliasBits` and `Lowerer::aliasElements`; `Lowerer::connectPartialNetPorts` refuses forced nets, merges the kinds of joined bits through the same one place as inout ports' identity edges (its `unite`), and adds the identity edges; `Lowerer::finishStrengthNets` starts a joined `trireg` bit that nothing writes as x at its own size; `Lowerer::lowerPassive` reports the terminal errors. The kernel, the VM and SIR are unchanged: identity edges are P1's.
- **Found:** in step 1 an `alias` of whole `trireg` nets of different sizes shared the first one's slot and size; such nets are now joined bit by bit, so the larger size shows on both.

### Tests

- `tools/gen_net_join_matrix.py`, run by `cli/net_join` on both tiers: 188 cases and 3,238 expected lines.
  - Spelling of the members (15: part, indexed part, bits, concatenation with a whole net, concatenations on both sides, three members, two statements that share bits, overlapping statements, signedness, nets joined apart, an ascending range, two bits of one net, whole arrays, array elements, an array slice) × drivers (4: one name driven, every name driven strong, every name at a different strength with supply among them, values with z bits) × container (3: the module, a generate block, a module that the top instantiates). Each design prints the `%v` of every bit of every net before and after its drivers change.
  - `trireg` nets of different sizes joined by parts and as whole nets, and a joined pair that nothing drives.
  - The three forms that stay unsupported, and the terminal errors for `tran`, `tranif0` and `tranif1`.
- The expected values come from `tools/charge_reference.py`'s `Network`, with the bits an alias joins as one unchanged join. It shares no code with the kernel or valsem.
- Unit test `ChargeSir.AliasJoinedTriregBitsStartAtTheirSizes`: the start values in SIR of `trireg` bits that an `alias` joins and nothing writes. A run cannot show them, as the kernel resolves every component before anything reads it.
- `tools/mutants.py` gains six mutants, and the one of an `alias` of a part moved to the `uwire` refusal. Each was caught when it was added.

## Step 4: `inout` connections

Date: 2026-12-06. Step 4 implements section 5 of the proposal, and the part of section 2 about a `trireg` whose connection is not collapsed. The expectation changes went first in a commit of their own:

- `tests/unit/partial_inout_port_test.cpp`: the three mappings that were rejected (a wider connection, a forced bit, different signedness) run, in the new test `UnequalSignedAndForcedMappingsJoinFromTheLsb`; the rejections keep a select that is not constant and gain a slice on an inout array port.
- `tests/unit/converting_port_test.cpp`: `ExplicitPartialInoutRetainsItsDiagnostic` becomes `ExplicitWiderInoutJoinsItsLowBits`.
- `tools/gen_charge_matrix.py`: `part_port`, a `trireg` joined through part of a port, leaves the unsupported cases.

What changed:

- **What runs:** an inout connection that is not collapsed joins each bit of the port to its bit of the connection by an identity edge, from the least significant end, whatever the widths and the signedness; the wider side's other bits stay unjoined (N7). The connection may be a whole net, a part, a concatenation or an element of an array of nets; the port may be a whole net or a port expression, `.p(x[2:1])` or `.p({x, y})`. A forced bit, outside or inside, publishes its force and passes it on as a strong root (MOS/port contract 5), as the nets of a switch do.
- **`trireg`:** a `trireg` bit whose connection is not collapsed keeps its own node. It takes no part in the merge of Table 23-1 bit by bit, and the kind the other bits merge to does not reach it. Its charge reaches the bits joined to it when they are open, and the pull of a `tri0` still wins over it. The implicit drivers of the other bits belong to a bit that is not a `trireg`'s. This holds for every port whose connection is joined bit by bit, input and output too.
- **Still unsupported:** an array of nets that an inout port does not collapse (a slice on an array port), a multi-port with a part that is not inout (reported as before), and nets with a delay (step 5).
- **Where:** `Lowerer::lowerPorts` takes an inout port expression as a candidate; `Lowerer::connectPartialNetPorts` pairs the bits (`Candidate::pairs`), accepts forced bits of inout connections, keeps `trireg` bits out of the merge (its `unite`) and gives the implicit drivers to a bit that is not a `trireg`'s; `Lowerer::lowerScope` passes over a multi-port whose parts are all inout. `Lowerer::finishStrengthNets` now treats a `trireg` bit of another kind as an internal error. The kernel, the VM and SIR are unchanged.
- **Found:** slang binds an inout connection as the left side of an assignment, so the connection reaches the candidates with no conversion whatever the widths. slang gives each part of a multi-port a connection of its own, with the bits of the connection from the right end, so the parts reach `Lowerer::lowerPorts` as ports. A whole net on each side with the same width and signedness is collapsed whatever the direction of its range, so the matrix's ascending port meets a concatenation.

### Tests

- `tools/gen_net_join_matrix.py`, `cli/net_join`: 219 new cases, 3,650 expected lines.
  - The shape of the port and its connection (12: a narrower port, a wider port, a signed port, a signed connection, a part, a concatenation, an ascending port on a concatenation, an element of an array of nets, a multi-port, a multi-port with a bit-select, a port expression of a part, a wider port expression) × drivers (6: inside only, outside only, every net at its own strength with supply among them, values with z, a bit of the connection forced to x and a bit of the port forced to z, each released later) × container (3). Each design prints every bit on both sides at 1 and 3, and at 5 when a bit is forced.
  - `trireg` nets joined through parts of inout ports on either side, with a `tri0` port net.
  - The two forms that stay unsupported.
- The matrix now has 407 cases and 6,888 expected lines. `tools/charge_reference.py` gained the force and release of a wire bit (MOS/port contract 5) for it.
- `tools/mutants.py` gains nine mutants, and two of the partial inout ports follow the new code. Each was caught when it was added. The mutant that accepted a directed partial port whose sides differ in signedness is dropped: `Lowerer::lowerPorts` keeps such ports as converting carriers and never gives them to `connectPartialNetPorts`, so that check, now removed, could not change a result; the inout case with different signedness, which caught the mutant before, now runs.

## Step 5: nets with a delay in a network

Date: 2026-12-06. Step 5 implements section 8 of the proposal. The expectation changes went first in a commit of their own: in `tools/gen_net_delay_matrix.py` the unsupported cases `switch`, `alias` and `inout_port` leave, and in `tools/gen_charge_matrix.py` the case `switch_delay`, a `trireg` with a delay joined by a switch, leaves; the forms now run in the matrix below.

What changed:

- **What runs:** a net with a delay of its own (O13) joined by a switch, an `alias` or an inout connection, on either side. The network is solved from undelayed values: the net's place in it is the private net that its drivers drive (P6 M1), and its readers see the value after its delay, as they do when it is alone. A `trireg` with delays keeps its stored value on the undelayed side, its decay publishes x without the rise or fall delay as before, and charge shared through the network reaches the net at once, as a change of strength alone. The kinds that the bits of such a net take where they are joined (Table 23-1) are the private net's.
- **Two readings, added to O16 under the standing approval:** a force on such a net stays on the net, as in M1, and does not reach the network, so the other nets keep their drivers' values; and a bit of the private net that the network joins starts unknown, as a bit with a driver does, until its first delayed value (specify contract 2), so a net that the network leaves at z at time 0 goes from x to z after its turn-off delay. Because a force on such a net does not reach the network, an `alias` of a forced net with a delay runs, unlike other forced nets joined bit by bit.
- **Still unsupported:** drivers that meet a net with a delay through an input or output port (a port to or from such a net stays a continuous assignment, O13), and a net of an unpacked type with a delay. Neither has a milestone.
- **Where:** `Lowerer::delayNets` makes the private net for a net that is joined even with no driver of its own, and moves the ends of the network's edges and the joined kinds (`portBits_`) from the net to it. `Lowerer::connectPartialNetPorts` and `Lowerer::aliasNets` take the bits of such nets (`Lowerer::staticNetBits` no longer leaves them out); `connectPartialNetPorts` still refuses them to directed ports, and leaves them out of its forced nets; `aliasNets` gives such a member its own slot; `Lowerer::lowerPorts` gives an inout port net with a delay to the candidates. `Lowerer::finishStrengthNets` starts a joined bit of a private net at X, beside devices and nested relays. The kernel, the VM and SIR are unchanged; the SIR verifier's check that no strength edge touches a net with a delay keeps holding, as the edges touch the private net.
- **Other entries through the same places:** the relays of module paths, gates, MOS devices and continuous assignments already drive the private net (M1); a switch, an `alias` and an inout connection all reach the network through `passiveConnections_`, so the one move covers the three, in a module, a generate block or an instance.

### Tests

- `tools/gen_net_delay_matrix.py`, run by `cli/specify_p6` on both tiers: 12 new designs with 288 variants and 5,836 expected lines, and 6 cases written by hand.
  - The join (6: `tran`, `rtran`, `tranif1` with a control that changes, `alias`, a whole inout port and a part of one through a concatenation) × the net with the delay (3: the first, the second, both with different delays) × the net the driver is on (2) × a pull on the other net or none (2) × the driver (2: a gate and a MOS switch) × the container (2: the top module and a generate block). The sources take the changes of M1's matrices with x. The expected values come from `tools/charge_reference.py`, which solves the network from undelayed values, and `tools/module_path_reference.py`, which delays them.
  - By hand: a force on a net with a delay in a network; a `trireg` with delays and a decay; charge shared to a net with a delay and a `trireg` with delays; an `alias` of a forced net with a delay; the kinds of joined bits, with a `tri0` port; one bit of a vector joined.
- `tools/mutants.py` gains ten mutants, and one of the inout joins and one of the partial inout ports follow the new code; the mutant that named a net with a delay in the inout diagnostic is dropped with the diagnostic. Each is caught. The one on the SIR verifier's check survived at first, as the existing test of malformed rows looks only for some error; the new unit test `NetDelaySir.AStrengthEdgeOnTheNetItselfIsRejected` looks for that check's message.
- Icarus 13.0 and 14.0 (devel) do not run net delays (`sorry: net delays not supported`, as in M1), so no other simulator was compared.

### The end of M5

With step 5, the five steps of the proposal are done. The plan's exit criterion for M5 holds: the matrices pass on both tiers (`cli/charge`, `cli/net_join`, the network cases of `cli/specify_p6`), VALUE_SEMANTICS.md 5.7 and UNSPECIFIED_BEHAVIOR.md E7, N7 and O16 are amended and in force. Whether M5 is complete is for the maintainer to judge.

## Other simulators

- Icarus 13.0 and 14.0 (devel, `ca6b8d3`) are no reference: both report `sorry: trireg nets not supported`. How other simulators show L and H with a charge, or a decay under a rise or fall delay, is not confirmed.
- Step 4, checked on 2026-12-06 with Icarus 13.0: of the 72 inout designs of the matrix whose container is the top module, 64 print the same lines, and Icarus pairs the bits from the least significant end with a warning. Six of the others print `%v` of an element of an array of nets, which Icarus 13.0 does not do (`sorry: Format 10 not implemented`). In the last two, a bit of the port is forced and the two sides differ only in signedness: Icarus shows the force on both sides, as of one collapsed net, which 23.3.3.7 allows; kirimasim collapses only nets of the same width and signedness (SIR_SPEC.md 3.5) and shows a force where it is (SCHEDULER_SPEC.md 14.4).

## Not yet done

- Drivers that meet a net with a delay through an input or output port, and nets of an unpacked type with a delay. No step of M5 takes them.
- An array of nets that an inout port does not collapse, and a multi-port with a part that is not inout. No step of M5 takes them.
- In an `alias`: a forced net without a delay of its own among members joined bit by bit, parts of `uwire` nets, and arrays of different shapes. No step of M5 takes them.
- VPI does not report the type of a net, so it gives nothing of `trireg`.
