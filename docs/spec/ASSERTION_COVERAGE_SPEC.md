# ASSERTION_COVERAGE_SPEC: assertions and coverage

[日本語](ASSERTION_COVERAGE_SPEC.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

**Reader context:** Immediate assertions and concurrent assertions are different
execution features; use the [current support
inventory](../P1_SUPPORT.md#system-tasks-functions-and-methods) to identify the
implemented subset.

**Revision (2026-10-24):** old P2→P3, old P3→P4 and old P4→P5; new P2 (SIR v1) is inserted, with tier numbers unchanged ([mapping](../notes/phase-renumbering.md)).

The first procedural sampled-value functions are in P2. Broader concurrent assertion and coverage support is planned for P5. [Current phase assignments](../notes/p3-p7-roadmap-revision.md)

## Assertion operators and when they are evaluated

### Procedural sampled-value functions in P2

IEEE 1800-2023 16.5.1 and 16.9.3 define the sample and the comparison. The first subset accepts packed integral static variables and nets, constant selections, integral constants, and pure built-in integral operators over these operands. It supports declaration initializers that are elaboration-time constants. Other operand forms receive a positioned diagnostic.

- `$sampled(e)` evaluates the expression from the sampled values of its operands. At time zero a static variable contributes its declaration initializer if present, otherwise its type default. A net contributes its type default. At each later simulation time all operands come from the Preponed sample. Further Active, NBA or Reactive iterations at that time read the same sample. This function needs no clock.
- `$stable(e)` and `$changed(e)` compare that sample with the sample at the most recent **strictly earlier simulation time** with a qualifying clock edge. Before such an edge exists they compare with the default sampled expression. Compare all bits including X and Z. The results are complementary one-bit values. Repeated edges at one simulation time contribute one history sample. History advances even when control flow skips every call at an edge.
- The first history clocks are a single posedge or negedge on a statically bound one-bit signal, given explicitly or inferred from the enclosing procedural event control under 16.14.6. History belongs to the elaborated signal and clock bindings in their instance. Compound and guarded clocks, further clock inference, and the other sampled-value functions are deferred.

The draft SIR records each sampled input's instance, source declaration and fixed packed range, typed default sample, and internal current-sample slot. A clocked input additionally records the clock range, edge and internal previous-sample slot. The verifier checks source and destination bounds, types, clock width, and ownership of the internal destinations. Format 1 preserves the records through readback. The scheduler owns sampling and history. Expressions use their ordinary typed value operations on these samples.

### Module-scope single-clock properties

For the first concurrent subset, accept a module-scope `assert property` or `cover property` clocked on one statically bound one-bit positive edge. Accept a Boolean sequence, an overlapped implication between Boolean sequences (including a right-associated chain), and one non-overlapped implication between Boolean sequences. A Boolean sequence matches if its four-state expression is true. Preserve ordinary expression widths and signedness, comparisons, `inside`, `$isunknown` and `$onehot0`. Diagnose other temporal forms at their source position. IEEE 1800-2023 16.5.1, 16.7, 16.12.2 and 16.12.7.

At each recognized clock event, start an attempt. Use the Preponed sample for each property operand. Resolve the attempt in Observed. With `|->`, a matched antecedent starts the consequent on the same clock event. With `|=>`, it starts on the following clock event. An unmatched antecedent succeeds vacuously. Keep each pending attempt independent. Account separately for attempts, nonvacuous successes, vacuous successes, failures, disabled attempts and attempts still open at the end of a run. IEEE 1800-2023 16.12.7, 16.14.1, 16.14.3 and 16.14.8.

An optional `disable iff` reads current values, including NBA updates. A true condition at the start in Observed or at any time through completion disables that attempt. A pulse between clock events cancels an open consequent even if the condition has returned to false by the next clock. A disabled attempt performs no action. IEEE 1800-2023 16.12 and 16.15.

Schedule each selected action once in Reactive. Its ordinary variable reads see current values. Assertion failures execute the supplied fail action, or use the standard default error report. By default, successful assert and cover evaluations execute their supplied pass action, including vacuous successes. The separate counts retain the distinction when an assertion action control task suppresses an action. IEEE 1800-2023 16.14.1, 16.14.3 and 20.11.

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

### Type and instance coverage queries

With the default unmerged type coverage, `get_coverage` on a covergroup, point or cross returns the weighted mean of that item's percentages across the constructed instances of the declaration. The group query uses each instance's group weight. The point or cross query uses the corresponding item's weight. Both the type-qualified and instance-qualified calls select the declaration. The two optional integer outputs sum the covered and defined bin counts over the selected instances. A group counts its constituent points and crosses, including those with zero weight. The group form of `get_inst_coverage` counts just that instance's bins. A positive-weight group without any constructed instance returns zero percentage and zero counts. The implementation retains the counts with either value of `option.per_instance`. This slice supports statically declared nonnegative group weights and unmerged type coverage. IEEE 1800-2023 clauses 19.7, 19.8 and 19.11.

With `type_option.merge_instances=1`, union the bins of constructed instances of the same covergroup declaration. For the supported constant layouts, their bin names, order, thresholds and cross products are fixed at elaboration. Sum the hits of corresponding bins before testing the threshold and count each bin once. Compute the merged group percentage from the item percentages using their nonnegative `type_option.weight` values (default 1). The group counts sum the defined and covered bins of its items. A type with no constructed instances returns zero counts and percentage. By default an instance's `get_inst_coverage` returns this merged score. With `option.get_inst_coverage=1` it returns that instance's counts and percentage, using its ordinary item weights. Keep each instance's raw hits and percentage in the coverage file. IEEE 1800-2023 19.7, 19.7.1 and 19.11.3.

## The JSON format of coverage

### Functional counts in the first file

Use schema `kirimasim.coverage/1`. A document has the schema, the version of the coverage definitions, the identity of the elaborated design, the array of measured points and the array of unmeasured points with their reasons. For a regular functional bin the point records the kind (coverpoint bin or cross bin), the instance identity, the source point, the bin identity and its nonnegative integer hit count. Include measured bins with zero hits. Point identities distinguish multiple points at one source position and multiple instances of one type. A file writer orders points by their stable identities. Host paths, seed, scheduling tier and timestamps do not enter those identities.

### Merging functional coverage (approved 2026-12-04)

Merging adds hit counts for matching points of compatible designs and definition versions. A displayed score is recomputed from those sums with the original thresholds and weights. In particular two hits in different runs can satisfy one bin with a threshold of two. Reject incompatible design identities, definition versions, inconsistent definitions of one bin and duplicate point identities within a file. Merging completed runs does not create a transition across their boundary. The exact design fingerprint, dynamic-instance naming, writer option, SIR records and later kinds require a following proposal before a public writer is enabled.

### Functional file layout and instance identity

The first definition version is `functional-1`. `design` is lowercase SHA-256 of the canonical format-1 SIR bytes, including their final newline, with each string in the design's source-name table replaced by its zero-based decimal ordinal. Preserve source coordinates, declaration order and all executable strings, including a filename used by the design itself.

The JSON arrays are `instances`, `points` and `unmeasured`. For each item with zero bins, `unmeasured` has one entry containing `instance`, `point`, `kind`, `label`, `source`, `bins` (zero), `at_least`, `weight` and `reason` (`no-bins`). The item metadata and ordering are the same as for regular bin rows. With no such items the array is empty. Merging checks these entries against the item catalog and excludes them from the weighted denominator. A constructed instance has an `id`, its covergroup declaration name (`type`), its number of points and crosses (`items`), and its weighted instance `percentage`. An instance with zero group weight also records `"weight":0` so that merging can recompute a percentage with a zero denominator. Omission denotes a positive weight. The ID is an array of five unsigned integers: the constructor's body kind (0 for a process, 1 for a subroutine), body index within that kind, block index, instruction index, and zero-based construction number at that site. Independent construction sites count separately. A site inside a shared subroutine counts all calls that reach its construction instruction.

Emit one row for each regular bin, including zero hits. The fields are `instance` (the instance ID), `point` and `bin` (zero-based ordinals in declaration and elaborated bin order), `kind` (`coverpoint-bin` or `cross-bin`), `label` (the point or cross name), `source` (source table index, line and column), `bins` (the item's bin count), `at_least`, `weight` and `hits`. Order instances by numeric ID and rows by instance, point and bin. Counts are JSON integers in the unsigned 64-bit range. The threshold and bin count are positive.

Merge the union of constructed instances. Each input supplies the full catalog for each instance present in it. An absent instance contributes zero. Reject duplicate JSON members, repeated identities, incomplete catalogs, incompatible metadata and addition beyond the unsigned 64-bit range. Recompute each instance percentage from the summed bin counts and the stored thresholds and weights. A file with no constructed instances has three empty arrays. Write the destination atomically after validating all inputs.
