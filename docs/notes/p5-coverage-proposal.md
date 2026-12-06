# P5.5 proposal: the rest of functional coverage

[日本語](p5-coverage-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-05. Base: `main` with the covergroup slices of ASSERTION_COVERAGE_SPEC ("The coverage model" and "The JSON format of coverage"). Status: **approved 2026-12-05**, slice by slice, as the specifications took it in under the maintainer's standing approval of recommended options for P5 (2026-12-03, renewed for Claude Code on 2026-12-04): slices 1 to 4 in ASSERTION_COVERAGE_SPEC by `ed66eeef`, `e0e5d9dd`, `d51df27d` and `c586d3b5`. Written by Claude Code; each decision below was taken as recommended unless the maintainer said otherwise.

## Why

P5.5 is done when the coverage matrices pass on both tiers, the merge rule is tested and the measurements are recorded ([plan](p5-plan.md#p5-5)). Today covergroups run in modules, interfaces and classes, with integral coverpoints of explicit value and range bins, bin arrays, wildcard bins, automatic bins, `ignore_bins` and `illegal_bins`; crosses of two coverpoints with their automatic bins; sampling by `sample()`, with its formals, or on one unguarded edge of a static one-bit signal; instance and merged type queries; and the coverage file with its merge. The front diagnoses the rest of clause 19 at its place: `default` bins, bins with `with` or `iff`, set expressions, transition bins, crosses of other arities and their explicit bins, constructor arguments, covergroup inheritance, most options, other sampling events, the methods `start` and `stop` of points and crosses, `set_inst_name`, and the coverage system functions.

## What this proposal covers

Work items 1 to 4 of the plan, in four slices, each with its own matrix and record:

1. **Slice 1, bins (19.4, 19.5).**
   - `default` bins, which count the values no other bin of the point takes and do not enter coverage (19.5.1);
   - bins with a `with` clause and with set expressions (19.5.1.1, 19.5.1.2) whose values are constant, and bins with `iff`;
   - transition bins (19.5.2): sequences of items with `=>`, items that are values or ranges, the repetitions `[*n]`, `[*m:n]`, `[->m:n]` and `[=m:n]`, bin arrays of transitions, `default sequence`, and `ignore_bins` and `illegal_bins` of transitions; a transition does not cross `stop()` or the start of the run;
   - bin values with x or z, matched with `===` (19.5.4).
2. **Slice 2, crosses (19.6).**
   - crosses of any number of coverpoints, and of variables, which declare implicit coverpoints;
   - explicit cross bins with select expressions: `binsof(point)`, `binsof(point.bin)`, `intersect`, `!`, `&&`, `||` and `with`, and cross set expressions (19.6.1.4);
   - `ignore_bins` and `illegal_bins` of crosses (19.6.2, 19.6.3), and the automatic cross bins that remain.
3. **Slice 3, sampling, methods and options (19.3, 19.7, 19.8).**
   - a sampling event of any event expression that an event control takes (edges of expressions, `iff`, `or`, named events), with inputs that are any expression of the scope or the receiver, read when the event occurs;
   - covergroup constructor arguments, input and `ref`, read in bins, options, guards and the sampling event (19.3), and set expressions and `with` clauses that read variables at construction;
   - `start` and `stop` of coverpoints and crosses, and `set_inst_name`;
   - the options and type options of 19.7 and 19.7.1: `goal`, `comment`, `name`, `per_instance`, `cross_num_print_missing`, `detect_overlap` (a warning for each pair of overlapping bins), `cross_retain_auto_bins` and `strobe`; options that only shape reports are kept in the coverage file.
4. **Slice 4, results (19.9, 19.11, P10 M2b).**
   - `$get_coverage`, the overall coverage of all covergroup types;
   - `$set_coverage_db_name`, which names the coverage file when `--coverage` does not (`--coverage` wins);
   - the `cover property` and `cover sequence` directives of P5.4 in the coverage file, as the kinds `cover-property` and `cover-sequence` with their attempts and matches, merged by adding counts.

**Outside P5 (recorded in the exit record):** real coverpoints and tolerance ranges (19.5, `type_option.real_interval`), `type_option.strobe = 1` and `type_option.distribute_first = 1` (19.7.1), bins, `with` clauses and set expressions that read variables other than constructor arguments at construction, and constructor arguments that bins read without a constant actual or that a sampling event reads (amended 2026-12-05), the block events `@@(begin ...)` and `@@(end ...)` of a sampling event, `$load_coverage_db`, embedded covergroups that extend the covergroup of a base class (19.4.1), which need a construction chosen by the class of the object and one instance behind two names, and `default` and transition bins of coverpoints wider than 64 bits. No design of the plan uses them (UVM, the kirimasim-uvm-tests, CVA6).

## The engine

Each covergroup instance keeps, per point, the bins of its values and the states of its transition bins. `default` bins and transition bins are matched by the kernel against the sampled value, on both ways of sampling; the other bins keep the match bits of today. A transition bin is a sequence of items, each a set of values with a repetition; the kernel keeps, per instance and per bin, the set of positions reached by the sampled values so far, advanced at each sample. A position set is a bit set over the items with their repetition counters, so the cost per sample is the number of live positions. A cross bin is a predicate over the bins of its points, computed once at elaboration as the set of tuples of point bins it holds; sampling a cross is then the same lookup as today. Select expressions with `with` are evaluated at elaboration over the bins' values, as 19.6.1.2 defines them.

## SIR

The covergroup records keep their form (SIR_SPEC, "Functional covergroup records in format 1") and gains records for transition bins (their items, ranges and repetitions), for default bins, and for cross bins as tuples of point bins. Constructor arguments are the operands of the construction; bins that depend on them are laid out at construction. Format 1 keeps its schema number; the new fields are optional, so saved SIR of `main` loads unchanged.

## Tests and the oracle

- **The oracle.** A model of clause 19 in each generator, written from the text of the standard: the bins a declaration defines (19.5.1 to 19.5.7, 19.6.1), the hits a sequence of samples gives, and the coverage of 19.11. It shares no code with the front or the kernel.
- **The matrices.** Slice 1: bin form × value pattern × sampling (`sample()`, an event) × guard; slice 2: arity × select expression × exclusion; slice 3: event form × method × option; slice 4: the system functions and the file. Each cell compares the counts of the file, the queries and the reports with the model, on both tiers, from source and from saved SIR.
- **The merge rule.** tools/merge_coverage.py on files with each new kind, and the kinds of P5.4.
- **Unsupported forms** keep a positioned diagnostic, checked in `tests/cli/`.
- **Mutants** for each rule.

## Measurements

Samples per CPU second and resident memory with coverage off and on, for a design that samples covergroups of each kind on every clock; the cost of an idle covergroup on ordinary RTL.

## Specifications to amend

ASSERTION_COVERAGE_SPEC ("The coverage model" and "The JSON format of coverage"); SIR_SPEC (the covergroup records); SYSTEM_TASKS (the coverage system functions); CLI.md (`--coverage` and `$set_coverage_db_name`); UNSPECIFIED_BEHAVIOR (new entries where clause 19 leaves a choice: the order of `detect_overlap` warnings, a transition across `stop()`); CHANGELOG and the reference manual.

## Decisions

1. **The slices and their order: 1, 2, 3, 4 (recommended).** Bins and crosses are what testbenches write most; sampling and options come next; slice 4 closes the file of P10 M2b.
2. **Transition bins in the kernel, by position sets per instance (recommended),** rather than through the engine of P5.4: a transition bin is a sequence of value sets over the samples of one instance, with no clock of its own and no vacuity.
3. **Cross bins laid out at elaboration (recommended),** as sets of tuples of point bins, so that sampling a cross costs what it costs today.
4. **Outside P5: real coverpoints, block events, `$load_coverage_db`, covergroup inheritance, and `default` and transition bins of points wider than 64 bits (recommended),** recorded in the exit record with their place in P6.
5. **`$set_coverage_db_name` names the file only when `--coverage` does not (recommended),** so that a command line always decides where results go.
