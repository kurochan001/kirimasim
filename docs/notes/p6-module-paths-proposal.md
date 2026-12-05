# P6 M1: module paths of every form

[日本語](p6-module-paths-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-05. Base `fe59a46d`. Status: **approved on 2026-12-05**, all eight items of section 11. This is the specification proposal for the rest of M1 of the [P6 timing plan](p6-timing-plan.md). M1a ran first ([record](p6-checks-off-execution.md)), and M3 after it ([record](p6-timing-checks-execution.md)). The clauses are 30.3 to 30.6 of IEEE 1800-2023, with 28.16 and 10.3.3. They are paraphrased here, never quoted. Nothing in `docs/spec/` or the code changes with this note.

## 1. What it adds

- **Vector terminals** with full (`*>`) and parallel (`=>`) connections (30.4.5), and constant bit-selects, part-selects and indexed part-selects of them.
- **`inout` terminals**, as sources and as destinations (30.4.1).
- **Terminals named through an interface port** (`p.data`, A.7.3).
- **Variable destinations**: an `output` port that is a variable (30.4.1).
- **Destinations with any drivers inside the cell**:
  - several drivers;
  - three-state gates, MOS switches and UDPs;
  - drivers in child instances, as in the gf180 cells.
- **`ifnone` beside an unconditional edge-sensitive path** for the same terminals (30.4.4.4).
- **A path declared twice.**
- **Delays declared on nets** (`wire #5 n;`), on any net, with or without paths (28.16, 10.3.3).

**Why now.** Of the three libraries of the [survey](p6-cell-library-survey.md), gf180 needs drivers in child instances. Each of its cells takes its outputs from a functional submodule. Today kirimasim reports those paths as unsupported: `dffrnq_1` was run on 2026-12-05, with `--timing-checks=off` and `-Wno-error=specify-condition-expr`. Icarus 13.0 runs the same cell. The other forms do not appear in the three libraries. The standard has them, and models of memories and I/O cells use vectors, output variables and `inout`.

**What stays unsupported**, each until its milestone:
- a destination joined to other nets by bidirectional switches (`tran` and the like), `trireg` destinations, and delays on such nets: M5;
- `PATHPULSE$`, pulse styles and `showcancelled`: M2;
- SDF: M6;
- a variable named through an interface port, as a destination: it lives outside the cell, and the cell writes it directly, so there is no connection at which to delay it (section 4). It stays unsupported, with no milestone, until a person decides a reading.

## 2. The value of a destination

- **The rule.** For each bit of a destination net, take its drivers that are inside the cell instance: in the module that declares the path, or in its child instances. Resolve them together, with their strengths, as a net does.
  - This combined value is the functional value of the [scalar contract](specify-p1-proposal.md), section 3.
  - When it changes, the path selects the delay from its logic transition (Table 30-2). It publishes the value no earlier than the change, and filters pulses, as today.
  - The published value is one driver of the net. The drivers outside the cell are not delayed. The net's value is the resolution of all of them, and reads inside and outside the cell see it, as today.
- **Consequences:**
  - one driver inside the cell is today's case;
  - a three-state gate that turns off gives a transition to z, with the delay for 0z or 1z;
  - two three-state gates whose outputs swap give one transition of the combined value: no z or x between them;
  - a pull-up on an `inout` pad, or another driver of a bus, outside the cell is not delayed;
  - functional arrival is the time at which the combined value changes, so the larger of the path delay and the distributed delays applies, as today (30.6);
  - a cell nested in a cell applies its own paths; its published value is a driver inside the outer cell;
  - with no driver inside the cell, the path has nothing to delay.
- **Why this reading** (O12). 30.5.3 selects the delay for the transition of the output. When several drivers feed one bit, the output's transition is the transition of their combined value. Delaying each driver on its own would select 0z for one and z1 for the other, and could show an x or a z that the output never takes. The standard does not say which drivers a path delays, so this is a reading.

## 3. Vectors

- **`=>`** pairs the bits counted from the right end of each terminal, as an assignment does. slang already requires the two widths to be equal.
- **`*>`** connects every source bit with every destination bit (30.4.5). Several terminals in one statement split into pairs, as today (30.4.6).
- **Selects.**
  - A constant bit-select, part-select or indexed part-select names the bits.
  - A select that is not constant is an error. The syntax of 30.4.2 and A.7.3 names a constant range expression; slang accepts the form.
- **Selection, bit by bit** (30.5.3). Each destination bit selects its delay on its own:
  - among the paths to that bit, the active ones are those whose source changed most recently and whose conditions are on;
  - among them, the smallest delay for that bit's transition wins;
  - a path from a vector source counts a change of any of its bits, at the time of the latest one.
- **Edge-sensitive paths from a vector source.**
  - The edge is detected on the least significant bit (30.4.3): the rightmost bit of the terminal as written, so a select's rightmost bit.
  - Only that bit's changes are the path's source events. With no edge identifier, a change of every bit is.
  - A parallel edge-sensitive path whose destination is wider than one bit is an error: 30.4.3 allows only a scalar or a bit-select there. slang accepts the form.
- **Conditions, `ifnone` and data sources** work as for scalars. An `ifnone` group is the source and destination terminals as written.

## 4. `inout`, interface-port and variable terminals

- **An `inout` source** has as its events the changes of its net's value, whichever side drives them (O12).
- **An `inout` destination** follows section 2: the drivers inside the cell are delayed, the others are not.
- An `inout` may be the source of one path and the destination of another.
- **A terminal named through an interface port** (`p.data`, where `p` is a port of the cell whose type is an interface or one of its modports) names a net or a variable of the interface instance that the port is connected to. For a net, the drivers inside the cell are those written in the cell, through the port. The interface's own drivers, and those of other modules, are outside it. A variable of the interface as a destination stays unsupported (section 1).
- **A variable destination** (an `output` variable) is delayed where its value leaves the cell through the port.
  - The variable keeps its procedural meaning. After a blocking assignment, the code that reads the variable sees the new value at once (10.4.1). So reads inside the module, hierarchical references from outside, waveforms of the variable and VPI see the variable undelayed.
  - The outside of the port:
    - a net receives the delayed value as one driver, with strong strength, as a port connection from a variable drives it, and its other drivers are not delayed;
    - a variable receives it as a continuous assignment would write it.
  - A port with nothing connected has nothing to delay.
  - The standard does not say where a variable destination is delayed, so this is a reading (O12).

## 5. `ifnone` beside an unconditional edge-sensitive path, and paths declared twice

- **`ifnone`.** 30.4.4.4 forbids an `ifnone` path beside an unconditional simple path for the same terminals. It does not forbid one beside an unconditional edge-sensitive path.
  - An unconditional edge-sensitive path is not a state-dependent path. So it is not one of the paths whose conditions turn the `ifnone` path off.
  - With no conditional path for the same terminals, the `ifnone` path acts as an unconditional simple path (the third rule of 30.4.4.4). With some, it applies when all their conditions are 0, as today.
  - Example: `(posedge clk => q) = 3; ifnone (clk => q) = 5;`. A rising `clk` makes both paths active, and 3 is selected. A falling `clk` makes only the `ifnone` path active, and 5 is selected.
  - Today this combination is reported as unsupported.
- **A path declared twice** (slang warns, `-Wdup-timing-path`) is two paths. When both are active, the smallest delay wins (30.5.3). Today it is reported as unsupported.

## 6. Delays declared on nets

- **Where.** A delay on a net declaration (`wire #(r, f, z) n;`) applies to each bit of the net's value, after the net's drivers are resolved (28.16).
- **Which delay.** It is selected from the bit's transition from its current value, by Table 28-9: a transition to x takes the smallest delay; a transition to z takes the turn-off delay, or the smaller of two.
- **Pulses.** They are filtered as for the delay of a continuous assignment (10.3.3):
  - a new value equal to the pending value keeps it;
  - a new value equal to the current value cancels it;
  - any other value replaces it, with a new deadline.
- **Adding.**
  - The delay adds to the drivers' own delays: with `wire #5 n;` and `assign #3 n = a;`, `n` changes 8 after `a`.
  - The delay of a net declaration assignment (`wire #5 n = a;`) belongs to the assignment, not to the net, and is not added (10.3.3).
  - On a path destination, the path's published value is one of the net's drivers, and the net delay applies after it.
- **Strength.** A change of strength alone takes no delay, as for paths: the tables have no entry for it.
- **Vectors.** The delay applies bit by bit. 10.3.3 says that rise and fall delays are not applied to the individual bits when the delay belongs to a net declaration assignment. This implies that they are for a net delay.
- **Values.** min:typ:max follows `--mintypmax`. Specparams and parameters, rounding at the module's precision, and x, z or negative values follow the rules of the other delays.
- **`force` and `release`** follow the existing net-force model: a force takes effect at once, a pending delayed update continues, and a release reads the current delayed value.
- **Still unsupported:** `trireg` (charge decay, 28.16.2: M5), and nets joined by switches (M5). User-defined nettypes are not supported in kirimasim.
- **Ports** (amended 2026-12-06, during the implementation). A port between a net with a delay of its own and another net is a continuous assignment to it or from it (23.3.3), not a merge of the two: the other side keeps its own value. Joined both ways, as by a switch, they stay for M5: drivers that meet the net through a port (an output port coerced to `inout`, 23.3.3.2), an `inout` port of it and an `alias` of it are unsupported. So is a net of an unpacked type with a delay.
- The standard does not say how a net delay meets several drivers, pulses or strengths, so the rules above are readings (O13).

## 7. Diagnostics

- **New errors**, where slang accepts the form:
  - a parallel edge-sensitive path whose destination is wider than one bit (30.4.3);
  - a select in a path terminal that is not constant (30.4.2, A.7.3).
  - Whether slang accepts them by design is not confirmed. That is checked before any report to slang is drafted.
- **No longer unsupported:**
  - vector, select, `inout`, interface-port and variable terminals;
  - destinations of any net kind but `trireg`;
  - destinations with several drivers, three-state, MOS or UDP drivers, or drivers in child instances, including those that the code calls a missing or extra physical origin;
  - paths declared twice;
  - `ifnone` beside an unconditional edge-sensitive path;
  - nets with a delay, but those that section 6 keeps unsupported.
- **Kept:** passive connectivity at a destination (M5), the forms of conditions reported today, specify paths outside a module, and pulse controls (M2).

## 8. SIR and the kernel

- **SIR.**
  - **`module-path` rows**: one per pair of terminals as written. Each holds:
    - the source and destination ranges;
    - the connection, parallel or full;
    - the edge, and the bit on which it is detected;
    - the enable, condition and group;
    - the twelve delays;
    - the kind of destination, a net or a variable's port, and its private functional storage.
  - **`net-delay` rows**: the net and its three selected delays.
  - SIR v1's grammar is not frozen by these additions, as for the existing rows.
- **The verifier checks:**
  - parallel rows have equal widths;
  - ranges lie within their slots;
  - terminals belong to the instance;
  - the destination kinds;
  - an edge-sensitive parallel row has a one-bit destination;
  - a `net-delay` row's net is not a `trireg`, and is not joined by switches.
- **The kernel.**
  - For each destination bit, a private node of the strength network holds the drivers inside the cell. Its resolved value is the functional value. The path's state is kept per bit: the committed value, the pending value and the generation.
  - Each source bit keeps the time of its latest change, and whether that change matched the edge.
  - A net delay keeps a pending state per bit, between the resolution of the net and its public value.
  - The state belongs to the Context. The rules are in one place for both tiers. The VM and native code only transport values.
  - No public ABI changes. Designs without paths or net delays keep their fast paths and their PerfCount expectations.

## 9. Tests

- **A plain reference**, `tools/module_path_reference.py`. It takes timed source changes, the combined values of the drivers inside the cell, and the paths. From the clauses alone, and sharing no code with the kernel, it gives:
  - the bit-by-bit selection;
  - Table 30-2;
  - pulse filtering;
  - functional arrival;
  - net delays by Table 28-9.
- **A generated matrix**, `tools/gen_module_path_matrix.py`. Each case runs on `--tier=vm` and on `--tier=native`, and its expected output comes from the reference. It covers, as the plan says:
  - terminal form: scalar, vector, bit-select, part-select, indexed part-select;
  - connection: `=>` and `*>`;
  - edge: none, `posedge`, `negedge`, `edge`, with scalar and vector sources;
  - condition: none, `if` with 0, 1, x or z, and `ifnone`;
  - number of delays: 1, 2, 3, 6 and 12;
  - kind of driver: assignment, gate, three-state gate, MOS switch, combinational and sequential UDP, child instance, two drivers, procedure through an output variable;
  - destination: output net, `inout`, interface port, output variable connected to a net or to a variable.
- **A net-delay matrix:**
  - 1, 2 and 3 delays and min:typ:max;
  - all transitions;
  - pulses shorter than, equal to and longer than the delay;
  - drivers with their own delays, several drivers, vectors;
  - force and release.
- **Separate cases:**
  - an `inout` in both directions with a pull outside the cell;
  - the `ifnone` combination of section 5, and paths declared twice;
  - the two new errors;
  - waveforms and VPI of a variable destination;
  - a cell nested in a cell;
  - the forms kept unsupported.
- **gf180**, outside the repository as in M3a.
  - `dffrnq_1` and other cells run on both tiers, with the checks on.
  - With the checks off, their outputs match Icarus 13.0's, where Icarus runs the cell.
- **Existing expectations.** Some cases expect these forms to be reported as unsupported:
  - the `net_delay` entry of the unsupported matrix (`tools/gen_unsupported_matrix.py`);
  - the rejections of `tools/gen_specify_matrix.py`: `vector`, `select`, `output_variable`, `inout`, `multiple_internal_drivers`, `three_state_driver`, `mos_driver` and `external_driver`;
  - the unsupported `ifnone` case of `tools/gen_specify_edge_matrix.py`.
  - They change, in a commit of their own, to expect runs. The `passive` and pulse-control rejections stay.

## 10. Rows of UNSPECIFIED_BEHAVIOR

- **O12.** The readings of module paths of M1:
  - a destination's value is that of its drivers inside the cell, resolved together, and the path delays it as one driver (section 2);
  - `=>` pairs bits from the right end (section 3);
  - the edge of a vector source is detected on its rightmost bit, and only that bit's changes are the path's events (section 3);
  - an `inout` source's events are its net's changes, whoever drives them (section 4);
  - the drivers inside the cell, for an interface-port terminal, are those written in the cell (section 4);
  - a variable destination is delayed at its port (section 4);
  - beside an unconditional edge-sensitive path, an `ifnone` path ignores it (section 5);
  - a path declared twice is two paths (section 5).
- **O13.** Net delays: bit by bit after resolution, by Table 28-9, filtered as continuous assignments, added to the drivers' delays, and no delay for strength alone (section 6).

## 11. Approvals this proposal needs

1. **The scope**, and the forms kept unsupported until M2, M5 and M6 (sections 1 and 7).
2. **The value of a destination:** the drivers inside the cell, resolved, then delayed as one driver (section 2, O12).
3. **Vectors:** bit pairs from the right end, bit-by-bit selection, and the least significant bit for edges (section 3, O12).
4. **`inout`, interface-port and variable terminals:** the drivers written in the cell, and a variable delayed at its port (section 4, O12).
5. **`ifnone` beside an unconditional edge-sensitive path, and paths declared twice** (section 5, O12).
6. **The two new errors** (sections 3 and 7).
7. **Net delays** (section 6, O13).
8. **SIR, the kernel and the tests** (sections 8 and 9). The expectation changes come in a commit of their own.

## 12. Order of the work

Each step has its own tests, on both tiers:

1. Destinations with drivers inside the cell. The gf180 cells need this step.
2. Vectors and selects.
3. `inout` and interface-port terminals.
4. Variable destinations.
5. The `ifnone` combination, and paths declared twice.
6. Net delays.

## Not confirmed

- Whether slang accepts the two forms of section 7 by design.
- Whether the libraries that the PDKs' builds assemble use other forms.
- Icarus 13.0 runs vector paths, output variables, three-state and child-instance drivers. On 2026-12-05 it did not run four of the forms:
  - a bit-select terminal: it warns that it applies the path to the whole vector, and then rejects the widths;
  - `ifnone` beside an edge-sensitive path: it reports a syntax error;
  - a path through an interface port: it reports a syntax error in the port declarations;
  - net delays: it says that they are not supported. Icarus 14.0 (devel, `ca6b8d3`) says the same (2026-12-06).
  - For those forms, the expected values come from the clauses alone.
