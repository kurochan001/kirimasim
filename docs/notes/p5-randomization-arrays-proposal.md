# P5.3 proposal: random arrays and foreach (the second slice)

[日本語](p5-randomization-arrays-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-03. Base `02bc597e`. Status: **approved by the maintainer on 2026-12-03**, as recommended. It builds on the first slice (steps 1 to 3, on branch `work/p53-step2`, whose step 3 proposal is [here](p5-randomization-execution-proposal.md)).

## Why

With the first slice, UVM's short sets reach 5 places, all outside it ([step 3 proposal](p5-randomization-execution-proposal.md), "What step 2 shows for UVM"):

- `rand uvm_reg_data_t value[]` in `uvm_reg_item`, with `constraint max_values { value.size() > 0 && value.size() < 1000; }`;
- `rand byte unsigned m_data[]` and `m_byte_enable[]` in `uvm_tlm_generic_payload`, and `rand uvm_tlm_extension_base m_rand_exts[]`, an array of handles;
- `foreach (in_use[i]) !(start_offset <= in_use[i].Xend_offsetX && ...)` in `uvm_mem_mam_policy`, over a queue of the state whose elements are handles.

They are reached because a `randomize()` through a handle of `uvm_sequence_item` may randomize any class derived from it. RANDOMIZE_SPEC lists random arrays, their sizes and `foreach` among the later slices; this proposal makes them the second slice, so that the package runs and P5.1's checkpoints can be judged.

## What the second slice covers

- **Random arrays (18.4).** `rand` dynamic arrays and queues, and fixed-size unpacked arrays, of the first slice's element types (integral, up to 64 bits) or of class handles. Every element of an integral array is a random variable; the objects of a handle array's elements that are not null are randomized with the one that holds them (18.4.1), and the handles are never changed.
- **Sizes (18.4).** `a.size()` in constraints. When some active constraint reads a dynamic array's or queue's size, the size is a random variable and the array is resized as 18.4 says: a dynamic array as `new[n](a)` keeps the first elements, a queue grows or shrinks at its back with default values, new handle elements are null; then every element is randomized. Otherwise the size is unchanged.
- **foreach (18.5.7.1).** `foreach (a[i, ...]) ...` over a random array or an array of the state, with loop variables in index expressions and predicates; a predicate of loop variables, sizes, constants and state values is a guard (18.5.12), so an out-of-range index it excludes creates no constraint; any other index out of range is a run-time error.
- **Not in this slice:** array reduction methods (`sum` and others), `unique`, `randc`, associative arrays (whose sizes and indices are not random, 18.4), `foreach` over an array inside another array's `foreach` when the inner array is of the state.

## The order: sizes first (18.5.7.1)

18.5.7.1 says size constraints are solved first and iterative constraints next, and a size is a value of the state inside the `foreach` of its array. *Recommendation:* a call chooses in two phases. First the sizes, with the constraints that read no element (the others left out), each size chosen uniformly among its values that those constraints allow, as K7 chooses; then, with the sizes fixed and the arrays resized, every `foreach` is unrolled and the elements and the other variables are chosen with all the constraints. If the second phase cannot meet them, the call fails as K5 says, as 18.5.7.1 warns it may ("this implicit ordering can cause the solver to fail").

## A bound on sizes

A size that only `a.size() > 0` constrains can be any int. *Recommendation:* a size whose legal values are not bounded by at most 65536 (counted by the constraints of the first phase) is a run-time error, `kirima-randomize-size`, naming the array, rather than an array of up to 2^31 elements. 65536 covers UVM's `< 1000` and the standard's examples.

## The encoding (SIR_SPEC 5.11)

- **Random fields** may be dynamic arrays, queues and fixed-size arrays of the element types above.
- **Rows** gain three kinds: `Size` (the size of an array named by a path), `Element` (an element of an array named by a path, at an index row), and `Loop` (the k-th loop variable of the enclosing `foreach`).
- **Items** gain the loops that enclose them: each loop names its array (a path, random or of the state) and its dimension. The VM unrolls them when it binds a call: an item is bound once per tuple of indices, with its `Loop` rows taken as those indices.
- **The state inside a loop.** A part of a constraint that reads no random variable but reads a loop variable (`in_use[i].Xend_offsetX`) cannot be one hidden field. *Recommendation:* `$pre_randomize_all` computes it for each index into a hidden queue field, and the row reads the element of that queue at the loop's index, so the VM still evaluates no SystemVerilog expression.

## Tests

The mechanism matrix grows: the array kind (dynamic, queue, fixed, of handles) × size constrained or not × `foreach` forms (element ranges, neighbours with a guard, a state array) × the places of the call; distribution tests of a size `inside {[1:10]}` (each 1/10) and of a `foreach` over a size chosen first; and UVM's three classes as they are.

## Specification changes

RANDOMIZE_SPEC (the second slice, the two phases, the bound on sizes), SIR_SPEC 5.11 (the fields, rows and loops above), UNSPECIFIED_BEHAVIOR (the bound; the run-time error of an index out of range).

## Recommendation

Approve the scope, the two phases, the bound of 65536 and the encoding as written, after the step 3 proposal.
