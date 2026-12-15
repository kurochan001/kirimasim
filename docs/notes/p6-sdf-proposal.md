# P6 M6: SDF back-annotation

[日本語](p6-sdf-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-06. Base `1a5838e3`. Status: **approved on 2026-12-06** under the maintainer's standing approval of the recommended choices, all twelve items of section 15. This is the specification proposal for M6 of the [P6 timing plan](p6-timing-plan.md), whose item 2 put SDF back-annotation in P6's scope (approved 2026-12-05). The maintainer added IEEE 1497-2001, the SDF standard, to the private materials on 2026-12-06. M6 builds on M1 to M4 and on M7's writes ([M7 record](p6-vpi-delays-execution.md)). The sources are IEEE 1497-2001 and clause 32 of IEEE 1800-2023, with 30.5, 30.7, 31 and 28.16 for what the values mean; this text summarizes them and quotes neither. With it, SYSTEM_TASKS, SIR_SPEC, SCHEDULER_SPEC and UNSPECIFIED_BEHAVIOR (row O17) record the approved rules, each saying that they wait for M6's implementation.

## 1. What it adds

- **`$sdf_annotate`** (32.9) with its seven arguments (section 2).
- **A reader of SDF files** written in kirimasim, by IEEE 1497-2001 (section 3). No new dependency.
- **Annotation** (32.4 to 32.8) of:
  - module path delays and pulse limits: `IOPATH`, `COND`, `CONDELSE`, `PATHPULSE`, `PATHPULSEPERCENT` and `DEVICE` (section 6);
  - the limits of the timing checks of Table 32-2 (section 7);
  - interconnect delays: `PORT`, `NETDELAY` and `INTERCONNECT`, through a new mechanism of the kernel (section 8);
  - in `ABSOLUTE` and `INCREMENT` form, with the choice of minimum, typical or maximum and with scaling (section 4).
- **Warnings for data that cannot be annotated** (32.3), and a log file (section 10).

## 2. `$sdf_annotate`

- **`sdf_file`:** a string expression naming the file, read when the call runs.
- **`module_instance`:** the scope, a hierarchical reference to an instance (indices of instance arrays allowed). Absent: the instance whose module contains the call (32.9). The front checks the reference.
- **`config_file`:** kirimasim defines no configuration file. A call that names one (a string that is not empty) is a run-time error of the design (CLI.md 5), and nothing is annotated.
- **`log_file`:** the file of section 10. Empty or absent: no log.
- **`mtm_spec`:** `MAXIMUM`, `MINIMUM`, `TYPICAL` or `TOOL_CONTROL`, the default, which takes the choice of `--mintypmax` (CLI.md 2). Letter case does not count, as for SDF keywords. Any other string is a run-time error.
- **`scale_factors`:** three non-negative numbers `a:b:c`, by default `1.0:1.0:1.0`. **`scale_type`:** `FROM_MINIMUM`, `FROM_TYPICAL`, `FROM_MAXIMUM` or `FROM_MTM`, the default. Reading: with `FROM_MTM`, each member of a triple is multiplied by its own factor; with `FROM_MINIMUM`, `FROM_TYPICAL` or `FROM_MAXIMUM`, that member alone is the base of all three, multiplied by each factor; the member that `mtm_spec` selects is then used. A malformed string is a run-time error.
- **When:** a call annotates when it runs, at any time of the simulation, from either tier. Calls are processed in the order they run; each annotates over the values that earlier calls and the source left (32.6).

## 3. Reading the file

- **Lexical rules** (1497 3.2): white space, both kinds of comment, quoted strings, escaped characters in identifiers, an escaped hierarchy divider being part of a name. Keywords are matched without regard to letter case. Identifiers are matched with their case, as SystemVerilog names are (reading: the clauses read do not say).
- **The header** (1497 5.2): `SDFVERSION` is required, and the first of `1.0`, `2.0`, `2.1`, `3.0` and `4.0` found in its string is the version. kirimasim reads the syntax of Annex A for every version. `DIVIDER` sets the hierarchy divider, by default `.`. `TIMESCALE` sets the unit of every value, by default 1 ns. The other fields are read and do not change annotation.
- **Rules on the file itself are errors.** A file that cannot be opened, text that does not follow Annex A (for example a sign on a value whose syntax takes none, such as a `SETUP` limit), a file that mixes single numbers and triples (1497 5.4.1), and a `PATHPULSEPERCENT` value above 100 (1497 5.4.15) are run-time errors of the design. The whole file is read and checked before anything is annotated, so such a call changes nothing.
- **Data that does not fit the design gets a warning** (32.3): the item is not annotated and the rest goes on (section 10).
- **Ignored without a warning** (32.3): `TIMINGENV` and its contents. **Read, warned and not annotated:** `LABEL` (section 13) and the `RETAIN` part of an `IOPATH`, whose delays are annotated (Table 32-1 allows ignoring `RETAIN`). The optional quoted names of conditions (1497 5.4.8) are read and not used: kirimasim matches conditions by their expressions.

## 4. Cells and values

- **Cells** (1497 5.3) are processed in file order, and the items of each cell in their order (32.5).
- **`INSTANCE`** is a path from the scope, with the file's divider. Empty: the scope itself. `*`: every instance of the cell type at or below the scope. Reading: a path element names an instance or a generate block; an element of an instance array or of a generate loop is named with its index in escaped brackets (`u\[3\]`), and matches the element when no instance or block has that exact name.
- **`CELLTYPE`** names the module of a module instance, or the primitive of a gate instance (only `DEVICE` applies there). A located instance whose type differs is a run-time error (1497 5.3.2 says the annotator shall report an error). An instance that is not found gets a warning, and the cell is skipped.
- **Selecting and scaling:** the member of each triple that `mtm_spec` selects, scaled as section 2 says. An empty member, an empty value `()` and an empty delay value change nothing (1497 3.2.9); they are not zero.
- **Units:** a value times `TIMESCALE` is a time, rounded to the time precision of the module that holds the item, as a delay written there would be, and then expressed in ticks of the global precision. For an interconnect delay, the module is that of the load port's instance.
- **`ABSOLUTE`** replaces values and **`INCREMENT`** adds to them (1497 5.4.3, 5.4.4). A delay or pulse limit that would be negative becomes 0 (1497 5.4.3, 32.7); timing check limits follow section 7.

## 5. Delay values and pulse limits

- **The twelve transitions.** A list of 1, 2, 3, 6 or 12 delay values gives the twelve transition delays by Table 32-4, which is the table of 30.5.1, through the kernel function that M7's writes use. A list of 4 or 5 is read as 6, and of 7 to 11 as 12, with the missing values empty (1497 5.4.1). An empty value leaves its transition unchanged. Reading: a transition whose formula (a minimum or maximum) names an empty value also stays unchanged.
- **Pulse limits** (1497 5.4.2, 32.7):
  - one value: the delay; the reject and error limits are the percentages of `--pulse-reject` and `--pulse-error` (CLI.md 2) of the resulting delay;
  - two values: the delay, and one limit for both;
  - three values: the delay, the reject limit and the error limit; an empty one keeps its limit, so `((5) () ())` changes the delay alone. A limit kept as a percentage of the delay holds the time it has before the item (32.5: empty parentheses hold the current values), so the new delay does not move it (amended 2026-12-16, approved; [#246](https://github.com/kurochan001/kirimasim/issues/246)).
  - Under `INCREMENT`, given limits are added to the current ones (32.7). Limits are kept per transition as times, as M7's writes keep them.
- **An error limit below its reject limit** after the item: the item is not annotated, with a warning (the kernel's write refuses it, as for VPI).
- **A limit above its delay** acts as the delay (32.7); the run already does so, as a pulse is always narrower than the delay of the transition that ends it.

## 6. Module paths

- **`IOPATH in out`** annotates every path declaration of the cell instance with `in` among its inputs and `out` among its outputs, and within it only the rows whose source and destination bits are those named: a whole port, a bit `p[i]` or a part `p[i:j]`. This needs M7's path write to take a set of rows instead of a whole declaration.
- **Edges** (1497 5.4.6): an `IOPATH` with an edge on its input annotates only edge-sensitive paths of the same edge, `posedge` or `negedge`; the edges `01`, `10`, `0z`, `z1`, `1z` and `z0` match no path (warning). Without an edge it annotates every path between the ports, of any edge and any condition, `ifnone` included (32.4.1).
- **Conditions:** `COND` annotates only paths whose condition matches (section 9); `CONDELSE` annotates only `ifnone` paths (Table 32-1).
- **`PATHPULSE`** and **`PATHPULSEPERCENT`** (1497 5.4.14, 5.4.15, 32.7) set the reject and error limits of every transition of the paths between the two ports, or of every path of the cell instance when no ports are given, without changing delays. One value sets both. `PATHPULSE` values are times; `PATHPULSEPERCENT` values are percentages of each transition's delay, kept as percentages (M2's percent limits) until an `IOPATH` item changes the delay and leaves the limit empty (section 5).
- **`DEVICE`** (1497 5.4.13, Table 32-1): with a port, every path of the cell instance to that output; without, every path to every output. If no path reaches the port, the values go to the gate primitives that drive it, at any depth inside the cell; a gate takes the first three values, fewer being expanded by Table 28-9 (32.8), with inertial limits; given pulse limits get a warning. On a gate instance itself, its delays. This needs gate delays that the kernel can write (section 11).
- **No match** gets a warning naming the item.

## 7. Timing checks

- **Table 32-2:** `SETUP` and `HOLD` set `$setup` and `$hold` and the matching limit of `$setuphold`, the other limit keeping its value; `SETUPHOLD` sets all three; `RECOVERY`, `REMOVAL` and `RECREM` likewise for `$recovery`, `$removal` and `$recrem`; `SKEW` sets `$skew` and `$timeskew`; `BIDIRECTSKEW` sets both limits of `$fullskew`; `WIDTH` sets the limit of `$width`, the threshold keeping its value; `PERIOD` sets `$period`; `NOCHANGE` sets the two offsets of `$nochange`.
- **Ports by role, not position:** the first port of `SETUP`, `HOLD` and `SETUPHOLD` is the data event and the second the reference (1497 5.5.4 to 5.5.6), whereas `$setup` names data first and `$hold` and `$setuphold` the reference first. For `RECOVERY`, `REMOVAL`, `RECREM` and `NOCHANGE` the first is the reference (the asynchronous control or the control signal). For `SKEW` and `BIDIRECTSKEW` the first is the reference; reading: a negative `SKEW` value annotates the `$skew` and `$timeskew` checks whose reference is the second port, with the value's magnitude (1497 5.5.10).
- **Edges and conditions** (32.4.2, 1497 5.5.1, 5.5.2): for each event, an edge or condition that the SDF gives must match the check's, and one it omits matches anything. `posedge` and `negedge` match those keywords; `01`, `10`, `0z`, `z1`, `1z` and `z0` match an edge-control specifier with exactly that transition. `SCOND` and `CCOND` match the timestamp and timecheck conditions of `$setuphold` and `$recrem` (31.9.2).
- **Values** (1497 5.5.3): negative values are legal only in `SETUPHOLD`, `RECREM` and `NOCHANGE`. With `--negative-timing-checks=off`, a negative limit of `$setuphold` or `$recrem` becomes 0 with O11's warning, at the item's position. A negative end offset of `$nochange` stays unsupported (M3): the item gets a warning and is not annotated.
- **With `--negative-timing-checks=on`**, an annotated limit of a check that O14 joined solves O14 again for that instance. The solve moves to the kernel, so that the start of the run and each annotation use one function; the front only groups the checks. A delayed signal's change already scheduled keeps its time. VPI's refusal of writes to such checks (M7) is lifted through the same function.
- **When a new limit counts** is as for M7's writes: an evaluation uses the limits in force when it happens.

## 8. Interconnect delays

- **Load points.** In a design that calls `$sdf_annotate`, each bit of each input port of a module instance whose inside has no driver on the port's net becomes a load point: the inside net is not merged with the outside one, and a relay publishes the outside value inside, with its strength, with no delay until an annotation gives one. Designs without the call are unchanged. An input port with drivers inside keeps its merge, and an annotation to it gets a warning.
- **Delays** of a load point are those of a path: twelve transitions with their pulse limits (32.4.4), filled in by section 5.
- **`PORT p`** (1497 5.4.10) gives the delay from every source of the net to the load `p`. **`NETDELAY n`** (1497 5.4.12) gives it to every load point on net `n`, or to the port `n`. **`INTERCONNECT s l`** (1497 5.4.11) gives the delay from the source port `s`, an output or inout port, to the load `l`. If `s` is not found or not on `l`'s net, the delay is annotated as a `PORT` delay, with a warning (32.4.4).
- **Several sources.** On a net with more than one source, a load point whose sources have different delays resolves the sources itself: each source port's contribution reaches the load after its own delay, and the load resolves them. A `PORT` after an `INTERCONNECT` to the same load replaces every source's delay; an `INTERCONNECT` after a `PORT` replaces only its source's (32.5).
- **Hierarchy** (32.4.4): reads inside the load's instance see the delayed value, and reads outside see the undelayed one. A load point nested inside an annotated one inherits its delay; once annotated itself, its delay counts from the source, not from the outer load. A source port stands for the drivers that reach the net through it, at any depth.
- **Outside M6:** `inout` ports as loads, and input ports with drivers inside: an annotation to them gets a warning.

## 9. Matching conditions

- 32.4.1 asks that names and conditions match, and 1497 5.4.7 asks for an exact match of the conditions' text when the model uses SDF's syntax, as SystemVerilog does. Reading: two conditions match when their expressions are the same operators in the same structure, over the same signals and bits, with constants of equal value; white space, redundant parentheses and the spelling of a constant (`1`, `b1`, `1'b1`) do not count. Logically equivalent conditions written differently do not match: `A` and `A == 1'b1` are different conditions, and the item gets a warning.
- Signals in an SDF condition are ports or nets of the cell instance, scalar or one bit.
- For this, the front writes each path and check condition into SIR as an expression tree (section 11), next to the code that evaluates it.

## 10. Messages and the log file

- **Errors** end the run with code 2 as run-time errors of the design (CLI.md 5), with the SDF file's position: `<sdf file>:<line>:<column>: error: <text> [<hierarchical name of the call's scope> @ <time>]`.
- **Warnings** have the same form with `warning:`, one for each item not annotated, naming the item and the reason. The run goes on.
- **The log file** (32.9) gets one line for each value annotated (the item's position, the object in the design and the new values in ticks) and each warning. Its form is kirimasim's, set in SYSTEM_TASKS.

## 11. SIR, the kernel, the VM and the native tier

- **Front.** A design that calls `$sdf_annotate` turns reflection on, so that M7's path declaration and check rows exist. Conditions gain an expression tree in SIR (new optional fields of the path declaration and check rows). Gates that drive a module output, in such a design, take their delays from a table the kernel can write, instead of constants. Load points of section 8 are lowered as private nets with relays, as M1 lowers delayed nets.
- **Kernel.** The SDF reader (a file model, errors as values, no exceptions); the annotator (scope, cells, matching, conversions); and the writes, each one place shared with VPI: M7's path write, extended to a set of rows and to increments; M7's check write; a new gate delay write; a new load point write; and O14's solve, moved here.
- **VM and native tier.** `$sdf_annotate` is a system task that calls the kernel's annotator from either tier.
- **SIR v1.** New fields are optional, so the format and the contract's digest stay for designs without `$sdf_annotate`. SIR_SPEC and the contract gain them.

## 12. Tests

- **Reader:** unit tests for each rule of section 3, and a fuzz target for the nightly fuzzing.
- **A plain reference annotator** in Python (`tools/sdf_reference.py`) that reads a file and gives the expected delays and limits, which `module_path_reference` and `timing_check_reference` then run.
- **Matrices** by generators:
  - SDF constructs against the forms of M1 to M4: path forms (parallel, full, edge-sensitive, conditional beside `ifnone`, vector bits), every check kind with edges and conditions, negative limits with the option off and on, pulse limits;
  - × `ABSOLUTE` and `INCREMENT` × counts of values × empty values × `mtm_spec` and scaling × `TIMESCALE` against module precisions;
  - the scope argument, `INSTANCE *`, the order of items and of calls, calls during the run;
  - interconnect: one and several sources, `PORT` and `INTERCONNECT` in both orders, loads up and down the hierarchy and nested;
  - each error and each warning.
- **Icarus 13.0** for what it supports: a probe of 2026-12-06 shows that it annotates `IOPATH` and warns that `TIMINGCHECK` is not supported. The other forms are compared with the reference only.
- Mutants for each rule. Exit: the matrices pass on both tiers.

## 13. Outside M6

- **`LABEL`** (32.4.3): specparams that SDF changes, and every expression that uses them evaluated again, procedural delays included. The plan made it a separate decision; it gets a warning per item.
- `RETAIN` (warned, section 3), `config_file` (an error, section 2), the quoted names of conditions.
- `inout` loads and input ports with drivers inside (section 8); interconnect delays to primitive pins, which 32.4.4 excludes.
- Options that loosen the file rules of section 3. None is proposed.

## 14. Steps

1. The reader; `$sdf_annotate` and its arguments; scopes and cells; `IOPATH`, `COND`, `CONDELSE`, `PATHPULSE` and `PATHPULSEPERCENT`; `ABSOLUTE` and `INCREMENT`; selection and scaling; warnings and the log; condition trees in SIR.
2. Timing checks, with O11 at annotation and O14's solve moved to the kernel.
3. `DEVICE`, gate delays included.
4. Load points: `PORT`, `NETDELAY`, and `INTERCONNECT` on nets with one source, through the hierarchy.
5. `INTERCONNECT` with several sources; the Icarus comparison, the execution record and M6's end.

## 15. Approvals this proposal needs

1. **`$sdf_annotate` and its arguments**, `config_file` an error, and the reading of `scale_type` (section 2).
2. **The reader, and file rules as errors before annotation** (section 3).
3. **Warnings for data that does not fit the design; `TIMINGENV` ignored; `LABEL` and `RETAIN` warned** (section 3).
4. **Instances, cell types and the names of array elements** (section 4).
5. **Units, rounding, and negative results as 0** (section 4).
6. **Delay values, empty values, and pulse limits** (section 5).
7. **Module paths: rows by bits, edges, `CONDELSE`, `PATHPULSE`, `DEVICE` with gates** (section 6).
8. **Timing checks: Table 32-2 by role, edges and conditions, negative limits, O14 in the kernel, and VPI's refusal lifted** (section 7).
9. **Interconnect delays through load points** (section 8).
10. **Condition matching by structure** (section 9).
11. **Messages and the log file** (section 10).
12. **SIR, kernel, tests, steps, and the row O17 of UNSPECIFIED_BEHAVIOR** (sections 11, 12 and 14).

## Not confirmed

- Whether IEEE 1497-2001 makes identifiers case-sensitive: the clauses read for this proposal do not say.
- What an SDF file from an open flow holds for sg13g2: which constructs, whether conditions are written as the cell models write them, and whether values are triples. M8's proposal looks at this.
- How Icarus 13.0 annotates `COND`, `CONDELSE`, `PATHPULSE`, `DEVICE` and interconnect delays: probes in step 1.
- How other tools read `scale_type`.
