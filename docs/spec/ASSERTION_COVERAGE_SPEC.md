# ASSERTION_COVERAGE_SPEC: assertions and coverage

[日本語](ASSERTION_COVERAGE_SPEC.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** Immediate assertions and concurrent assertions are different
execution features; use the [current support
inventory](../P1_SUPPORT.md#system-tasks-functions-and-methods) to identify the
implemented subset.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

P2 introduced the first procedural sampled-value functions. [P5](../notes/p5-exit.md) added single-clock concurrent assertions and functional coverage. [P12](../notes/p12-code-coverage-plan.md) added line, branch and toggle coverage in 0.6.2. Expression and FSM coverage remain planned.

## Assertion operators and when they are evaluated

### Procedural sampled-value functions in P2

IEEE 1800-2023 16.5.1 and 16.9.3 define the sample and the comparison. The first subset accepts packed integral static variables and nets, constant selections, integral constants, and pure built-in integral operators over these operands. It supports declaration initializers that are elaboration-time constants. Other operand forms receive a positioned diagnostic.

- `$sampled(e)` evaluates the expression from the sampled values of its operands. At time zero a static variable contributes its declaration initializer if present, otherwise its type default. A net contributes its type default. At each later simulation time all operands come from the Preponed sample. Further Active, NBA or Reactive iterations at that time read the same sample. This function needs no clock.
- `$stable(e)` and `$changed(e)` compare that sample with the sample at the most recent **strictly earlier simulation time** with a qualifying clock edge. Before such an edge exists they compare with the default sampled expression. Compare all bits including X and Z. The results are complementary one-bit values. Repeated edges at one simulation time contribute one history sample. History advances even when control flow skips every call at an edge.
- `$past(e, n)`, with `n` from 1 to 1024 and 1 when left out, gives the sample `n` qualifying edges back, counted as the history of `$stable` is; before `n` edges it gives the default sampled expression. Its clock is its fourth argument when given, otherwise the property's clock or the inferred procedural clock. The third argument, when present, adds a gating condition to this clock (16.9.3, first part of P16 M1).
- The first history clocks are a single posedge or negedge on a statically bound one-bit signal, given explicitly or inferred from the enclosing procedural event control under 16.14.6. History belongs to the elaborated signal and clock bindings in their instance. The first part of P16 M1 permits `iff` on that single history edge. Both the `iff` condition and the gate use pure integral expressions over static packed values. Different gating conditions must have independent histories. This addition leaves the clocks of concurrent properties themselves unchanged.

The draft SIR records each sampled input's instance, source declaration and fixed packed range, typed default sample, and internal current-sample slot. A clocked input additionally records the clock range, edge and internal previous-sample slot, and, for `$past` of more than one edge, the internal slots of the earlier samples, newest first; each qualifying edge shifts them by one. The verifier checks source and destination bounds, types, clock width, and ownership of the internal destinations. Format 1 preserves the records through readback. The scheduler owns sampling and history. Expressions use their ordinary typed value operations on these samples.

### Module-scope single-clock properties

For the first concurrent subset, accept a module-scope `assert property` or `cover property` clocked on one statically bound one-bit positive edge. Accept a Boolean sequence, an overlapped implication between Boolean sequences (including a right-associated chain), and one non-overlapped implication between Boolean sequences. A Boolean sequence matches if its four-state expression is true. Preserve ordinary expression widths and signedness, comparisons, `inside`, `$isunknown` and `$onehot0`. Diagnose other temporal forms at their source position. IEEE 1800-2023 16.5.1, 16.7, 16.12.2 and 16.12.7. The next section extends this subset.

At each recognized clock event, start an attempt. Use the Preponed sample for each property operand. Resolve the attempt in Observed. With `|->`, a matched antecedent starts the consequent on the same clock event. With `|=>`, it starts on the following clock event. An unmatched antecedent succeeds vacuously. Keep each pending attempt independent. Account separately for attempts, nonvacuous successes, vacuous successes, failures, disabled attempts and attempts still open at the end of a run. IEEE 1800-2023 16.12.7, 16.14.1, 16.14.3 and 16.14.8.

An optional `disable iff` reads current values, including NBA updates. A true condition at the start in Observed or at any time through completion disables that attempt. A pulse between clock events cancels an open consequent even if the condition has returned to false by the next clock. A disabled attempt performs no action. IEEE 1800-2023 16.12 and 16.15.

Schedule each selected action once in Reactive. Its ordinary variable reads see current values. Assertion failures execute the supplied fail action, or use the standard default error report. By default, successful assert and cover evaluations execute their supplied pass action, including vacuous successes. The separate counts retain the distinction when an assertion action control task suppresses an action. IEEE 1800-2023 16.14.1, 16.14.3 and 20.11.

### Sequences and properties (P5.4, approved 2026-12-05)

The [P5.4 proposal](../notes/p5-sva-proposal.md) extends the subset above, under the maintainer's standing approval of recommended options for P5. A concurrent assertion at module scope of a module, interface or program may be `assert`, `assume` (checked as an assertion, 16.14.2), `cover property`, `cover sequence` or `restrict` (accepted and not checked, 16.14.4). Its clock is a single posedge of a statically bound one-bit signal, written at the top of the property, inside a named property, or taken from the scope's `default clocking` (14.12); `default disable iff` applies when the property has none (16.15). P16 M1 and M5 extend the clocks (below).

- **Sequences (16.7 to 16.9):** Booleans; `##n`, `##[m:n]`, `##[m:$]` and a leading delay; `[*n]`, `[*m:n]`, `[*]`, `[+]` of a Boolean or a sequence; `[->m:n]` and `[=m:n]` of a Boolean; `and`, `or`, `intersect`, `within`, `throughout` and `first_match`; named sequences with arguments.
- **Properties (16.12):** a sequence (weak in `assert` and `assume`, strong in `cover`, 16.12.2), `strong`, `weak`, `not`, `and`, `or`, `implies`, `iff`, `|->`, `|=>`, `#-#`, `#=#`, `if`/`else`, `case` (items matched with `===`, 16.12.16), `nexttime`, `s_nexttime`, `always`, `s_always`, `eventually`, `s_eventually`, `until`, `s_until`, `until_with`, `s_until_with`, `sync_accept_on`, `sync_reject_on`, and named properties with arguments.
- **Sampled-value functions in a property (16.9.3)** count on the property's clock: `$sampled`, `$rose`, `$fell`, `$stable`, `$changed` and `$past(e, n)` (above). A sampled-value function given its own clock keeps the history of that clock.
- **Calls in Boolean operands (16.5.1, 16.6, 20.9).** A property can use `$countones` and `$countbits` and call an automatic function of integral inputs with an integral result. This subset covers functions that compute from their inputs and constants without side effects. Arguments use the same sampled reads as the surrounding expression. Evaluate the function on those arguments when the attempt tests the operand. Unary operators that only read their operand preserve these bindings. `$time` and `$stime` are called in the same way, when the attempt tests the operand, and give the time of that step in the unit of the scope that holds them; beside a function of the next global tick, whose step comes later, they are diagnosed (#355). This does not extend the operands of procedural sampled-value functions.
- **Indexed samples (16.5.1, 16.9.3).** A concurrent predicate can select a bit of a packed integral signal or an integral element of a static fixed-size unpacked array using run-time indices. Sample both the array and every index at the same time, including when reading an earlier value with `$past`. Apply the usual bounds and unknown-index rules to those samples. A constant array declaration initializer supplies the default sample in declaration order.
- **Sampled operands (16.5.1; amended 2026-12-27, approved under the maintainer's standing approval).** The operands of a property and of the sampled-value functions, wherever these are called, may also be:
  - an element of a queue, a dynamic array or an associative array of integral elements in static storage, also one that is a member of a structure, and what `size`, `num`, `exists`, `$size`, `$left`, `$right`, `$low`, `$high` and `$increment` say of one. The sample is a copy of the whole container, so the index, the key and the size are those of one instant; a copy is made in each time slot. The default sample holds the elements of a constant declaration initializer; an associative array with an initializer is diagnosed;
  - a selection by an index that is known only at run time, sampled itself;
  - a `real`, `realtime` or `shortreal` value (added 2026-12-28 under the maintainer's standing approval, #465): a variable, a net of a user-defined nettype, an element of a fixed-size array or a member of a structure of these, a literal, `$realtime` in a property, and what the operators, the conversions of 20.5 and the functions of 20.8 make of them. `$stable` and `$changed` compare two such samples with `==`; `$rose` and `$fell` take none, as a real has no least significant bit;
  - a call of a function whose inputs and result are integral or real and that is automatic or preserves no state information (16.6). A static function preserves none when every path through it writes each bit of its variables, its result included, before it reads that bit, and it does not call itself. The predicate calls a copy of it whose variables are automatic, so the static ones keep the values that other calls gave them; a function that may keep a value between calls is diagnosed. The arguments are samples. Its body may read integral static variables and containers of them, and reads them as they are when it runs, in the Observed region for a property (L27); it writes nothing but its own variables. A function imported with `pure` (35.5.2) may be called in the predicate itself, with integral and real arguments that are single values (added 2026-12-28 under the maintainer's standing approval, #466); an import without `pure`, and one that a function of the design calls, is diagnosed;
  - a `const'` cast, which gives the current value of its operand, also inside `$past` (#435). In a property it is read when the attempt tests the operand; in an assertion that a procedure starts it is the value kept at the start (16.14.6.1);
  - an automatic variable of a procedure, as it is now, also inside `$past`;
  - `triggered` or `matched` of a sequence inside `$sampled`, which is the current value (16.13.6). A past value of one is diagnosed.
  The gate of a history (the third argument of `$past`) and its `iff` keep the smaller set above.
- **Local variables (16.10, slice 2):** declared in named sequences and properties, of integral types or of `real`, `realtime` or `shortreal` (amended 2026-12-28 under the maintainer's standing approval, #465), with or without a declaration assignment, and `local input` formal arguments. Match items assign them with `v = e`, an operator assignment, or an increment or decrement, in the order of the list, at the end of the sequence they are attached to, as a whole or a part that constant selects name, which leaves its other bits (A.10, note 51; amended 2026-12-27, #248); Booleans, later items and calls read them. Declaration assignments and local arguments are rewritten as F.4.3 says: in a named sequence, `(1, v = e) ##0 r`, with `or 1[*0]` when `r` admits an empty match; in a named property, pushed down into a sequence property, the antecedent of `|->`, the antecedent of `|=>` when it admits no empty match, an `if`/`else` (as `(1, v = e) |-> if ...`), and the operands of `not`, `and` and `or`. Values flow through the operators as F.5.4 says, and a named instance's own locals are scoped to it (F.5.5).
- **Calls in match items (16.11):** void functions, tasks that cannot wait and system tasks, with input arguments, which use Preponed samples except for locals and `$time` and `$stime`, and `ref` arguments, which are the variables themselves (added 2026-12-28 under the maintainer's standing approval). Each call runs in Reactive, before the actions of that clock event, once for each point at which a thread of an attempt reaches it with a distinct valuation of the locals (L9).
- **Sequence methods (16.13.6):** `triggered` and `matched` of a named sequence instance on the property's clock, read in a Boolean. Each such sequence has a detector, started at every clock event of the clock whatever `disable iff` and the assertion controls say: `triggered` is whether it matched nonempty at this event, `matched` whether it did at the previous one (F.6.1 with one clock). The sequence of a detector may have locals and may read other methods; it holds no calls. A method of an instance that takes a local variable of the property as an entire actual argument, read as a whole Boolean of a sequence (alone, or repeated with `[*]`), lets the locals that flow out of the instance's end flow out of the method: its thread forks into one for each distinct valuation of those locals among the matches that end at this event (`triggered`) or ended at the previous one (`matched`), and each replaces the values the locals had before. Read inside a larger Boolean, the method gives only whether there was a match (16.10; amended 2026-12-15, #191).
- Diagnosed at their place: `ref` arguments of calls, locals of other types, items that assign a variable that is no local, calls in a detector's sequence, and more than 64 locals and methods in one property. Assertions inside procedures came with P16 M3, and asynchronous aborts, recursive properties and `output` and `inout` local arguments with P16 M6 (below).

**The engine.** Each property has one set of attempts in the kernel. An attempt is a residual property, what remains to be shown from the next clock event, and each clock event in Observed rewrites every live residual with the sampled values of that event: a sequence by its derivative, a property by progression, with the rules of 16.9, 16.12 and Annex F. Residuals are nodes of one graph per property, made unique by their structure, so attempts that reach the same residual share it and each Boolean is evaluated at most once per clock event. A residual that becomes true succeeds, one that becomes false fails, and the others stay pending. A sequence residual that could not match even with every later Boolean true and each `first_match` taken as its operand is no match from that event (L7): so `(a ##1 b) intersect c[*3]` fails at its first event. Such a judgment never ends an attempt that some continuation of the trace would let match; a residual that only contradictory later Booleans or `first_match` rule out stays pending until the values rule it out; attempts that resolve at one event take their actions in Reactive in the order they started. In `cover sequence` each match of each attempt counts and runs the pass action (16.14.3), with its multiplicity (UNSPECIFIED_BEHAVIOR L18): the derivative of a `cover sequence` attempt is a weighted sum of residuals, each with the number of ways it is reached, and the number of matches at an event is the sum of the weights of the residuals that match. A property whose residuals pass 65,536 nodes, or an attempt of `cover sequence` with more than 65,536 matches at one clock event, ends the run with the design error `kirima-assert-limit`, which names the property (amended 2026-12-15, #190).

**Vacuity (16.14.8).** An attempt is decided when its truth is, and is nonvacuous by the rules a) to ae) of 16.14.8 evaluated with what is known at that clock event: a part still pending neither holds nor fails, a part not yet begun is vacuous, and a sequence is nonvacuous whether or not it has ended (UNSPECIFIED_BEHAVIOR L7). A vacuous success is counted as such and runs the pass action.

**Strength at the end.** Attempts still pending when the run ends are counted as pending, whatever their strength, and handled by `--assert-incomplete` (L4).

**Locals in the engine.** A residual is closed with a context, the values of the locals assigned so far; a program part not yet begun stays code, closed when it begins. Contexts are interned, so residuals still share by structure. An `or` whose operands assign different locals masks each to what flows out of both; `intersect`, `and` and `within` join the two contexts as F.5.4 says. A property attempt starts its consequent once for each distinct context of its antecedent's matches. Calls are gathered per attempt at each event.

**Testing.** tools/gen_sva_operator_matrix.py generates the operator matrix, checked against tools/sva_oracle.py, an evaluator written from Annex F independently of the engine (TEST_SUITE, "Sampling by people", rules of generators). tools/gen_sva_local_matrix.py generates the matrix of slice 2 (where a local is assigned × how it is written and read × the declaration that holds the clock), against the same oracle with locals, calls and detectors. tools/gen_sva_multiclock_matrix.py generates that of several clocks: the operator between the clocks × the form of the clocks × clocks that tick apart or together. The oracle takes the instants as its clock events, after the rewriting of F.5.1.


### Omitting concurrent checks

With `--no-concurrent-assertions` the front end still parses and elaborates the
source. It omits `assert property`, `assume property`, `cover property` and
`cover sequence`, including their actions, from executable processes, assertion
sites, coverage points and the VPI statement model. Count each omitted site
at lowering, including each instance, regardless of clock ticks. Assertion
control cannot enable these sites. Keep immediate and deferred immediate
assertions, blocking `expect` statements and independent sampled-value calls.

### Assertion control (P5.4, approved 2026-12-05)

The system tasks of 20.11, slice 3 of the [P5.4 proposal](../notes/p5-sva-proposal.md).

- **Sites.** Each immediate assertion (`assert`, `assume` or `cover`, simple, `#0` or `final`), each concurrent assertion at module scope (`assert`, `assume`, `cover property`, `cover sequence`) and each `unique`, `unique0` or `priority` `if` or `case` is a site. A site has its assertion type of Table 20-6 (concurrent 1, simple immediate 2, `#0` 4, `final` 8, `unique` 32, `unique0` 64, `priority` 128), its directive type of Table 20-7 (assert 1, cover 2, assume 4; none for a violation report), and its place: the innermost module instance, generate block or named block of the dump table (WAVEFORM 2) that holds it. A site in a class or package has no place. `restrict` is no site, as it is not checked. An `expect` (16.17) has the type Expect (16) and no directive (P16 M3, below).
- **State.** A site starts on, with its pass action enabled for nonvacuous and for vacuous successes, its fail action enabled, and unlocked.
- **The tasks.** `$assertcontrol(control_type[, assertion_type[, directive_type[, levels[, list]]]])`, with the defaults 255, 7 and 0, and the nine tasks that 20.11 defines through it (`$asserton`, `$assertoff` and `$assertkill` with assertion type 15; the six action tasks with 31). The four values are read when the task runs. A value with x or z bits, a negative value or a control_type outside 1 to 11 makes the call do nothing, with a warning at the call (L8).
- **Which sites a call reaches.** Those whose type is in assertion_type and, for assertions, whose directive is in directive_type (violation reports are selected by type alone), at a place the call names: without a list, the top scopes taken with levels, and every site without a place; with a list, each scope named, taken with levels, and each assertion named by its label. Levels count as `$dumpvars` counts them (WAVEFORM 4): the scope is level 1, each module instance below adds one, other scopes go with their module, and 0 takes every level. A list item that is no module instance, generate block, named block or assertion label is diagnosed as unsupported.
- **What a call does** to each site it reaches, unless the site is locked, which only Unlock changes: Lock (1) and Unlock (2); On (3) and Off (4); Kill (5), which turns the site off and also ends its concurrent attempts still pending, counted as disabled (`assertion.disabled`), and drops its queued reports that have not matured, of a deferred assertion or a violation; PassOn (6) and PassOff (7) both pass actions; FailOn (8) and FailOff (9) the fail action, the default `$error` included; NonvacuousOn (10) the pass action of nonvacuous successes; VacuousOff (11) that of vacuous ones. Control types 6 to 11 do not change violation reports.
- **When a site reads its state** (L8). An immediate assertion reads it each time it runs: off, it evaluates nothing; on, it evaluates its expression and takes an action only if enabled, a success being nonvacuous. A deferred assertion queues only the action that its state then enables; a report already queued is not changed by later action tasks. A concurrent assertion that is off starts no attempt at a clock event, and its pending attempts go on; the action of a decided attempt is scheduled only if the state of its site when the attempt started enables it, so the action tasks reach only the attempts that start after them (20.11: an assertion already executing is not affected; amended 2026-12-15, #194). A violation report is queued only if its site is on.
- **Counts.** The counts of `--stats=json` are unchanged by the action tasks; an attempt not started is not counted. The result file counts only the `$error` calls that ran (CLI.md 2.8), so a default `$error` turned off by FailOff is not counted.
- **VPI:** the callbacks of Table 20-8 come from the same controls ([VPI_SPEC](VPI_SPEC.md#callbacks-and-controls-of-assertions), 2026-12-24).

**Testing.** tools/gen_assertion_control_matrix.py generates the matrix (kind of site × scenario of calls, at four places of a hierarchy), whose expected counts and reports come from a model of 20.11 in the generator.

## The coverage model

### First covergroup slice (IEEE 1800-2023, clause 19)

Each constructed covergroup instance has its own bin counters. This slice supports module, interface and embedded class covergroups, integral coverpoints with explicit single bins and bin arrays for constant values or ranges, and a cross of two coverpoints. An instance starts enabled. A call to `stop()` suspends sampling and `start()` resumes with the accumulated counts. A call to `sample()` or an occurrence of the declared sampling event supplies one sample. A formal input of `with function sample` takes its value for that call. A false or unknown `iff` condition suppresses the affected point or cross. Each matching regular bin receives one hit. A cross counts the combinations of matching component bins only when its own condition admits the sample. The scheduler records event-based sampling as an observation of the expression inputs and clock. Both execution tiers use the same counters in the simulation Context.

For `option.per_instance=1` and the default `type_option.merge_instances=0`, the covered bin count at a point or cross is the number of regular bins whose hit count has reached its own `option.at_least`. Its total is the number of regular bins. For nonzero totals, the percentage is 100 times the covered count divided by the total. A group's instance percentage is the average of its contributing point and cross percentages weighted by their `option.weight`. The optional two integer result arguments of point and cross `get_inst_coverage` receive the covered and total bin counts. This slice covers bins that each contain a value, nonempty points, and positive total weight. Type-wide aggregation, additional bin forms, assertion cover and zero-denominator cases have separate rule tables.

For an instance with default or explicit zero `type_option.strobe`, each matching clock transition samples the values at that transition (IEEE 1800-2023 clauses 19.3 and 19.7). Two transitions in the same time slot can supply two distinct samples. Registration starts at construction, using the current clock as its initial level. An instance records no hits while stopped. The clock still follows changes so that resuming starts with its actual level. The first clocked subset takes one unguarded positive or negative edge of a one-bit static signal or instance property. Integral coverpoint inputs up to 64 bits and one-bit guards can name static signals or properties of the captured receiver. The kernel treats these signal inputs as observed for the duration of the registration, including when native process fusion is enabled.

### Ignored and illegal integral values

Remove values declared with `ignore_bins` and `illegal_bins` after distributing values among the regular bins (IEEE 1800-2023 19.5.5 and 19.5.6). Empty bins contribute neither to the denominator nor to a cross. A point declaring only exclusion bins starts with its automatic bins. On an enabled sample with a true point guard, an illegal value takes precedence over ignored and regular values. kirimasim reports a design runtime error (exit code 2) naming the first matching illegal bin in declaration order. The group does not commit counters for that sample.

A point or cross with zero bins is excluded from the parent’s weighted mean. Its own count is 0/0 and its percentage is 100% if its weight is zero, otherwise 0%. A constructed group with no contributing items or with total contributing weight zero follows the same rule and returns counts of 0/0 (19.11). An individual group uses its instance weight. A merged item uses its type weight. A merged group with the default type weight returns 0% when no items contribute.

### Integral wildcard value bins

For a `wildcard bins` value pattern, each X, Z or ? represents a choice of 0 or 1 at that position (IEEE 1800-2023 19.5.4). A sample containing any X or Z misses that wildcard bin, including an unknown at a wildcard position. When several patterns in one named bin match a sample, increment it once. Distinct matching bins each receive a hit.

An unsized bin array creates one bin per distinct expanded value. For a fixed-size bin array, partition the expanded value list using the existing distribution rule. A single wildcard bin need not enumerate its values. The existing limit of 65,536 materialized members applies to expanded bin arrays. Event sampling, explicit `sample()`, `iff`, crosses and saved SIR use the same matching rules.

### Automatic integral bins

For a coverpoint without explicit bins, create one regular bin per enumerator of an enumeration whose values are all known. The declaration order determines their bin ordinals. Other integral points use the smaller of the number of representable two-state values and `option.auto_bin_max` (default 64). Use the enclosing group's setting unless the point overrides it. Divide the values in ascending numerical order into consecutive bins of equal size, with the remainder in the last bin. An integral sample containing X or Z contributes no automatic bin hit. Both explicit and clocked samples use this same set of bins. Kirimasim supports up to 65,536 automatic bins in one point. IEEE 1800-2023 clauses 19.5.3 and 19.7.

### Bin forms of P5.5 (approved 2026-12-05)

These rules hold on both tiers, for `sample()` and for a sampling event, from source and from saved SIR (IEEE 1800-2023 19.5).

- **`with` and set expressions.** A `with` clause keeps, in order and with repeats, the values of its range list for which its expression is true with `item` bound to the value; with the coverpoint's name in place of the list it takes every value of the point's type (19.5.1.1). A set expression gives the elements of its array as a value list (19.5.1.2), each read as "Value resolution of bins" says. The values are then distributed as a value list is. kirimasim evaluates both at elaboration if they are constant, and at the construction if they read arguments or instance constants ("Bins that read values of the run"; amended 2026-12-28); a `with` clause takes at most 65,536 candidate values.
- **`iff` on a bin.** A bin's condition is read at the sample; when it is false or unknown the bin keeps its count, and an illegal bin raises no error. `ignore_bins` with `iff` is diagnosed.
- **Values with x or z.** In a bin of a four-state point that is not a wildcard bin, a value written with x or z bits matches only a sample with the same bits, by case equality (19.5.4; UNSPECIFIED_BEHAVIOR L12). It is removed from a bin only by the same value in `ignore_bins` or `illegal_bins`. On a two-state point such a value, and on any point a range with an x or z bound, takes no part ("Value resolution of bins").
- **Default bins.** `bins b = default` counts a sample whose value is known and lies outside every value that the point's other bins declare: its regular bins before exclusion, its `ignore_bins` and its `illegal_bins` (19.5.1). `bins b[] = default` has one bin per such value of the point's type, in increasing order, and `bins b[N] = default` distributes those values as a fixed-size array does; at most 65,536 values. `illegal_bins b = default` makes such a value a run-time error, as an illegal value is. Default bins stay outside the point's coverage and its crosses, and the coverage file lists them. A point with a default bin has no automatic bins.
- **Transition bins.** A transition bin counts a sample at which a sequence of the point's samples, from that sample or an earlier one, matches one of its alternatives (19.5.2). Items joined by `=>` take consecutive samples. `[*m:n]` takes m to n consecutive samples in its item. `[->m:n]` takes m to n samples in its item, each after any number of samples outside it, and the next item follows the last one at once. `[=m:n]` also allows samples outside its item after the last one. A bin counts at most once per sample, also when sequences overlap, and at each sample at which a sequence ends (UNSPECIFIED_BEHAVIOR L10). `wildcard` items match as wildcard values do.
- **Arrays and exclusions of transitions.** A bin array `b[]` of transitions has one bin per sequence of values, each repetition taking any value of its item, ordered by alternative and then by the counts and values of each step in turn. A bin array, `ignore_bins` and `illegal_bins` of transitions may not use `[->]` or `[=]`, and a transition of a single sample is an error (19.5.2). An ignored or illegal transition removes a counted match that contains one of its matches (19.5.5, 19.5.6); an illegal one is also a run-time error. When the bins are laid out, an alternative of a transition bin, or a bin of a bin array, every sequence of whose samples holds a match of an ignored or illegal transition in consecutive samples is removed, as it cannot be matched without matching one; a bin left with none is empty, has no counter and stays out of coverage (19.5.5, 19.5.6, 19.11). An exclusion with `iff` removes sequences as one without does, as it removes counted matches whatever its guard (amended 2026-12-15, #192).
- **`default sequence`.** It counts a sample that follows an earlier sample since the start or the last `stop()`, at which no other transition bin of the point ends a match and no attempt that began at an earlier sample is still alive (UNSPECIFIED_BEHAVIOR L10). It stays outside coverage, as a default bin does. `illegal_bins b = default sequence` has no counter and makes such a sample a run-time error, as an illegal transition does (19.5.6; amended 2026-12-15, #193).
- **What transitions read.** Transitions read only the samples that the point takes: a false or unknown point guard leaves them as they are, and `stop()` ends them. A sample with x or z matches no item, except an item with that same value with x or z.
- **Limits.** On a point of more than 64 bits, the `default` and transition bins have at most 64 different sets of values together, their values have no x or z bits, and `default` declares one bin and not an array (amended 2026-12-28, #349); a repetition count is 1 to 65,536; a bin array of transitions has at most 65,536 bins; the check of a transition bin against the exclusions of its point visits at most 1,048,576 (2^20) states, and reads wildcard values only on a point of at most 16 bits. Forms outside these rules keep a positioned diagnostic.

The kernel matches `default` and transition bins against the sampled value, with per-instance state for the attempts of each transition; the other bins keep the match bits of the front (SIR_SPEC, "Functional covergroup records in format 1"). Counted transition bins follow a point's value bins in its bin order, and its default bins follow both.

### Value resolution of bins (approved 2026-12-05)

Each value b of a bin that is not a wildcard bin is read as IEEE 1800-2023 19.5.7 asks, on both tiers, before values are distributed among bins, excluded or given to `default` bins. b is an element of a value list, a bound of a range, an element of a set expression, or a value of a transition item. Wildcard bins keep the rules of "Integral wildcard value bins".

- **Values.** b is cast to the point's type: the coverpoint's type, or else the self-determined type of its expression. An unbased unsized literal (`'0`, `'1`, `'x`, `'z`) fills that type (5.7.1). b takes no part, with a warning at its position, when the point is unsigned and b is signed and negative, when the cast changes b under `==` (as signed numbers when both are signed, otherwise both zero-extended, 11.8.2), or when b has x or z bits and the point is two-state. b with x or z bits also takes no part, with a warning, when no integer literal of its expression as written has an x or z digit, so that the bits come from what the expression computes or from a parameter it names (19.5.7 b) 3); amended 2026-12-15, #196); an element of a set expression is written so when the set expression is. On a four-state point, a value written with x or z that the cast keeps is matched by case equality (UNSPECIFIED_BEHAVIOR L12).
- **Ranges.** A `$` bound is the lowest or the highest value of the point's type (11.4.13). A range with an x or z bound takes no part, with a warning. A range whose left bound is the greater is empty (11.4.13). Otherwise the range keeps the integers between its bounds, each bound read with its own type, that the point's type holds. A warning says that it left values out, and a range left with none takes no part (UNSPECIFIED_BEHAVIOR L13).
- **Set expressions.** The elements of a set expression share its position, so it warns once, however many of its elements take no part.
- **Transitions.** An item whose values all take no part matches no sample. The alternatives through it are removed, and a transition bin left with none is empty. It has no counter, and like other empty bins it stays out of coverage (UNSPECIFIED_BEHAVIOR L13).
- **Default bins.** A value that takes no part is not a value that the point's bins declare, so a `default` bin counts it (19.5.1).

The warnings end in "(19.5.7)". Before this rule, kirimasim cast such values without a warning and reported ranges with out-of-type or unknown bounds as unsupported.

### Coverpoints of real expressions and tolerance ranges (approved 2026-12-25)

These rules hold on both tiers, for `sample()` and for a sampling event, from source and from saved SIR (IEEE 1800-2023 19.5.1, 19.5.7, 19.7.1, 11.4.13).

- **Points.** A coverpoint whose declared type, or else the type of whose expression, is `real` or `shortreal` counts real numbers. It needs a bin of its own, and has no automatic, `wildcard` or transition bins, no `with` clause and no array of `default` bins; slang refuses these. Its bins can be single ones, open arrays `b[]`, fixed arrays `b[N]`, `ignore_bins`, `illegal_bins` and `default`, each with `iff`.
- **Values.** A sample and each value or bound of a bin are read in the point's type. Both zeros are one number. A value that the type does not hold, such as 0.1 for a `shortreal` point, or one with x or z bits takes no part, with the warning of "Value resolution of bins"; a bound is kept as it is. A `$` bound includes the infinity on its side. A NaN lies in no value or range, so that a `default` bin counts it (UNSPECIFIED_BEHAVIOR L25).
- **Intervals.** In a bin array, a range `[a:b]` is divided from a into intervals of the width `type_option.real_interval`, each without its high end but the last, which ends with b. The width is the point's, else the covergroup's, else 1.0, and is a positive constant; another value is an error. A range no wider than one interval and a range with a `$` are one interval. When (b - a) / width lies within a relative 10^-9 of a whole number, that is the number of intervals, since a decimal width is seldom exact in binary: `[0.75:0.85]` has 10 intervals of 0.01. A range in a single bin, an ignored or illegal bin or a `binsof` is not divided.
- **Arrays.** An open array has one bin per value and interval, and equal ones share a bin: two are equal when their bounds agree to 15 significant digits and both have or leave out the high end; a value and a range of that one number stay two bins. A fixed array distributes its values and intervals, repeated ones too, as an array of integral values does.
- **Exclusion.** A sample in an ignored or illegal range counts in no bin. A bin that those ranges cover entirely has no counter (19.11.1); one that they cover in part stays, with the numbers left.
- **Crosses.** `binsof(p) intersect {list}` chooses the bins of a real point that share a number with the list. The `with` clause and the set expressions of a cross take each number of a bin, so they are unsupported over an interval, which holds more than 2^20 of them.
- **Tolerance ranges.** `[a +/- b]` and `[a +%- b]` are allowed wherever a bin or a `binsof` takes a range, on integral and on real points. The bounds are computed in the type of a as written, and a tolerance that is a real number is truncated for an integral a (11.4.13); a negative tolerance gives the same range as its absolute value. The range is then read as `[low:high]` is. One with an x or z bit takes no part, with a warning.
- **Limits.** A bin array has at most 65,536 values and intervals before equal ones are joined.

A real point is laid out and sampled as an integral one: a number is its place in the order of the `real` numbers, a signed 64-bit integer with no number between two neighbours, so an interval without its high end is the range up to the place before.

### Crosses of P5.5 (approved 2026-12-05)

These rules hold on both tiers, for `sample()` and for a sampling event, from source and from saved SIR (IEEE 1800-2023 19.6).

- **Points.** A cross takes two or more coverpoints declared before it, or variables, which declare implicit coverpoints. It takes each point's value bins and then its counted transition bins, in the point's bin order. Default bins, ignored bins and illegal bins of a point do not enter its crosses. A cross whose own `iff` is false or unknown counts nothing for the sample. A point that does not take the sample (its `iff` false, or no bin of it matched) gives its crosses no tuple.
- **Tuples.** A bin tuple holds one bin of each point. A sample hits the tuples of the bins that each point hits. Without bins of its own, the cross has one bin per tuple, the first point most significant.
- **Bins of its own.** `bins b = select` counts a sample when it hits one or more of the tuples that `select` chooses, once per sample. `ignore_bins` removes its tuples from every bin of the cross, its own bins too (19.6.2). `illegal_bins` removes them in the same way, and a sample that hits one of them while its `iff` holds is a run-time error that names the bin; as for points, the group commits no counter for that sample, and an illegal bin of a point is reported before one of a cross (19.6.3). A bin of its own left with no tuple has no counter. Every tuple that no bin of the cross chooses, counted, ignored or illegal, keeps an automatic bin (19.6.1). The counted bins come first, in declaration order, then the automatic bins in tuple order (UNSPECIFIED_BEHAVIOR L14).
- **Select expressions.** `binsof(p)` chooses the tuples whose bin of point p is any bin of p; `binsof(p.b)`, those whose bin of p comes from the bins declaration `b`. `intersect {list}` keeps the bins of p one of whose values the list holds; a value or range of the list is read as a bin value of p is ("Value resolution of bins"), without warnings. A transition bin's values are those of its last items (19.6.1). `!` takes the complement within all tuples; `&&` and `||` take the intersection and the union. The name of the cross chooses every tuple.
- **`with` and set expressions.** `select with (expr)` keeps the tuples of `select` for which `expr`, with each point's name bound to a value of the tuple's bin of that point, is true for enough value tuples: at least one, at least n with `matches n`, or all of them with `matches $` (19.6.1.2). A set expression of the cross's `CrossQueueType` chooses the tuples that hold enough of its distinct value tuples, by the same policy (19.6.1.4). A value tuple holds one value of each bin of the tuple. kirimasim evaluates both when the cross is laid out, at elaboration or, in a covergroup with arguments, at each construction ("Sampling, arguments and options of P5.5"), so they read constants, instance constants of the enclosing class and constructor arguments ("Bins that read values of the run"); other variables read at construction are outside P5 (amended 2026-12-28, #433). A `matches` count that is not a positive integer or `$` is an error.
- **`iff` on a bin.** A bin's condition is read at the sample; when it is false or unknown the bin keeps its count, and an illegal bin raises no error. `ignore_bins` with `iff` is diagnosed.
- **Limits.** A cross has at most 64 points. A cross with bins of its own has at most 1,048,576 (2^20) tuples; the `with` clauses of a cross evaluate at most 2^20 value tuples in all, over points of at most 64 bits; a set expression has at most 2^20 elements. A `binsof` of a point that the cross does not take and a cross that takes a point twice keep a positioned diagnostic.

The front computes each bin's tuples once, at elaboration, and gives them to the kernel as boxes of the points' bin ordinals (SIR_SPEC, "Functional covergroup records in format 1"); the kernel builds from them, per cross, the list of counters each tuple adds to, so that sampling a cross costs a lookup per hit tuple.

### Sampling, arguments and options of P5.5 (approved 2026-12-05)

These rules hold on both tiers, from source and from saved SIR (IEEE 1800-2023 19.3, 19.4, 19.7 to 19.9, 19.11).

- **Sampling events.** A covergroup's sampling event is any event control of items joined by `or` or commas: an expression with or without an edge and with or without `iff`, a named event, or a clocking block. The covergroup samples at the instant an item occurs, as if the process that made it occur called `sample()` (19.3): the item's `iff` and the values of the points are read at that instant, so two occurrences in one time step sample twice. Sampling begins with the construction. A covergroup of a class reads the members of the object that constructed it.
- **Block events (19.3, added 2026-12-27).** `@@(begin n or end m)` samples where a named block, a task, a function or a class method begins or ends, in any activation of it. It begins just before its first statement, after the declarations of the block have their values, and it ends just after its last one, also when a `return`, a `break` or a `continue` leaves it; one that `disable` or `disable fork` ends has executed no last statement and does not end (L26). A fork ends where its parent goes on. In a covergroup of a class, a name of a method of the same class or of a base means the calls of the object that constructed the covergroup, and not those of other objects; a call of the base's method through `super` is one of them. Any other method, named from outside of the class or static, counts the calls of every object. An overriding method is another method. The name of an `extern` method of an interface means every body that a module gives it (25.7.4). A DPI-C import, which has no body in the design, is unsupported.
- **Handles (19.3; added 2026-12-27).** A variable of a covergroup type is null until a construction or an assignment gives it an instance, and `null` can be assigned to it and compared with it. An embedded covergroup that the constructor of its class does not construct stays null. `sample()`, `start()`, `stop()`, `set_inst_name()`, `get_inst_coverage()` and the instance options of a null handle, and those of its points and crosses, are run-time errors (SCHEDULER_SPEC 16.2; UNSPECIFIED_BEHAVIOR J2). `get_coverage()` and the type options need no instance.
- **Constructor arguments (19.3).** `input` and `ref` formals of integral types of at most 64 bits, and `real` and `shortreal` formals (amended 2026-12-25), and `string` formals whose actuals are constant. An `input` formal holds its actual's value at the construction; a `ref` formal reads its actual where it is read. Coverpoint expressions and guards read any of these formals; a sampling event that reads a formal is unsupported. A construction evaluates every other actual once, in their order, whatever its type and whether or not the covergroup reads it (added 2026-12-28, #441). Bins, the sizes of bin arrays, `with` clauses, set expressions and `matches` counts are covergroup expressions: they read constants, instance constants of the enclosing class and `input` formals, and each construction lays out its own bins from its arguments. A covergroup expression that reads a `ref` formal is an error.
- **Bins that read values of the run (19.3, 19.5; added 2026-12-28, #433).** An actual that bins read, and an instance constant of the enclosing class, may have any value of the run in a single value, a bound of a range, a wildcard pattern, a set expression, a `with` clause and its range list, the size of a bin array and the repetition of an item of a transition, of counted, ignored, illegal and default bins of values and of transitions. The actual is of an integral type, or a fixed-size array, dynamic array or queue of one. The construction evaluates the actuals once, in their order, and then lays out the bins of the instance by the rules for constant ones, so that they have the same names, order and counts as if the values stood in the source. Values that the coverpoint does not hold, and values with x or z bits that an expression computes, take no part (19.5.7), with one warning for each place in the source; in a wildcard bin such bits are wildcards. A `with` clause is evaluated once for each value of its list that takes part, in order and with repeats, and may call functions and methods that a covergroup expression may call. A size of a bin array that is below 1 or has x or z bits, an array of more than 65,536 bins, a `with` clause over more than 65,536 values, a covergroup of more than 4,294,967,295 bins, a repetition that is not 1 to 65,536 or whose bounds are reversed, a transition of length 0 (19.5.2) and a transition for which the limits on ignored and illegal transitions leave no answer are run-time errors at the covergroup, which end the run (SCHEDULER_SPEC 16.2). The bins of a cross (19.6.1) may take coverpoints whose bins read values of the run, and their `intersect` lists, `with` clauses, set expressions and `matches` counts may read such values, too; the construction then makes them after the bins of the points, by the rules of "Crosses of P5.5". A `with` clause of a cross is evaluated once for each value tuple of the bin tuples that it chooses from, also where fewer decide. A `matches` count that is below 1 or has x or z bits, and more than the limits of "Crosses of P5.5" allow, for a clause also in the value tuples for which it is evaluated, are such run-time errors. kirimasim still needs constant values, and reports others as unsupported, in tolerance ranges and actuals of other types, in the bins of a coverpoint that is real or wider than 64 bits, and in the `with` clauses and set expressions of a cross that takes such a coverpoint.
- **Checks of the declaration.** A covergroup with arguments, or of a class, lays out its bins at construction; its declaration is checked whether or not it is constructed, for the rules that no construction decides: `ref` formals in covergroup expressions, constant `matches` counts that are not positive (19.6.1.2), and transitions of unbounded length in ignored, illegal and array bins (19.5.2, 19.5.5, 19.5.6). The constructor of the class sets an instance constant that a bin reads before it constructs the covergroup, and not in the body of a loop or a `fork`-`join_none` that constructs it too; an assignment elsewhere is an error (19.5; added 2026-12-28, #467). The order is that of the text, and two arms of an `if` or a `case` have none. `this.K` is the constant `K` (8.11).
- **Methods (19.8, 19.9).** `start()` and `stop()` of a point or cross: a stopped item takes no sample, and a cross of a stopped point counts nothing (UNSPECIFIED_BEHAVIOR L15). Stopping an item ends its transition attempts, as `stop()` of the covergroup does. `set_inst_name(name)` sets `option.name`.
- **Instance options (19.7).** `weight`, `goal`, `at_least`, `comment`, `name`, `auto_bin_max`, `detect_overlap`, `cross_num_print_missing`, `cross_retain_auto_bins`, `per_instance` and `get_inst_coverage`, at the levels that Tables 19-1 and 19-2 allow. Each construction evaluates the declaration's assignments in order, and they may read arguments. A covergroup's `at_least` is the default of its points and crosses, its `auto_bin_max` and `detect_overlap` those of its points, and its `cross_num_print_missing` and `cross_retain_auto_bins` those of its crosses; its `weight`, `goal`, `comment` and `per_instance` are its own. `g.option.m = v` and `g.p.option.m = v` change the option of that instance from then on, and reads return the current value; queries and the coverage file use the instance's current `at_least` and `weight`. A negative `weight` of the instance or of the type is a run-time error of the design (SCHEDULER_SPEC 16.2), and an `at_least` below 1 is unsupported and ends the run as one. `name` reads as the generated name until the design sets it (UNSPECIFIED_BEHAVIOR L16).
- **Options that shape bins.** `detect_overlap = 1` gives one warning per point that names each pair of its value bins sharing a value; transition bins are not compared (UNSPECIFIED_BEHAVIOR L16). `cross_retain_auto_bins = 0` removes the automatic bins of a cross that has bins of its own, counted, ignored or illegal. `cross_num_print_missing`, `goal` and `comment` only shape reports, and the coverage file keeps them.
- **Type options (19.7.1).** `weight`, `goal`, `comment` and `merge_instances` of the covergroup, and `weight`, `goal` and `comment` of points and crosses, read as `cg::type_option.m` and `cg::p::type_option.m`; the declaration gives constants, and procedural writes change the option of the type from then on. A type `weight` weighs its item in merged type coverage and decides the rule of zero denominators of type queries. `real_interval` of the covergroup and of a point is a `real` ("Coverpoints of real expressions and tolerance ranges"; amended 2026-12-25): the design can read it, and cannot write it after the declaration, which shapes the bins with it. `strobe` and `distribute_first` are constants of the declaration too (amended 2026-12-27). `strobe` cannot be written after it. A procedural write of `distribute_first` changes what it reads as, and no bins, which the declaration shapes. With `strobe = 1`, a clocking event asks for a sample, and the covergroup takes one for the whole time step in Postponed, however often the event occurs: the `iff` of the event is read when the event occurs, and the values and guards of the points, and whether `stop()` has stopped the instance, in Postponed. `sample()` and block events are not delayed (19.3). With `distribute_first = 1`, a fixed array of bins shares its range list out before the `with` clause drops values, so that the clause changes no value's bin; a bin that it leaves without a value is not counted (19.5.1.1).
- **Covergroups without a point or a cross (19.11, added 2026-12-27).** One can be constructed and sampled, and counts nothing. Its coverage has a zero denominator: 0.0, or 100.0 if its weight is 0, and it takes no part in `$get_coverage`.
- **Weights in queries (19.11).** Unmerged type coverage weighs each instance by its own current `option.weight` (19.11.3). A merged bin is covered when its summed hits reach the largest `at_least` of the instances (19.11.1). An item or group with no bin to count, or whose weights are all 0, has 0% coverage and counts of 0, or 100% when its own weight is 0: the instance's option weight for instance queries and the type weight for type queries (19.11, 19.11.1, 19.11.2).
- **Limits.** An option written by a compound, nonblocking or delayed assignment, and a procedural write of `real_interval`, are unsupported.

### Covergroups that extend others (approved 2026-12-27)

These rules hold on both tiers, from source and from saved SIR (IEEE 1800-2023 19.4.1).

- **One instance.** An object has one instance of an embedded covergroup, of the covergroup that its own class declares or inherits last. Every reference to the name, in the class, in its bases and through a handle of any of them, is to that instance. So a base class's `g = new(...)` constructs the derived covergroup of a derived object, with the arguments of the base's list, and `g.sample()`, the options, `start()`, `stop()` and the queries act on it. Without an instance, the type options and the type queries take the class of the object. A shallow copy (`new h`) has no instance and shares none: its handle is null (8.12; amended 2026-12-27), and block events of its calls sample nothing.
- **Items.** A derived covergroup has the items of its base in their order, then its own. An item of its own with the name of an item of the base takes the place of that item: a coverpoint that of a coverpoint, a cross that of a cross. Items of the base without a name stay.
- **An overridden coverpoint** counts no more in the coverage of the instance and of the type, nor in their bin counts, and the coverage file has no record of it. A cross of the base keeps the coverpoint that it was declared with, and still counts, until a cross of its name overrides it. A cross of the derived covergroup takes the coverpoint that overrides. The options of the overridden coverpoint, and the errors of its illegal bins, no longer apply; its crosses still leave its illegal bins out.
- **Options.** The assignments of the base covergroup come first, then those of the derived one, so that the derived one's win. What a covergroup's option gives to its items (`at_least`, `auto_bin_max` and others) it gives to those of the base too. The sampling event, the arguments of `new` and those of `sample()` are the base's.
- **Types.** The base covergroup and the derived one are separate types for `get_coverage()`, the type options and `merge_instances`. A class that extends the base class without a covergroup of that name uses the base's type.

Not settled by the standard, and read as above: whether a coverpoint may override a cross or the reverse. slang rejects a cross with the name of a coverpoint of the base; a coverpoint with the name of a cross leaves both, the base's under a handle of the base class.

### Names of bins (approved 2026-12-27)

Every bin has a name, fixed at elaboration (IEEE 1800-2023 19.5.1 to 19.5.3, 19.6, 19.11.3). The coverage file gives it, and the merge of instances goes by it.

| Bin | Name |
| --- | --- |
| A single bin, of values, transitions or `default` | its identifier |
| An element of an open array `b[]` of values or `default` | `b[value]` |
| An element of an array of fixed size `b[N]` | `b[0]` to `b[N-1]` |
| An element of `b[]` over real numbers | `b[number]`, `b[low:high)` or, for an interval with its high end, `b[low:high]` |
| An element of an array of transitions `b[]` | `b[value=>value=>...]`, each repeated value written as often as it is repeated |
| An automatic bin of a coverpoint | `auto[value]`, or `auto[low:high]` for more than one value |
| A bin that a cross declares | its identifier |
| An automatic bin of a cross | `<name,name,...>`, the names of the bins that it crosses |

A value is written as a decimal number of the coverpoint's type, or as a based binary literal when it has x or z bits. A value of an enumerated type is written as the name of its constant: 19.5.3 says so of automatic bins, and kirimasim writes the other bins of such a coverpoint in the same way. Values that `ignore_bins` or `illegal_bins` take out do not change the name of the bin that they leave (19.11.3), and a bin that is left without a value has no name, as it is no bin.

### Type and instance coverage queries

With the default unmerged type coverage, `get_coverage` on a covergroup, point or cross returns the weighted mean of that item's percentages across the constructed instances of the declaration. The group query uses each instance's current group weight. The point or cross query uses that instance's current weight of the item. Both the type-qualified and instance-qualified calls select the declaration. The two optional integer outputs sum the covered and defined bin counts over the selected instances. A group counts its constituent points and crosses, including those with zero weight. The group form of `get_inst_coverage` counts just that instance's bins. A positive-weight group without any constructed instance returns zero percentage and zero counts. The implementation retains the counts with either value of `option.per_instance`. IEEE 1800-2023 clauses 19.7, 19.8 and 19.11.

With `type_option.merge_instances=1`, union the bins of constructed instances of the same covergroup declaration. Bins correspond when a point or cross gives them the same name ("Names of bins"), so instances whose arguments give them other bins merge too; the merged item has as many bins as there are names (amended 2026-12-27). Bins of one instance with the same name are one bin in such a merge. Sum the hits of corresponding bins before testing the largest `at_least` of the instances and count each bin once. Compute the merged group percentage from the item percentages using their nonnegative `type_option.weight` values (default 1). The group counts sum the defined and covered bins of its items. A type with no constructed instances returns zero counts and percentage. By default an instance's `get_inst_coverage` returns this merged score. With `option.get_inst_coverage=1` it returns that instance's counts and percentage, using its ordinary item weights. Keep each instance's raw hits and percentage in the coverage file. IEEE 1800-2023 19.7, 19.7.1 and 19.11.3.

### Results of P5.5 (approved 2026-12-05)

The [P5.5 proposal](../notes/p5-coverage-proposal.md) names three results for slice 4 (IEEE 1800-2023 16.14.3, 19.9, 19.11).

- **`$get_coverage()`** returns a `real` from 0 to 100: the mean of the type coverage of each covergroup declaration that has had an instance constructed in the run, weighted by the declaration's group `type_option.weight` as last written. The type coverage of a declaration is what its `get_coverage()` returns ("Type and instance coverage queries"). A declaration whose type coverage has a zero denominator (it has no bin to count, or the weights of its items are all 0) takes part in neither sum (19.11 a). When no declaration takes part, or the weights of those that do are all 0, the result is 100.0. A declaration with no instance constructed takes no part (UNSPECIFIED_BEHAVIOR L17).
- **`$set_coverage_db_name(name)`** names the coverage file that the run writes at its end when `--coverage` names none; `--coverage` wins (CLI.md). The name is a string, or an integral value read as one, as `$fopen` reads a file name; a relative name is taken from the working directory of the run. A later call replaces an earlier name, and an empty name withdraws it (L17). The file is written, recorded in `files.coverage` and its failures reported as with `--coverage`.
- **`$load_coverage_db(name)`** (approved 2026-12-28) adds the functional counts of a coverage file to those of the run. The name is read as that of `$set_coverage_db_name` is. The file is one that a run or `tools/merge_coverage.py` has written for the same design: its `schema`, `definitions` and `design` are those that this run would write. Each instance of the file is the instance of the run with the same ID ("Functional file layout and instance identity"), and the hits of its bins and default bins are added to the hits of that instance, up to 2^64 − 1. There is one set of counts: the queries of this section and the file that the run writes at its end include what is loaded, so for covergroups that file is what `tools/merge_coverage.py` makes of the two. The cover statements and the code coverage of a file are not loaded.
  - The options of an instance are those of the run. An instance of the file that the run has not constructed is there from the load on, with the options of the file, and its declaration takes part in `$get_coverage`. A file says of the weight of an instance only whether it is 0; any other is the one that the declaration gives. When the run constructs the instance, it goes on from the loaded counts with the options of its definition. If that constructor then makes other bins than the file has, because its arguments differ, the loaded counts are left out, with a warning at the constructor.
  - A file that cannot be read gives a warning at the call, once for each place. A file that is no coverage file of this version, is malformed, is of another design, or has other bins for an instance that the run has, is a run-time error that does not end the run (SCHEDULER_SPEC 16.2). In each case nothing of the file is loaded (UNSPECIFIED_BEHAVIOR L29).
- **Cover statements in the file.** Each concurrent `cover property` and `cover sequence` statement of the elaborated design, once per instance of its module or interface, has a row of the array `directives` ("Functional file layout and instance identity"): its attempts and, for `cover property`, its successes and its vacuous successes, which are counted apart (L6), or, for `cover sequence`, its matches, each match of each attempt counted with its multiplicity (L18). An attempt that its `disable iff` condition ends counts as an attempt and in neither of the others (16.14.3). Immediate `cover` statements, and `assert`, `assume` and `restrict` statements, have no rows.

## The JSON format of coverage

### Functional counts in the first file

Use schema `kirimasim.coverage/1`. A document has the schema, the version of the coverage definitions, the identity of the elaborated design, the array of measured points, the array of unmeasured points with their reasons, and the array of the results of cover statements. For a regular functional bin the point records the kind (coverpoint bin or cross bin), the instance identity, the source point, the bin identity and its nonnegative integer hit count. Include measured bins with zero hits. Point identities distinguish multiple points at one source position and multiple instances of one type. A file writer orders points by their stable identities. Host paths, seed, scheduling tier and timestamps do not enter those identities.

### Merging functional coverage (approved 2026-12-04)

Merging adds hit counts for matching points of compatible designs and definition versions. A displayed score is recomputed from those sums with the original thresholds and weights. In particular two hits in different runs can satisfy one bin with a threshold of two. Reject incompatible design identities, definition versions, inconsistent definitions of one bin and duplicate point identities within a file. Merging completed runs does not create a transition across their boundary. The design fingerprint and the naming of instances are in "Functional file layout and instance identity", the SIR records in SIR_SPEC, "Functional covergroup records in format 1", and the writer is `--coverage` (CLI.md 2.3); later kinds still need a proposal of their own.

### Functional file layout and instance identity

The first definition version is `functional-1`. `design` is lowercase SHA-256 of the canonical format-1 SIR bytes, including their final newline, with each string in the design's source-name table replaced by its zero-based decimal ordinal. Preserve source coordinates, declaration order and all executable strings, including a filename used by the design itself.

The JSON arrays are `instances`, `points`, `unmeasured` and `directives`. For each item with zero bins, `unmeasured` has one entry containing `instance`, `point`, `kind`, `label`, `source`, `bins` (zero), `at_least`, `weight` and `reason` (`no-bins`). The item metadata and ordering are the same as for regular bin rows. With no such items the array is empty. Merging checks these entries against the item catalog and excludes them from the weighted denominator. A constructed instance has an `id`, its covergroup declaration name (`type`: the covergroup's hierarchical name, and for a covergroup declared in a class, which declares an anonymous covergroup type and a property of it, the class's name, `::` and the covergroup identifier, as in `p::holder::cg`; amended 2026-12-15, #204), its number of points and crosses (`items`), and its weighted instance `percentage`. An instance with zero group weight also records `"weight":0` so that merging can recompute a percentage with a zero denominator. Omission denotes a positive weight. The ID is an array of five unsigned integers: the constructor's body kind (0 for a process, 1 for a subroutine), body index within that kind, block index, instruction index, and zero-based construction number at that site. Independent construction sites count separately. A site inside a shared subroutine counts all calls that reach its construction instruction.

Emit one row for each regular bin, including zero hits. The fields are `instance` (the instance ID), `point` and `bin` (zero-based ordinals: points in declaration order; in a point its value bins in declaration and elaborated order, then its transition bins, then its default bins), `kind` (`coverpoint-bin`, `cross-bin`, or `coverpoint-default-bin` for a default bin, which merging adds like any bin and which enters no percentage), `label` (the point or cross name), `name` (the bin's name, "Names of bins"; added 2026-12-27, and absent from a run of SIR that was saved without the names), `source` (source table index, line and column), `bins` (the item's bin count), `at_least`, `weight` and `hits`. Order instances by numeric ID and rows by instance, point and bin. Counts are JSON integers in the unsigned 64-bit range. The threshold and bin count are positive. `at_least` and `weight` are the instance's own values at the end of the run ("Sampling, arguments and options of P5.5").

Options that only shape reports appear when they differ from their defaults (approved 2026-12-05): an instance has `name` when the design set its `option.name`, `goal` when it is not 100 and `comment` when it is not empty; a row or `unmeasured` entry has the item's `goal` and `comment` in the same way and, for a cross, `cross_num_print_missing` when it is not 0. `goal` and `cross_num_print_missing` are integers in the signed 32-bit range.

A row of `directives` (approved 2026-12-05) has `kind` (`cover-property` or `cover-sequence`), `name` (the hierarchical name of the statement: its label, or for a statement without one the name that `--dump-sir` gives its process), `source` (source table index, line and column of the statement) and `attempts`; a `cover-property` row adds `successes` and `vacuous`, and a `cover-sequence` row adds `matches` ("Results of P5.5"). Counts are JSON integers in the unsigned 64-bit range. Rows are ordered by name, then source. With no cover statement the array is empty.

Merge the union of constructed instances. Each input supplies the full catalog for each instance present in it. An absent instance contributes zero. Reject duplicate JSON members, repeated identities, incomplete catalogs, incompatible metadata and addition beyond the unsigned 64-bit range. Recompute each instance percentage from the summed bin counts and the stored thresholds and weights. The catalog belongs to each instance, as instances of one declaration may differ in options and, with arguments, in bins; the optional fields above are part of it. A file with no constructed instances has empty `instances`, `points` and `unmeasured` arrays. Merging takes the union of the rows of `directives`, matched by kind, name and source, and adds their counts; a row absent from a file contributes zero. It rejects a row repeated in one file. Write the destination atomically after validating all inputs.

### Source names in the coverage file (P12 K1)

Write the array `sources` after `design`. Entry i is a JSON string naming entry i of the design's source-name table, the index that `source` gives in the rows of `points`, `unmeasured`, `directives` and `code`. List every entry in order; two entries may name the same file. Resolve the design's name against the working directory of the run, resolving symbolic links as for opened sources, and write it relative to the coverage root (CLI 2.3 `--coverage-root`, by default the working directory, resolved the same way), with `/` between components and no `.` or `..` component. Write the empty string for a name that does not lie under the root. Names enter neither the design digest nor any point identity, and they change neither `definitions` nor the code version. Merging writes `sources` when every input has it and all are equal entry by entry, and otherwise omits it. A saved SIR keeps the names of the run that saved it, so load it from that run's working directory for correct names (approved 2026-12-14, [proposal](../notes/p12-k1-proposal.md)). Every `source` of the file is a SIR position and follows [SIR_SPEC 1](SIR_SPEC.md#1-design-principles): text expanded from a macro is at its outermost invocation, and included text is in the included file (approved 2026-12-14).

For every `source` triple in `kirimasim.coverage/1`, including directives, functional coverage and code coverage, the last two entries follow [SIR_SPEC 1](SIR_SPEC.md#1-design-principles). They are a one-based line and a one-based byte column. Zero marks an unavailable coordinate. The first entry remains a zero-based source index.

### Code points in the coverage file (P12 M1, P10 M2a)

With CLI 2.10 enabled, keep the functional fields and add `code` to
`kirimasim.coverage/1`. Without `toggle`, `expression`, `fsm` or `assertion` it has `definitions` equal to `code-1`, the
selected `kinds` and `scopes` arrays in SIR order, and arrays `points`
and `unmeasured`. Use the existing design digest, including the
instrumentation. Report the counts held by this Context at the same
end point as the functional data, including partial runs. A count is
an unsigned 64-bit JSON integer saturating at its maximum.

Each measured row has `kind`, the `instance` path of INTROSPECTION_SPEC 1,
`source` as [source-table index, line, column], `ordinal`, `arm` and
`count`, including zero. The first four fields identify a point. Assign
ordinals from zero in elaborated source order per kind, instance and
position. Use the macro invocation position for expansions and the
included file for included text. Repeated expansions get distinct
ordinals. List unmeasured rows in the same form with `reason` in place
of `count`. A non-instance body uses the empty instance path and
`no-instance`. Skip inactive generate branches and unselected scopes.

- `line` counts entry to an executable procedural statement, including
  a call, jump, wait or timing control. Each statement on a line has its
  own point. Count a suspended statement once on entry, a loop statement
  once on entry and its body on each execution. Exclude empty statements,
  grouping blocks and compiler-generated actions. A concurrent assertion
  that is an item of a module, an interface, a program or a generate block
  is not a procedural statement (16.14.5) and has no row; its actions, a
  concurrent assertion in a procedure and a deferred assertion have theirs
  (amended 2026-12-24, approved; #357). Set `arm` to the empty
  string. Report continuous assignments and declaration initializers as
  `continuous` and `initializer` in `unmeasured`.
- `branch` counts the chosen `true` or `false` arm of each procedural
  `if`, including an implicit else. Use the language decision, so an
  unknown truth value takes the false arm. For `case`, `casez`, `casex`
  and `case inside`, count one selected item (zero-based decimal item
  index as a string, excluding the default) or `default`, even when
  implicit. A list of labels shares one item. Additional matching checks
  for `unique` and `priority` do not count. For a run-time `?:` count
  the chosen arm or both arms when the language merges both results.
  Record loop decisions as unmeasured with reason `loop`. Report folded
  decisions with no run-time site as `constant-folded`. A `?:` in a
  concurrent assertion, a sequence or a property has no row, as for
  `expression`; one in an action block is procedural and has its rows
  (amended 2026-12-20, approved; #320).

Make the points before lowering optimizations. Apply these rules equally
in processes, subroutines, fork branches, interfaces and generate scopes.
For merging, require compatible functional files and identical code
versions, selection, ordered point metadata and unmeasured rows. Add
matching counts with saturation. Reject a missing code section on only
one side. Merging belongs to the consumer. Goals and user exclusions
stay outside the simulator.

### Toggle points (P12 M3)

Use `code-2` for `definitions` when `toggle` is selected without
`expression` or `fsm`. Keep the
`kirimasim.coverage/1` envelope, identity, ordering, merge and saturation
rules above. Count a declared port and its backing declaration once when
they name the same object. Distinct declarations sharing storage have
distinct points. Include internal signals and instance ports in selected
scopes, including interfaces and active generate blocks. Use declaration
positions. Exclude implicit driver slots, temporaries and parameters.

For each statically stored packed integral variable or net with a
readable value, emit one pair per flattened bit in increasing offset
from the least significant bit. Within the pair use `arm` equal to
`rise@0` then `fall@0` for offset zero and the corresponding unsigned
decimal offsets without leading zeros for the rest. Each arm has its
own ordinal and count. Read the resolved net value. Sample as specified
in SCHEDULER_SPEC using the rule in VALUE_SEMANTICS.

Report each excluded source declaration once with an empty `arm` and
the first applicable reason in this order. Use `no-instance` for no
instance, `automatic` for automatic storage, `unpacked` for unpacked
arrays including memories, `non-integral` for other types outside the
packed integral set and `no-storage` for a signal without a readable
value. Include a signal kept only as a fused intermediate in this rule.

### Expression points (P12 M4)

Use `code-3` for `definitions` when `expression` is selected without
`fsm`; without either keep `code-2` or `code-1` as above. Keep the
envelope, identity, ordering, merge and saturation rules of
"Code points in the coverage file".

An expression of this kind is a tree of the operators `!`, `&&`, `||`,
`->` and `<->` with at least two terms. A term is a largest operand that
is not one of these operators, numbered from zero left to right. A term
may contain further expressions, which are points of their own. Make
points for every expression evaluated at run time in the containers of
"Code points in the coverage file" and in continuous assignments, net
declaration assignments, port connections, variable initializers, loop
conditions and `case` items. Elaboration-time expressions, concurrent
assertions, sequences, properties, covergroups and constraints have no
rows. List expressions of event controls and `wait` with reason
`timing-control`.

Use the start of the root expression as `source`. For each term that is
not constant emit, in this order, `true@<i>`, `false@<i>`,
`true-masked@<i>`, `false-masked@<i>`, then `unknown@<i>` for a
four-state term and `skipped@<i>` for a term in the right operand of
`&&`, `||` or `->`. At each evaluation add one to exactly one arm of
each such term, by the rule of VALUE_SEMANTICS "Expression coverage". An
evaluation made only to check `unique`, `unique0` or `priority` does not
count. A term that is a constant expression after elaboration has one
unmeasured row with arm `<i>` and reason `constant`. An expression that
is constant at the root has one unmeasured row with an empty arm and
reason `constant-folded`. A non-instance body uses `no-instance` once
per expression. These counts are not MC/DC.

### FSM points (P12 M5)

Use `code-4` for `definitions` when `fsm` is selected; otherwise keep
the version above. Keep the envelope, identity, ordering, merge and
saturation rules of "Code points in the coverage file".

A candidate is a static variable of an instance, written by a procedural
assignment in at least one `always_ff` procedure or `always` procedure
whose event control has an edge event, that has an enumerated type, is
an array whose elements have one, or is the expression of a `case`,
`casez`, `casex` or `case inside` statement, whole or by element. Other
variables have no `fsm` rows. Recognize a candidate `q` when all of the
following hold, and otherwise emit one unmeasured row with an empty arm
and the reason of the first condition that fails: `array`, `q` is no
array and no `case` selects an element of it; `mixed`, every write of
`q` apart from its declaration initializer is in such procedures;
`partial`, every write of `q` and of `n` targets the whole variable;
`computed`, each value written to `q` is a constant, `q` or a single
variable `n` written only in processes without edge events and
continuous assignments, and each value written to `n` is a constant, `q`
or `n`, taking the arms of `?:` apart; `no-self`, some write of a
constant to `n`, or to `q` without `n`, lies under a condition, `case`
expression or `case` item that reads `q`; `one-value`, at least two
distinct known constants are written; `no-storage`, `q` has a readable
stored value. A constant is a constant expression after elaboration; one
with x or z bits names no state.

The states are the known constants written to `q` or `n`, the known
constant items of `case` statements on `q` and the members of `q`'s
enumerated type, each named by its unsigned decimal value. For each
write of a known constant `t` take the innermost `case` item on `q`
around it: the states its expressions name when all are known constants,
for `default` the states no other item of that `case` names, and
otherwise every state; each state s ≠ t of that set forms the arc
(s, t). Use the declaration of `q` as `source` and emit, in this order,
`state@<v>` for each state in increasing value, `state@other` when the
type can hold a known value that is not a state, `state@unknown` for a
four-state type, `arc@<v>-<w>` for each arc in increasing order and
`arc@other`. Count by VALUE_SEMANTICS "FSM coverage".

### State machine pragmas (approved 2026-12-25)

A designer can name the state machines of a module in comments (IEEE
1800-2023 40.4). A comment of either kind counts when its first word is
`tool` and its second is `state_vector` or `enum`. When a definition has
at least one well-formed `state_vector` comment, its instances have the
machines of these comments and no others, and "FSM points" is for the
definitions without one. The names are those of the module itself, not
of its generate blocks.

| Comment | What it gives |
| --- | --- |
| `tool state_vector q enum e` | The state is the variable `q`. Without `enum e`, the declaration of `q` gives the name |
| `tool state_vector q[7:4] p enum e` | The state is these bits of `q` |
| `tool state_vector {a, b} p enum e` | The state is the concatenation, `a` on the left |
| `tool enum e` before the first name of a parameter declaration | The known values of these parameters that the width of the state can hold are the states |
| `tool enum e` before the first name of a signal declaration | The first signal is the current state and the second the next one. Two declarations with the same name can give one signal each |

The rows are those of "FSM points", in the same order. For a whole
variable the source is its declaration, and constants written to it and
to its next state form arcs as there; a write of another value forms
none and is no reason to give up. For bits and concatenations the
source is the comment, and every transition counts in `arc@other`. The
reasons for a machine without counts are `array`, a signal is not
integral; `no-storage`; and `no-state`, no parameter gives a state.

kirimasim warns of a `state_vector` comment with a wrong form, with a
name that is no variable of the module or with bits that the variable
does not have, and makes no machine of it. It warns also when nothing
gives the name of the enumeration.

### Assertion points (approved 2026-12-25)

Use `code-5` for `definitions` when `assertion` is selected; otherwise keep
the version above. Keep the envelope, identity, ordering, merge and
saturation rules of "Code points in the coverage file".

Each assertion statement of an instance has six rows, at the position of the
statement: `assert`, `assume` and `cover`, immediate, deferred and concurrent,
`cover sequence` and `expect` (16.3, 16.4, 16.14, 16.17). `restrict property`
does nothing in a simulation (16.14.4), the violation checks of `unique` and
`priority` are not assertion statements, and the code of a checker has no rows.
The arms, in this order, count what happens to the attempts:

| Arm | Counts |
| --- | --- |
| `attempt` | the attempts that begin: a clock event with the condition of the block that queued it, or an execution of an immediate assertion |
| `success` | the successes that are not vacuous; of `cover sequence`, the matches |
| `vacuous` | the vacuous successes (16.14.8) |
| `failure` | the failures; of an immediate `cover`, a false condition |
| `disabled` | the attempts that `disable iff` ends, those that begin while its condition holds included |
| `killed` | the attempts that `$assertkill`, `$assertcontrol` or an application ends |

An assertion that is off has no attempts (20.11). The result of a deferred
assertion counts when it matures, so an attempt that is flushed has none
(16.4.2). An attempt that is live when the run ends has none either. Assertions
of one statement that a procedure or a loop starts several times share the rows.

### The coverage functions (IEEE 1800-2023 40.3, approved 2026-12-25)

The [proposal](../notes/coverage-control-proposal.md) has the grounds and the
choices. `$coverage_control`, `$coverage_get_max`, `$coverage_get`,
`$coverage_save` and `$coverage_merge` work on the code points of this run.
Without `--code-coverage` there are none, and the answer is
`` `SV_COV_NOCOV ``.

| Type | Kind | Coverable item | Covered when |
| --- | --- | --- | --- |
| `` `SV_COV_STATEMENT `` | `line` | a measured row | its count is not 0 |
| `` `SV_COV_TOGGLE `` | `toggle` | a bit with its two rows | it has had the value 0 and the value 1 |
| `` `SV_COV_FSM_STATE `` | `fsm` | a row `state@<v>` | its count is not 0 |
| `` `SV_COV_ASSERTION `` | `assertion` | a statement with its six rows | its `success` is not 0 |

- **Scopes (table 40-2).** `` `SV_COV_MODULE `` takes the instance, or all
  instances of the definition whose name the string is; `` `SV_COV_HIER ``
  takes everything below them too. Each instance counts once. A definition
  inside another has the name of that one before its own, with a dot. A string
  may also be the path of an instance or the name of a package. A package and
  the compilation units have no items, and `$root` is all top-level instances
  for `` `SV_COV_HIER `` and none for `` `SV_COV_MODULE ``.
- **Each call reads the signals first** (SCHEDULER_SPEC, "Sampling for toggle
  and FSM coverage"), so what the caller has just assigned counts.
- **`$coverage_control`.** `` `SV_COV_STOP `` keeps the counts of the type in
  the scope as they are until `` `SV_COV_START ``. Every type counts from the
  start of the run. `` `SV_COV_RESET `` sets the counts to 0 and forgets the
  values that bits have had. The state that a machine is in at a start or a
  reset counts when the machine enters it again. A stop does not delay what
  assertions do: an attempt that ends during the stop is not counted. Stop and
  reset return `` `SV_COV_OK ``, also without items. Start and
  `` `SV_COV_CHECK `` return `` `SV_COV_NOCOV `` when no instance of the scope
  has items of the type. They return `` `SV_COV_PARTIAL `` when some have and
  another instance is outside `--coverage-scope`, is a checker, or has a signal
  of the type that is unmeasured as an unpacked array or without storage
  (`unpacked`, `array`, `no-storage`), and `` `SV_COV_OK `` otherwise. An
  instance with nothing to cover changes neither answer.
- **`$coverage_get_max` and `$coverage_get`** give the numbers of items and of
  covered items, `` `SV_COV_OVERFLOW `` above 2147483647, and 0 without items.
- **`$coverage_save(type, name)`** writes the points of the whole design to
  `<name>.kirimacov`, with a part for each type. The first save of a run under
  a name starts the file; a later one replaces the part of its type and keeps
  the others. The file is made under another name and then renamed. After a
  failure neither is left, and the answer is `` `SV_COV_ERROR ``. A type without
  items writes nothing and answers `` `SV_COV_NOCOV ``.
- **`$coverage_merge(type, name)`** adds the counts and the values of bits of
  such a file, with saturation, also at points that are stopped. A file without
  a part of the type answers `` `SV_COV_NOCOV ``. A missing or malformed file,
  and one whose points are not those of this design, line by line, answer
  `` `SV_COV_ERROR `` and change nothing.
- **An error** is also a control, type, scope or string that names nothing.

There is one set of counts: a stop, a reset and a merge show in the file of
`--coverage` too. `branch` and `expression` rows have no type, and no function
reaches them.

### Event lists and default clocks for sampled values (P16 M1)

An explicit history clock accepts a value change, `posedge`, `negedge`
or `edge` of static packed integral storage or a fixed range, with an
optional `iff` on each term. Combine terms with `or` or a comma. A change
compares the entire range. A qualified edge uses its least significant
bit (9.4.2). The third argument of `$past` qualifies every term (16.9.3).
The entire ordered set of ranges, edges and conditions identifies the
history for a given source and instance.

Outside assertions use an explicit argument first, then the unique clock
inferred in a procedure (16.14.6), then the event of the default clocking
in lexical scope (14.12). An unsupported inferred clock cannot be replaced
by a default. This extension leaves the clocks of concurrent properties
unchanged. An explicit reference to a clocking block's published event
is separate from inference of its underlying default event.

### A clocking block event in a sample history (P16 M1)

In a history clock, a statically bound clocking block name denotes the
event published in Observed (14.10, 14.13, 16.9.3). Accept an explicit
event and one inferred from an enclosing procedure under 16.14.6. A
block event can appear with a term-local `iff` or as one term of an
event list. It takes no edge qualifier. Virtual handles and event
variables remain outside this addition.

### Clocks of concurrent properties (P16 M1)

The clock of a module-scope concurrent property is a clocking event: a
value change, `posedge`, `negedge` or `edge` of static packed storage or a
fixed range, with an optional `iff`, or a list of such terms (9.4.2,
16.5.2, 16.16). It may also be a static named event or a clocking block of
the same instance, each alone and without `iff`. It is written in the
property, in a named property, or in the scope's `default clocking`. A
property or a sequence declared in a clocking block has the event of that
block as its clock (14.3). Sampled-value functions in the property use the
same clock (16.9.3).

**Any event control (added 2026-12-27, approved under the maintainer's
standing approval).** A term of the clocking event may be anything that an
event control takes (9.4.2, 16.5): the value or an edge of an expression, of an
element of an array or of a call, a string, a named event with `iff` or in a
list or as an element of an array, and the end points of a sequence
(16.13.6). A process of its own waits for such a term, as SCHEDULER_SPEC.md,
"Clocks of concurrent properties", says. The same holds for the event of a
clocking block (14.3) and for the clock of a sampled-value function in a
property.

An operand that names an input of a clocking block has the value that the
block sampled (16.5.1, 16.18). The input must be sampled with `#1step`;
another skew is an error at the operand. A sampled-value function of such
an operand is unsupported.

A named event stands for the event object that it names before time zero.
An event variable that the design assigns is unsupported as a clock.
Sequences as events came with P16 M3 and properties on several clocks with
P16 M5 (below).

### Global clocking (P16 M1)

A global clocking declares the event of a clocking block without inputs
and outputs. `$global_clock` names that event wherever a clocking block
may be named: in an event control, as the clock of a property and as the
clock of a sample history (14.14). It is the global clocking of the
nearest instance scope, from the instance of the reference upwards. For a
property or a sequence this is the instance of the assertion, wherever
the property is declared.

`$past_gclk(e)`, `$rose_gclk(e)`, `$fell_gclk(e)`, `$stable_gclk(e)` and
`$changed_gclk(e)` are `$past`, `$rose`, `$fell`, `$stable` and
`$changed` on `@$global_clock` (16.9.4).

**The next global tick (P16 M5).** Five functions of a property or a
sequence read the sampled value that `e` has at the next global tick, which
is the first one in a later time step:

| Function | Value |
| --- | --- |
| `$future_gclk(e)` | The value at the next global tick |
| `$rising_gclk(e)` | 1 if the least significant bit goes to 1 from another value |
| `$falling_gclk(e)` | 1 if it goes to 0 from another value |
| `$steady_gclk(e)` | 1 if the two values are the same (`===`) |
| `$changing_gclk(e)` | 1 if they are not |

They need no more than the value at that tick, so the property takes the
step of each clock event at the next global tick, with the other sampled
values, the disable condition and the assertion control of the clock event.

- An attempt still ends at a clock event, and not at the global tick that
  tells its result. A disable condition or an `$assertkill` in a later time
  step than that clock event does not reach the attempt. One that comes
  earlier ends it.
- The actions run at the global tick (16.9.4).
- The attempts that begin after the last global tick are pending at the end
  of the simulation.
- Where 16.9.4 does not allow these functions slang reports an error: outside
  properties and sequences, in each other, in a disable condition and beside
  match items. They are unsupported in `expect`, in the sequence of an event
  control or of `triggered` in a procedure, in an assumption on free
  variables, beside an input of a clocking block, and around a sampled-value
  function.

### Several clocks (P16 M5)

The parts of a sequence and of a property may be on different clocks, at
most 64 in one property (16.13), each a clock of "Clocks of concurrent
properties". The [proposal](../notes/p16-m5-several-clocks-proposal.md) has
the reasons.

- **Where a clock reaches (16.13.3).** A clocking event is the clock of what
  is written after it, and of the named sequences and properties in it that
  have none of their own. In `@(posedge c) a ##1 @(posedge d) b ##1 x` the
  clock of `x` is `d`. The clock that is reached at the end of an antecedent
  goes on into the consequent of `|->`, `|=>`, `#-#` and `#=#`. No clock
  flows out of parentheses or out of a named instance.
- **The leading clock (16.16.1)** is the clock on which the property begins.
  An attempt begins at each of its ticks. The disable condition, the calls
  and the actions are those of the assertion, as with one clock.
- **An instant** is a set of ticks that are seen at once: those of one time
  step that come before the property is evaluated in Observed
  (UNSPECIFIED_BEHAVIOR L20). At each instant the property takes one step, in
  which a part whose clock does not tick stays as it is. This is the
  rewriting of F.5.1, carried out as the property runs.

| Part | What it does |
| --- | --- |
| Boolean, match item, `if`, `case`, `sync_accept_on`, `sync_reject_on` | Reads the values at the first tick of its clock, from the instant on at which it begins |
| `##1`, `\|=>`, `#=#` before a part on another clock | The part begins at the next instant, whatever clock ticks there |
| `##0`, `\|->`, `#-#` before a part on another clock | The part begins at this instant, so that a tick of its clock now is the first one |
| `##n`, `[*n]`, `nexttime`, `always`, `eventually`, `until` and the like | Count the ticks of their own clock |
| `and`, `or`, `not`, `implies`, `iff` | Each operand goes on by itself |

- **Values.** Every operand has the sampled value of the time step in which
  its clock ticks. A sampled-value function without a clock argument uses the
  clock that reaches it (16.9.3).
- **Local variables (16.10)** keep their values from one clock to the next.
  With several leading clocks, as in `(@(c) p) and (@(d) q)`, each part has
  its own copy of a variable declared around them, initialized at the first
  tick of its clock.
- **Sequence methods (16.13.5, 16.13.6).** `triggered` is whether the
  sequence matched at this instant. `matched` can be read on another clock
  than that of the end of the sequence. It is true at a tick of the reading
  clock if the sequence matched at the previous tick of that clock or after
  it, and before this one.
- What 16.13 and 16.16 exclude is an error, which slang reports: other
  operators than `##0` and `##1` between two clocks, an empty match beside
  another clock, `triggered` of a sequence that ends on another clock, and an
  assertion without a unique leading clock.

### Asynchronous aborts, recursion and output arguments (P16 M6)

[Proposal](../notes/p16-m6-aborts-recursion-proposal.md), approved on
2026-12-24.

**`accept_on` and `reject_on` (16.12.14)** look at the sampled value of
their condition in every time step from the one in which they begin, and
not only at the ticks of a clock.

- In the first time step in which the condition is true, the abort decides
  its operand: `accept_on` as true, `reject_on` as false. It comes before
  what the operand itself gives in that time step, and an outer abort before
  an inner one. The attempt that this decides runs its action in that time
  step (UNSPECIFIED_BEHAVIOR L21).
- A change of the condition is seen in the time step after it, as for every
  sampled value (16.5.1). A pulse inside one time step is not seen.
- An operand of `|=>` or `#=#` begins in the time step after the last tick
  of the antecedent, and not at the next tick (F.5.1). An abort there sees
  the time steps between the two.
- A sampled-value function in the condition, other than `$sampled`, needs a
  clock argument, as no clock reaches the condition. slang reports one
  without it.

**Recursive properties (16.12.17, F.7).** A named property may instantiate
itself, or one that leads back to it. Each such instance begins at a later
tick than its property, and the attempt unfolds it as it goes, so that there
is no limit of depth.

- An instance passes its formal arguments on, in any order, or gives a value
  that reads none of them, as 16.12.17 asks.
- `local input` arguments take their new values from the old ones all at
  once: `r(v, u + v)` reads the `u` and the `v` of the instance that begins
  it. The locals that the property declares are new in each instance.
- slang reports what 16.12.17 excludes: an instance without an advance in
  time, under `not` or a strong operator, or in a property with
  `disable iff`.

**`local output` and `local inout` arguments of a sequence (16.8.2).** The
formal is a variable of the instance, which begins with the value of its
actual (`inout`) or with none (`output`). At each match of the instance its
value goes to the actual, a local variable of the caller, cast to the type
of that variable, and flows on with that match.

A match item runs, and an output argument gets its value, at the tick at
which the sequence before it ends, also when that is a tick of another clock
than the one around it.

Unsupported: an asynchronous abort beside a function of the next global tick
or in an assumption on free variables; a recursive property that takes its
arguments in more than two forms, as in a rotation of three; `local input`
arguments of a recursive property whose other arguments change; and in a
recursive property a default argument that reads another argument.

### Assertions started by procedures (P16 M3)

[Proposal](../notes/p16-m3-procedural-assertions-proposal.md), approved on 2026-12-24.

**Procedural concurrent assertions (16.14.6).** `assert`, `assume`,
`cover property` and `cover sequence` run in the procedures of a module, an
interface or a program. The property is one property record, as at module
scope. A procedure that reaches the statement puts an instance on its
queue. An instance still there in Observed matures, and one attempt begins
at the next clock event, or at the clock event of this time step. An
instance that matures after the clock event of its time step begins
alone: the attempts already pending do not step again.

- **Queue.** It is the queue of the deferred assertions (SCHEDULER_SPEC
  15.3), with the same points that empty it. `disable` with the label of
  the assertion takes only its instances. A matured instance stays.
- **Clock.** The one written, else the one inferred from the procedure
  (16.14.6), else the default clocking.
- **Values kept (16.14.6.1).** An automatic variable of the procedure and
  `const'(e)` have the value they had when the statement was reached, in the
  property, in `$past` and in the actions. They must be integral, `real`,
  `realtime` or `shortreal` (amended 2026-12-28 under the maintainer's standing
  approval, #465). In `disable iff`, which is read as it is now, they are
  unsupported.
- **Sensitivity (9.2.2.2.1).** What the property reads, `disable iff`
  included, is in the sensitivity of an `always_comb` or `always_latch`.
  What only the clock or an action reads is not.
- **Assertion control (20.11).** Off lets no new instance on the queue, and
  those on it still begin. Kill also removes the queued and the matured
  instances.

**Expect (16.17).** The process waits for one attempt of the property. The
attempt begins at the first clock event after the statement is reached; an
event earlier in the same time step does not count. The process goes on after
the Observed region in which the attempt ends, with the action that belongs
to the result. Automatic variables have the value they had when the statement
was reached. An `expect` has assertion type 16 in `$assertcontrol`, and On,
Off and Kill do not reach it. `default disable iff` does not apply. An attempt
that a written `disable iff` ends lets the process go on without an action
(UNSPECIFIED_BEHAVIOR L19). When the process is disabled, the attempt ends
too.

**Sequences as events (9.4.2.4, 16.13.6).** An event control on a sequence
instance waits for its next end point. `s.triggered` in a procedure is true
from the Observed region with an end point to the end of the time step. One
detector runs for each sequence and clock, only in a design with such a use.
A sequence that writes no clock takes the clock of the assertion whose action
holds it, else that of the procedure, else the default clocking. `triggered`
under an implicit sensitivity (`always_comb`, a continuous assignment, a port
connection) is unsupported.

**`$inferred_clock` and `$inferred_disable` (16.14.7).** The default of a
formal argument that a named property or sequence uses as its clock or its
disable condition. The clock is taken as for a sequence without one.
`$inferred_disable` is the condition of `default disable iff`, or false.

### Checkers (P16 M4)

[Proposal](../notes/p16-m4-checkers-proposal.md), approved on 2026-12-24.

A checker instance is an instance of its own below the instance that holds it
(SIR_SPEC 7.6). Its variables, functions, generate blocks, covergroups and
procedures exist once for each instance, also when the instance stands in a
procedure (17.3).

- **Arguments (17.3, 17.4).** The actual of an input replaces the formal
  (F.4.2). An output is a variable of the checker, assigned to its actual by a
  continuous assignment of the checker. `$inferred_clock` and
  `$inferred_disable` as defaults are the clock of the procedure that holds
  the instance, else the `default clocking`, and the `default disable iff`, of
  the place of the instance.
- **Regions (17.7.3).** `initial`, `always_comb`, `always_latch`, `always_ff`,
  `final` and continuous assignments of a checker run as those of a program
  do, and nonblocking assignments update in Re-NBA. A checker never ends the
  simulation.
- **Sampled reads (17.5).** In `always_ff`, a static variable or net has its
  sampled value (16.5.1), in assertions, conditions, indices and arguments
  too. The variables that the event control names, automatic variables and
  what a called function reads by itself have the current value. A read of a
  nonintegral value is unsupported.
- **Static assertions (17.3).** They are as if they stood at the instance. A
  concurrent one has attempts at each clock event, and a deferred one runs
  as in an `always_comb` (16.4.3) of the instance around the checkers. When the
  instance is in a procedure, each queues one instance, or defers one report,
  when the procedure reaches the statement. Those of checkers inside follow, in
  the order of the source.
- **Names.** `%m` and waveforms show the instance as a module scope. An
  assertion control task that names a scope around the instance reaches its
  assertions; names of what a checker holds are illegal. Checkers are not in
  the VPI object model, and the code of a checker is not in line, branch,
  toggle, expression, FSM or assertion coverage.

**Free variables (`rand`, 17.7).** They are integral variables, arrays of fixed
size and structures of them. Other types, enumerations among them, are reported
as unsupported.

- **Initial values.** A free variable without an initializer starts with a
  random value, also when it is `const` or assigned (17.7.2).
- **Active elements.** Each singular element that is not `const` and that no
  statement of the checker assigns. An assignment to a part of a packed element
  counts for the whole element, and one at an index known only at run time for
  every element.
- **The assume set.** The assumptions of the checker and of the checkers inside
  it whose property reads an active element. An assumption with a `const'` cast
  or an automatic variable is in no set. The others of an instance in a procedure
  are in their sets at every time step, whether the procedure reaches the
  instance or not.
- **When.** At a clock event of an assumption of the set, or in every time step
  after the first when the set is empty, the active elements get new values before the Observed
  region. They keep them until the next such event.
- **Which values.** Values with which no assumption that is clocked fails in
  this time step, with the attempts in progress and the present values of all
  else. The sets that share an assumption are solved together. The first values
  are drawn. If an assumption fails with them, up to 12 bits are searched
  completely from a random value on, and more bits are drawn up to 1,024 times.
  If nothing is found, the first values stay, and the assumption fails.
- **Reads.** The sampled value of an active element is its current value
  (16.5.1), in assertions, in `always_ff` and in `$past`.

The values of a set that few combinations of more than 12 bits satisfy are
often not found. The standard allows this (17.7.2). A search with the constraint
solver is left for later.
