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

## Other simulators

- Icarus 13.0 and 14.0 (devel, `ca6b8d3`) are no reference: both report `sorry: trireg nets not supported`. How other simulators show L and H with a charge, or a decay under a rise or fall delay, is not confirmed.

## Not yet done

- Step 4, inout connections not collapsed; step 5, nets with a delay in a network.
- In an `alias`: a forced net among members joined bit by bit, parts of `uwire` nets, and arrays of different shapes. No step of M5 takes them.
- VPI does not report the type of a net, so it gives nothing of `trireg`.
