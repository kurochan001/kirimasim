# P5.3 proposal: the SIR of constrained randomization (step 2)

[日本語](p5-randomization-sir-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-03. Base `b9c6dc4c`. Status: **approved by the maintainer on 2026-12-03**, as recommended below. SIR_SPEC 5.11 gives the encoding.

## Why

The approved [first slice](p5-randomization-proposal.md) and RANDOMIZE_SPEC say what is randomized and that `front` lowers random variables and constraints to a form in SIR that names no solver; SIR_SPEC must give that form before step 2 lowers anything. This proposal is that encoding. It changes SIR (format 1, by the rule of section 1); the kernel, the VM and `solver_adapter` follow in step 3.

## The encoding

**Random variables.** A class field gets a flag, `rand`, in the class table. In the first slice only fields of integral types (packed vectors, enumerations, packed structures) with no dimensions, and handles of class type, may have it; the verifier holds that.

**Modes.** `rand_mode` and `constraint_mode` (18.8, 18.9) are state of each object. `front` gives each class that declares random variables or constraint blocks two hidden fields, `$rand_mode` with one bit per random variable it declares and `$constraint_mode` with one bit per block it declares, all ones when the object is made. The calls `v.rand_mode(b)`, `obj.rand_mode(b)`, `v.rand_mode()` and `obj.c.constraint_mode(b)` are ordinary reads and writes of those fields, so no new instruction carries them, and a copy of an object copies its modes.

**Constraint expressions.** A design-wide table of expressions, each row a node: a constant; a random variable; a state value; or an operator with operand rows. A random variable is named by a path from the randomized object: the fields of `rand` handles followed, then the field, each a class field identifier; for `std::randomize` it is the k-th referenced variable. A state value is a field of the object tree that is not random, a slot, or the k-th extra operand of the instruction (the caller's values in `with`). Every row has a fixed integral type. The operators are those of the slice at fixed widths: arithmetic, bitwise and shifts, the six comparisons (signed or unsigned by the row types), the Boolean `&&`, `||`, `!` and `->`, the conditional, part selection, concatenation, zero and sign extension, `inside` (a list of values and closed ranges), and `dist` (a list of values or ranges with `:=` or `:/` weights). `front` evaluates SystemVerilog's width and sign rules (11.6, 11.8) and writes every extension, so no row converts implicitly.

**Constraint sets.** A class with random variables or constraint blocks has a *constraint set*: its class, the set of its base class if any, the hidden mode fields, its random variables in declaration order, and its blocks in declaration order. A block has a name, its bit in `$constraint_mode`, and items, each an expression row with a `soft` flag and, for soft items, a priority (18.5.13: later items win). `solve a before b` is a list of pairs of random variables. A block whose name a derived class's set also declares is hidden by it when the sets of a chain are gathered (18.5.2). Each `randomize() with {...}` has an *inline set* of its own, with no class, whose items are evaluated after the object's.

**Instructions.**

- `%r:s2<32> = randomize !kInline, <class value>, <state operands>...` randomizes the object's dynamic class: the VM gathers the sets of its class chain and of its `rand` handles' objects, drops the variables and blocks whose mode bits are off, adds the inline set (or `!k-` for none), solves through the kernel's interface, writes the chosen values, and gives 1; with no solution it writes nothing and gives 0 (K5). A null handle is a run-time error.
- `%r:s2<32> = randomize.vars !k, <ref>..., <state operands>...` is `std::randomize`: the referenced variables are the random variables of the set.
- `pre_randomize` and `post_randomize` (18.6.2) are not part of the instructions. For every class with random variables or `rand` handles, `front` makes two virtual methods, `$pre_randomize_all` and `$post_randomize_all`, that call the class's `pre_randomize` (or `post_randomize`) and then those of the non-null `rand` handles' objects; it emits a call of the first before `randomize` and of the second after it when the result is 1. A class that overrides `pre_randomize` changes what the virtual call reaches, so the hooks follow the object's dynamic class without the VM calling methods from inside an instruction.

**Verifier.** Expression rows are typed and acyclic, operands have the widths their operators need, random-variable paths follow `rand` handle fields to `rand` fields of the slice, state operands exist and have the row types, a set's base is the set of the class's base, mode fields are the class's hidden fields with the right widths, and the instructions name sets of the right kind (a class set reached from the operand's static class, an inline set, or a variable set) and give `s2<32>`.

**Text form.** Format 1 gains records for expression rows and sets, and the field flag `rand`, written and read like the existing records (`records.def`); `tools/sir_schema_drift.py` checks them.

**Tiers.** Bodies with `randomize` stay on the VM (CODEGEN_SPEC eligibility, as for other instructions it does not translate).

## What step 2 then does

`front` lowers `rand` fields, constraint blocks, inline constraints, `rand_mode`, `constraint_mode`, the hooks and the calls to this form, and reports `kirima-constraint-unsupported` at the place of anything outside the slice. Step 2 stays on its branch and goes to `main` together with step 3, which gives the VM the solver, so `main` never lowers a randomization that it cannot solve.

## Specification changes

SIR_SPEC: a new section "Constrained randomization (approved ...)" with the encoding above, the `rand` field flag in the class table (section 4), the records in section 9, and the checks in section 10. The op inventory and the format-1 contract gain `randomize` and `randomize.vars`.

## Recommendation

Approve the encoding as written.
