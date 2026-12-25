# Values, writes and delays in VPI (part V8)

[日本語](vpi-values-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-25. Status: **approved 2026-12-25** under the maintainer's standing approval of recommended options. This is part V8 of the [object model of VPI](vpi-object-model-proposal.md) and plans the rest of [#273](https://github.com/kurochan001/kirimasim/issues/273). The arguments of system tasks, which belong to the same part, are done. Clauses are those of IEEE 1800-2023.

## What is missing

The objects are there since parts V1 to V7, but some of them have no value yet, cannot be written, or give their delays only as the source wrote them.

| Objects | What an application asks | Tests of kirimasim-tests | Clauses |
| --- | --- | ---: | --- |
| Operations, calls, continuous assignments and their bits | The value, and a callback when it changes | 11 | 37.3.5, 37.47, 37.59, 38.15 |
| Parts of nets, elements of arrays of nets, terminals of primitives | Force, release, a written value, a callback; strengths | 13 | 38.34, 38.36.1 |
| Elements of dynamic arrays, queues and associative arrays | Writing them, going through them, and elements that are strings, reals or structures | 4 | 37.17, 37.22 |
| Primitives, input ports, `min:typ:max` | The delays in use, and writing them | 10 | 37.13, 37.35, 38.10, 38.32 |

## The design

**The front end makes the function that evaluates an expression.** The meaning of an expression is decided in one place, `Lowerer::lowerExpr`. So the value of an object that is an expression comes from a function that this place makes, not from a second evaluator that walks the rows of the model.

```
row of the operation ──▶ value function (SIR) ──▶ VM runs it when the application asks ──▶ vpi_get_value
                                   │
                                   └── what it reads ──▶ kernel watches these for cbValueChange
```

The arguments of an application's system task have such functions already, and so have the conditions of module paths. An expression with side effects, such as `i++` or a call that writes, has its side effects each time an application reads the value, as 37.3.5 requires.

**A continuous assignment has the value that it drives now**, after its delay, and not the value of its right-hand side (37.47). The kernel keeps this value for each driver, to resolve the net.

**A force has one rule for a whole net and for a part.** The override that `force` statements use is kept for each bit. VPI gets the same entry, for the bits that the handle names.

## Decisions

| Question | Recommended | Reason |
| --- | --- | --- |
| Which expressions get a value function? | **Those that a run can evaluate at any time**: they name nothing automatic, no property of `this` and no assertion variable | The others have a value only inside a frame that is running. A read fails with a reason |
| Functions for all these expressions, or on request? | **All, when a library is loaded**, as with the rows. The time and memory of Ibex are measured; above 10% more, the inner operations of an expression lose theirs | The front end has ended when the application asks |
| A callback on an expression with side effects | **Refused** | Each check for a change would have the side effects |
| Writing with `vpiStrengthVal` to a scalar net | **Provided** | 38.34 forbids it for vectors only |
| Writing the delays of primitives | **Only with an option**, which also covers paths between modules. `--vpi-path-delays` has not been released, and becomes `--vpi-delays` | A gate whose delays can change runs slower. Two options would say the same thing twice |
| `mtm_flag` | **The three values as written**, for a delay written as `min:typ:max`; the same value three times for any other | 38.10. The run goes on with the one that `--mintypmax` chose |

## The order

| Step | Content | Done when |
| --- | --- | --- |
| V8a | Values of expressions and continuous assignments, with callbacks | A matrix of the operators × containers × the ways to ask, against the value that the design itself prints |
| V8b | Writes to parts of nets and elements of net arrays, strengths, callbacks on whole arrays | A matrix of the shapes of the object × the modes of writing, against the same `force`, `release` and driver changes in the design |
| V8c | Elements of containers | A matrix of the containers × types of elements × reading, writing, going through |
| V8d | Delays of primitives, continuous assignments and input ports, and `min:typ:max` | A matrix of the primitives × the number of delays × what is written, against a design with these delays in the source |

Each step measures Ibex with an idle library, as before.

## Results

| Step | Date | Checked | Tests of kirimasim-tests that pass, of 426 | Cost of an idle library on Ibex |
| --- | --- | --- | ---: | --- |
| V8a | 2026-12-25 | 97 forms of expression and 26 places, each with its parts: the value during a call and at the end of the time step, and a callback on each change, against what the design prints; the formats, side effects, uses, calls, strengths of drivers, and what a request must leave alone: 343 cases in both tiers and from a saved design (`cli/vpi_expressions`) | 266 (before: 256) | +6.9% instructions, +3% memory |
| V8b | 2026-12-25 | 10 shapes of nets with 13 kinds of drivers, each part by every way to its handle: forces, releases and deposits, 13,910 comparisons of values, strengths and events with a net that the statements write; strengths written and read, callbacks on strengths and arrays, strings, concatenations, arrays at once, and what is refused: 138 designs in both tiers and from a saved design (`cli/vpi_writes`) | 281 (before: 266) | No change |
| V8c | 2026-12-25 | Containers of every kind, alone and in one another, in 6 places, with 17 types of element, reached in every way: 422 designs with 104,216 comparisons of names and values with what the design prints, writes at once and later, and 96 random sequences of changes that callbacks follow, in both tiers and from a saved design (`cli/vpi_containers`). Class variables in every place as arguments (`cli/vpi_class_objects`) | 283 (before: 281) | +1% instructions, +0.6% memory |
| V8d | 2026-12-25 | Module paths, timing checks, gates, switches, UDPs, continuous assignments, delay controls and ports: every number of delays × `mtm_flag` × `pulsere_flag` × type of time × 5 ways to write `min:typ:max` × `--mintypmax`, read; 34 designs that write to paths, checks, primitives and ports, with each of the three, in a run whose changes and violations show the delays in force; what is refused, the time before the run, and `$sdf_annotate` after a write: 137 designs, 91,787 lines of delays, messages and changes, in both tiers and from a saved design (`cli/vpi_object_delays`) | 288 (before: 283) | No change. With `--vpi-delays`, compiling Ibex and running one cycle takes 59% more instructions and 32% more memory |

An expression whose evaluation cannot fail shares one function with its parts. On Ibex, 1,709 functions serve 2,277 objects.

**What V8a found**

| Found | Cause |
| --- | --- |
| A value-change callback gave a `shortreal` and a two-state member a wrong value (#374) | The bits of the change were laid over a value that was already converted |
| A request on a null handle ended the run, and a function called for a request counted as covered | A request ran as a part of the design. It now has a mark that these places look at |
| A select with an index that changes followed one element only | It was the object of an element. It is now an expression |

**What V8c found**

| Found | Cause |
| --- | --- |
| With a library, a queue of queues of vectors stopped with an internal error (#376) | The packed ranges of the innermost element were checked against the outermost one |
| A library could write the sampled inputs of a clocking block (#378) | Only the argument of a system task knew that nothing but the clocking event writes them |
| An argument declared `const ref` could be written through its frame, though not as an argument of a system task | The frame looked at the declaration, and the mark stands on the reference |
| A dynamic array of a running activation, as an argument, had one element | It was described by a constant. It is now the container itself |

**What V8d found**

| Found | Cause |
| --- | --- |
| The delay of `#((0.9) * 1)` read as two delays, 0.9 and 1 | The operands of any operation counted as delays. Now only those of a list of delays do |
| With `parameter int d = 1:2:3` and a `defparam` that made it 8, the three values were 1, 2 and 3 | They were read from the declaration. A value from a `defparam` now is one value |
| An input port that an application asked for before the run kept no delay | The rows of its load points were looked up once, and the run makes them. They are now looked up at each use |
| The limits of a timing check stayed as an application had written them after `$sdf_annotate` changed them | The VPI object held a copy. It now asks the kernel, and keeps only the three values that it wrote itself |

## Not in this part

- The definitions and tables of UDPs (37.36), attributes (37.83), the names of the library, cell and configuration of an instance, and the devices of interconnect delays. These are objects, not values. A part of their own (V10) follows V9.
- What kirimasim does not support in the design itself: `ref` ports, nets of nettypes, `interconnect`, nets of unpacked structures, untagged unpacked unions. 27 tests wait for these.
