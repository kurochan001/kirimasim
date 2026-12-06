# P5.4 proposal: sequences, properties and one engine of attempts

[日本語](p5-sva-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-04. Base: `main` with the module-scope single-clock subset (ASSERTION_COVERAGE_SPEC, "Module-scope single-clock properties"). Status: **approved 2026-12-05**, slice by slice, as the specifications took it in under the maintainer's standing approval of recommended options for P5 (2026-12-03, renewed for Claude Code on 2026-12-04): slices 1 to 3 in ASSERTION_COVERAGE_SPEC by `b545e86a`, `3c5ff205` and `d73e0953`, and `de7f89db` moved the gating expression of `$past` outside P5. Written by Claude Code; each decision below was taken as recommended unless the maintainer said otherwise.

## Why

P5.4 is done when the CVA6 constructs run, the operator matrices pass on both tiers and the measurements are recorded ([plan](p5-plan.md#p5-4)). The CVA6 constructs run. The operators of work item 3 do not: today's engine (`Scheduler::evaluateProperty`) keeps at most one pending attempt and knows a Boolean, a chain of `|->` and one `|=>`. Every other temporal form is reported as unsupported at its place.

## What this proposal covers

Work items 3 and 5 of the plan, in three slices, each with its own matrix and record:

1. **Slice 1, sequences and properties.** In a module, interface or program, at module scope, with one clock:
   - sequences: `##n`, `##[m:n]`, `##[m:$]`, `[*n]`, `[*m:n]`, `[*]`, `[+]`, `[=m:n]`, `[->m:n]`, `and`, `or`, `intersect`, `within`, `throughout`, `first_match`, and named sequences with arguments;
   - properties: a sequence (weak in `assert` and `assume`, strong in `cover`, 16.12.2), `strong`, `weak`, `not`, `and`, `or`, `implies`, `iff`, `|->`, `|=>`, `#-#`, `#=#`, `if`/`else`, `case`, `nexttime`, `s_nexttime`, `always`, `s_always`, `eventually`, `s_eventually`, `until`, `s_until`, `until_with`, `s_until_with`, `sync_accept_on`, `sync_reject_on`, and named properties with arguments;
   - directives: `assert`, `assume` (checked as an assertion, 16.14.2), `cover property` (each successful attempt), `cover sequence` (each match, 16.14.3) and `restrict` (not checked in simulation, 16.14.4);
   - `default clocking` and `default disable iff` (14.12, 16.15);
   - the sampled-value functions in properties: `$sampled`, `$past` with its number of ticks and gating expression, `$rose`, `$fell`, `$stable`, `$changed` (16.9.3), on the property's clock. *Amended on 2026-12-05 (Claude Code, under the standing approval):* the gating expression of `$past` moves outside P5. It is diagnosed at its place and recorded in the P5 exit record: no design of the plan uses it (CVA6, UVM), and it needs a gate evaluated at each edge in the history of a sampled input, a change of the format-1 record that is better made with the other clocking work of P6.
2. **Slice 2, local variables.** Local variables of sequences and properties, match items with assignments and subroutine calls (16.10, 16.11), and the sequence methods `triggered` and `matched` (16.13.6).
3. **Slice 3, control and results.** The assertion control tasks of 20.11 (`$asserton`, `$assertoff`, `$assertkill`, `$assertcontrol` and the action controls), and how failures count in the result file and toward `--fail-on-error` (work item 4).

Outside P5 (recorded in the exit record): asynchronous `accept_on` and `reject_on` (16.12.14), recursive properties (16.12.17), multiply clocked sequences and properties (16.13), concurrent assertions inside procedures (16.14.6), the inferred clocking functions (16.14.7), `expect` (16.17) and the global clocking functions (`$past_gclk` and the others, 16.9.4). Clocking blocks (work item 6) get their own proposal.

## The engine

**Progression.** An attempt is a residual property: what remains to be shown from the next clock event on. At each clock event in Observed, every pending attempt's residual is rewritten with the sampled values of that event, following the derivative of a sequence and the progression of a property. A residual that becomes true succeeds, one that becomes false fails, and any other stays pending. A sequence step uses these rules, where `d(r)` is `r` after one clock event and `ν(r)` says that `r` has matched:

- a Boolean `b` becomes the empty match if `b` is true at the event, and no match otherwise;
- `r ##1 s` becomes `d(r) ##1 s`, together with `d(s)` when `ν(r)`; `r ##0 s` (fusion) becomes `d(r) ##0 s`, together with `d(s)` when `ν(d(r))`;
- `or` takes both, `intersect` steps both and matches when both match, `first_match(r)` becomes a match and drops the rest when `ν(d(r))`;
- the other forms are rewritten to these, as 16.9 and Annex F define them: `##[m:n]`, repetition, `and` (`(r ##1 1[*0:$]) intersect s` or the converse), `within`, `throughout`, `[=]` and `[->]`.

Properties step the same way, with constants for decided parts. Overlapped implication ignores an empty match of its antecedent; a nonoverlapped one starts its consequent at the current event after an empty match (16.12.7). The rules come from Annex F, which is normative, and the matrix checks them against an oracle written from Annex F independently (below).

**Sharing.** Residuals are nodes of one graph per property, made unique by their structure, with `or` and `and` flattened, sorted and deduplicated. Attempts that reach the same residual share it, so a clock event steps each distinct residual once, and each Boolean leaf is evaluated at most once per event. A property whose live residuals pass 65,536 nodes ends the run with the design error `kirima-assert-limit`, naming the property; regular sequences stay far below it, and the limit stops an unbounded growth from consuming memory.

**Vacuity.** A decided residual is one of four constants: true or false, each vacuous or not. The rules of 16.14.8 and F.5.3.3 combine them: a sequence is nonvacuous, `not` keeps the vacuity, `and` and `or` are nonvacuous if either side is, an implication is nonvacuous if some end point of its antecedent starts a nonvacuous consequent, and so on for each operator. An attempt is decided when its truth is, and its vacuity is what is known then; a part still pending at that moment counts as vacuous. The standard defines vacuity on whole evaluations and does not say when a simulator reports one; this choice is a new row of UNSPECIFIED_BEHAVIOR (L7). A success that is vacuous counts as such, and the pass action runs for it as today.

**Where it runs.** The engine is in `kernel` (`src/kernel/assertion.cpp`), replacing today's single pending slot; the binding gives it the compiled graph, and the VM evaluates the Boolean leaves as today, from the Preponed samples. Disable conditions, Reactive actions, counters and `--assert-incomplete` keep their present rules. The native tier keeps the property's process on the ordinary path, as now.

## SIR

The descriptor keeps its form (SIR_SPEC, "A module-scope concurrent property"), and its fifth operand, today `now` or `next`, becomes a program: a text in prefix form over the predicate guards that follow, such as `(ovl (cat 1 3 (b 0) (b 1)) (seq weak (rep (b 2) 1 $)))`. `now` and `next` stay valid as the two programs they stand for, so saved SIR of `main` loads unchanged. The grammar, with one node per operator of slice 1, goes into SIR_SPEC; the verifier parses the program, checks each predicate index and each bound, and checks that a sequence of a sequential property and an antecedent attached to a match item cannot match empty only (16.12.22). Format 1 needs no new record. Slice 2 adds local variables as typed slots of the property's process and match items as guard subroutines with assignments.

The sampled-value functions use `SampledInput`, which gets a depth: `$past(e, n)` keeps the last `n` samples of `e` at the property's clock, and `$rose`, `$fell`, `$stable` and `$changed` keep one.

## Tests and the oracle

- **The oracle.** `tools/gen_sva_operator_matrix.py` holds a reference evaluator written from Annex F, by another method than the engine: it computes, for a finite trace of sampled values, the set of match intervals of each sequence by dynamic programming over the trace, and the value and vacuity of each property attempt by the recursive definitions: tight satisfaction (F.5.2), neutral, weak and strong satisfaction by finite words (F.5.3.1, F.5.3.2) and vacuity (F.5.3.3). It shares no code with the engine.
- **The matrix.** Operator × operand shape (a Boolean, a sequence of length one, of fixed length, of a range, with an empty match) × trace (fixed seeds, 24 to 64 clock events, including resets of `disable iff`) × directive (`assert`, `cover property`, `cover sequence`). Each cell compares the per-attempt counts and the order of pass and fail actions with the oracle, on both tiers, from source and saved SIR. Rule tables that a person checks list, per operator, the clause, the rewrite and the expected vacuity (TEST_SUITE, "rule tables").
- **Unsupported forms.** The forms outside the slice keep their positioned `unsupported: ... (not implemented yet)` error, checked in `tests/cli/`.
- **A sample from other simulators.** The plan asks to try Icarus Verilog 13.0 and Verilator 5.054 on a sample. Both are run on the matrix's designs; the forms they accept and the cells where they agree are recorded, as information only.
- **Mutants** for each rewrite rule, and the CVA6 checkpoint run again.

## Measurements

Attempts per CPU second for three properties (a Boolean, `a ##[1:4] b`, `req |-> ##[1:$] ack`), assertions on and off on CVA6 as before, and the number of distinct residuals per property in the matrix.

## Specifications to amend

ASSERTION_COVERAGE_SPEC ("Assertion operators and when they are evaluated": the operators, the engine's rules, vacuity, `kirima-assert-limit`); SIR_SPEC (the program of the descriptor); UNSPECIFIED_BEHAVIOR (L1, L2, L4, L5 and L6 marked in force; new L7 for when vacuity is decided); CHANGELOG and the reference manual.

## Decisions

1. **The engine: progression of residuals in `kernel`, shared between attempts (recommended),** rather than one automaton per property built at elaboration. Progression covers every operator of slice 1 with one set of rules and needs no construction that can blow up before the run; sharing keeps the cost per event near that of an automaton for the properties that designs use.
2. **SIR: a program in the descriptor (recommended),** rather than a new record. The descriptor already carries the guards and actions, and saved SIR of `main` stays valid.
3. **The slices and their order: 1, 2, 3 (recommended).** Slice 1 is the operator matrix of the exit condition. Slice 2 is needed by UVM-style checkers with local variables. Slice 3 closes work item 4.
4. **Outside P5: asynchronous aborts, multiple clocks, procedural concurrent assertions and global clocking (recommended),** recorded in the exit record with their place in P6.
5. **Vacuity decided with the truth (L7, recommended),** so an attempt is reported once, when it is decided.
6. **A limit of 65,536 residual nodes per property (recommended).**
