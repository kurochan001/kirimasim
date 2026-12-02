# P5.3 proposal: executing randomize() (step 3)

[日本語](p5-randomization-execution-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-03. Base: branch `work/p53-step2` (steps 2a to 2d). Status: **proposal, waiting for the maintainer**.

## Why

Step 2 lowers the first slice to SIR as SIR_SPEC 5.11 gives it: rand fields, constraint sets with their rows, inline and variable sets, the mode fields and the front-made virtual methods `$pre_randomize_all`, `$post_randomize_all`, `$rand_mode_all` and `$constraint_mode_all`. Step 3 makes the VM execute `randomize` and `randomize.vars`. The approved texts (RANDOMIZE_SPEC, UNSPECIFIED_BEHAVIOR K4, K5, K7, SIR_SPEC 5.11) leave some points open that the execution has to decide, and step 2 met two that it decided provisionally; this proposal lists them with a recommendation each. Step 2 and 3 go to `main` together, after this is decided.

## Decided provisionally in step 2

1. **A hidden block's mode.** A block hidden by one of the same name in a derived class (18.5.2) shares the mode bit of the first declaration of that name in the class chain, so `obj.c.constraint_mode()` is the same through a handle of any class of the chain. *Recommendation: keep; add it to SIR_SPEC 5.11.*
2. **The values of the state.** A maximal part of a constraint that reads no random variable is a value of the state (RANDOMIZE_SPEC: taken when the call starts). In a class's blocks, a plain field of the object tree is read as a field row; anything else (a string comparison, `q.size()`, a static variable) is computed into a hidden field `$stateN` of the block's class by that class's `$pre_randomize_all`, after `pre_randomize` and the rand handles' hooks. In `with` and `std::randomize`, it is an extra operand of the instruction, computed by the caller after `$pre_randomize_all`. *Recommendation: keep; add it to SIR_SPEC 5.11 (the hidden fields and when they are computed).*
3. **When out-of-slice constructs are reported.** `kirima-constraint-unsupported` is reported for a class's constructs when its randomization is reached (a `randomize()` whose class chain or rand handles include it, or `v.rand_mode()` of such a variable), not for every class that declares them, as kirimasim reports other constructs where it reaches them (CLI.md 5). Without this, UVM's package would stop on `randc` in `uvm_sequence_library` even in designs that never randomize it. *Recommendation: keep; say so in RANDOMIZE_SPEC ("Not yet").*

## To decide for step 3

4. **Enumerations (18.3).** A random variable of an enumeration type takes only its named values. *Recommendation:* a set gets, per random variable of an enumeration type, an `inside` row of its named values that applies only while the variable is active (a state enumeration may hold any value, 18.3). This adds one optional field, `domains`, to the constraint set record of format 1 (SIR_SPEC 1: no existing document changes).
5. **x and z in the state (18.3).** Constraints take two-state values only; an x or z is illegal and "shall result in an error". *Recommendation:* when a value of the state taken by a call has an x or z bit, the call is a run-time error, `kirima-constraint-unknown`, naming the place of the value, and the run ends as for other run-time errors. A four-state random variable gets two-state values.
6. **Division and modulo by zero in a constraint.** SystemVerilog gives x, which 18.3 does not allow in constraints. *Recommendation:* the rows follow SMT-LIB's bit-vectors (`bvudiv`, `bvurem`, `bvsdiv`, `bvsrem`), which the solver uses: unsigned, `x / 0` is all ones and `x % 0` is `x`; signed, `x / 0` is -1 for `x` at or above 0 and 1 below it, and `x % 0` is `x` (signed `%` has the dividend's sign); so kirimasim's own evaluation (K7) and the solver agree. A new UNSPECIFIED_BEHAVIOR item, K8.
7. **Widths.** The prototype adapter takes variables of 1 to 64 bits. *Recommendation:* in the first slice, random variables and every row are at most 64 bits wide; a wider one is `kirima-constraint-unsupported` at its place.
8. **Without Z3.** Z3 is still off by default until the measurements of P5.2's plan. *Recommendation:* kirimasim's own evaluation needs no solver, so a call within K7's bound of 16 random bits runs in every build; a call beyond it in a build without the adapter is a run-time error, `kirima-randomize-no-solver`. Z3 is turned on by default when the measurements pass, as decided on 2026-12-02.
9. **Where the solver interface lives.** CLAUDE.md lets `kernel` see only `solver_adapter`'s C++ interfaces. *Recommendation:* the interface header (`kirimasim/solver_adapter/bitvector.h`, which names no solver) becomes a header-only library built in every configuration, with an abstract `Solver` that makes problems; the driver gives the Context the Z3 solver when built with it; the VM builds the problem from the rows and asks it only whether partial choices can be completed (RANDOMIZE_SPEC).
10. **Uniform draws.** *Recommendation:* a uniform choice among `n` items takes a 64-bit draw of the object's generator (or of the process's, for `std::randomize`) and rejects draws at or above the largest multiple of `n`, so no item is favoured; one draw per choice otherwise.
11. **`dist` and `solve ... before` within the bound (K7).** *Recommendation:* each legal combination is weighted by the product of the weights its `dist` items give it (`:=` the weight, `:/` the weight divided by the range's size); with `solve a before b`, `a`'s value is chosen first among the values that some legal combination has, every such value alike except for the weights of `a`'s own `dist` items (so the example of 18.5.10 gives 1/2), then the rest among the legal combinations with that value. A `dist` holds when the value is in one of its ranges; the weights act only in the choice. Without `dist` and `solve`, every legal combination has the same weight (18.5.9).
12. **Soft constraints (18.5.13).** *Recommendation:* the hard constraints first; then each soft item, from the highest priority (the inline set's, then a derived class's, then later items) to the lowest, is kept if the constraints kept so far and it can still be met together, and dropped otherwise. A contradiction is reported only if the hard constraints alone cannot be met.

13. **A variable beyond the bound (K7).** K7 chooses each variable "uniformly among the values that can still be completed", with about two solver questions per bit. A uniform choice among the completable values needs their count, which those questions do not give. *Recommendation:* draw a value uniformly over the variable's whole range, take it if the choices so far with it can be completed, and otherwise the next completable value above it (wrapping to the lowest), found by bisection over ranges, so each completable value is chosen with the probability of the gap below it; say so in K7, which already calls the method an approximation.

14. **`--randomize-fail=error` (CLI.md 2.3).** CLI.md names the option but not what the error does. *Recommendation:* the failure ends the run as a run-time error of the design (exit code 2), as `--cond-x=error` does; under the default `warn`, the warning `kirima-randomize-failed` names the blocks and the call returns 0.

15. **The variables of `std::randomize`.** `randomize.vars` takes a reference per variable, and a reference does not carry the type of what it refers to, so the VM cannot tell a variable's width when no constraint names it. *Recommendation:* the variable set records its variables' types in one more optional field of format 1, `variableTypes` (with item 4's `domains`, no existing document changes). Until it is decided, `std::randomize` stays unexecuted on the branch.

## What step 2 shows for UVM

With step 2, UVM's short sets reach 5 places, all outside the first slice (measured on the branch, 2026-12-03): random dynamic arrays in `uvm_reg_item` and in TLM's `uvm_tlm_generic_payload` (4) and a `foreach` constraint in `uvm_mem_mam` (1). They are reached because a `randomize()` through a handle of `uvm_sequence_item` or of its bases may randomize any class derived from it. So the first slice alone does not let the package run; random dynamic arrays with their sizes and `foreach` (a later slice in RANDOMIZE_SPEC) come next for P5.1's checkpoints.

## Specification changes

SIR_SPEC 5.11 (items 1, 2, 4, 15), RANDOMIZE_SPEC (items 3, 7 to 12, 14), UNSPECIFIED_BEHAVIOR K7 (item 13), CLI.md 2.3 (item 14), UNSPECIFIED_BEHAVIOR (K8 for item 6; names `kirima-constraint-unknown` and `kirima-randomize-no-solver`), CLAUDE.md's table (item 9: the interface library).

## Recommendation

Approve items 1 to 15 as recommended, and plan random dynamic arrays and `foreach` as the next slice.
