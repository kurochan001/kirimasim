# The object model of VPI

[日本語](vpi-object-model-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Status: **approved 2026-12-24** under the maintainer's standing approval of recommended options. It is the step "VPI" of the [order of work](feature-gaps.md#order-of-work) and plans issues [#265](https://github.com/kurochan001/kirimasim/issues/265) to [#273](https://github.com/kurochan001/kirimasim/issues/273). Clauses are those of IEEE 1800-2023.

## Why

A C program can find the instances, nets and variables of a design through kirimasim's VPI. It cannot ask what drives a net, walk the statements of a process, or read the type of a variable. In [kirimasim-tests](https://github.com/kurochan001/kirimasim-tests), 421 tests of the nightly run of 2026-12-23 did not match, nearly all of them for that reason:

| What stops the test | Tests |
| --- | ---: |
| A name of Annex K or M that the headers lack (the C file does not compile) | 347 |
| The output differs | 70 |
| An error that is reported another way | 4 |

With every name defined, 20 of the 421 match, 58 stop at a construct that kirimasim reports as unsupported, and about 300 ask for objects, callbacks or values that it does not provide. They ask for many things: half of these tests use four or more names that the kernel does not know. Adding one object kind at a time by hand would put a branch for each into the kernel. This proposal adds one mechanism instead.

## The design

**One graph, made in one place.** The front end describes the design as rows. A row is one object of clause 37: its type, its name, its place in the source, its properties, and its relations to other rows or to declared objects. One builder in `front` makes them from slang's tree. The kernel stores the rows and answers `vpi_get`, `vpi_get_str`, `vpi_handle` and `vpi_iterate` from them, without knowing what an `if` statement or a gate is.

```
slang's tree ──▶ front: object_model.cpp ──▶ SIR: model rows ──▶ kernel: one reader ──▶ vpi_get, vpi_handle, vpi_iterate
                 (what each construct is)     (types, numbers,     (no case per kind)
                                               links)
```

| Question | Answer |
| --- | --- |
| What does a row hold? | The type and the properties by the numbers of Annexes K and M, texts (`vpiName`, `vpiDecompile`), links (a relation and its objects in source order), and for a constant its value. |
| What of the objects that exist today? | They stay. A row can stand beside a declared object, found by its hierarchical name, and adds relations and properties to it, such as `vpiDriver` of a net. |
| How does an expression name a declared object? | By the object's hierarchical name, with its constant selects: `top.u1.bus[3]`. So `vpiLhs` gives the same net that `vpi_handle_by_name` gives, and `vpi_compare_objects` says so. |
| When is a missing relation an error? | The kernel holds the relations of each type that kirimasim provides. One in the table with nothing to give returns NULL without an error. One outside it fails with a reason. |
| What about the value of an expression? | A constant and a declared object have values. The value of an operation needs an evaluator, which a later part adds. Until then the read fails with a reason. |
| Do the tiers differ? | No. The rows are data that no generated code reads. |
| And saved SIR? | `--dump-sir` writes the rows when the design is compiled with `--vpi`, so a saved design answers the same way. |

**Cost.** The rows exist only when a VPI library is loaded. A run without one makes none and pays nothing. With one, the rows grow with the statements and expressions of the elaborated design. The first part measures the time and memory on Ibex and CVA6 with an idle library. If elaboration grows by more than 10%, the rows of an instance body are shared between the instances of the same definition and parameters.

## The parts

Each part has a matrix of its own, places × kinds of objects × relations, and records the tests that it changes.

| Part | Content | Issues | Clauses |
| --- | --- | --- | --- |
| V1 | **Names.** Every constant of Annexes K and M in `vpi_user.h` and `sv_vpi_user.h`, checked against the numbers of the annexes. VPI_SPEC already allows a name before its operation. | #266, #267 | K, M |
| V2 | **The graph, and the behaviour of a module.** Continuous assignments and their bits, primitives and their terminals, arrays of instances and primitives, processes, statements, expressions and constants, `vpiDecompile`. | #266 | 37.10, 37.11, 37.35, 37.36, 37.47, 37.58 to 37.79 |
| V3 | **Connections.** Ports with their high and low sides, `vpiDriver` and `vpiLoad` and their local forms, and the properties of nets. | #266 | 37.13 to 37.16, 37.21, 37.46 |
| V4 | **Types.** Typespecs, members of structures and unions, packed arrays, enumeration constants, parameters with their defaults. | #267 | 37.17 to 37.19, 37.25, 37.26, 37.28 |
| V5 | **SystemVerilog's scopes.** Interfaces, modports, programs, clocking blocks, reference objects, classes and constraints. | #267 | 37.5 to 37.9, 37.15, 37.29 to 37.32, 37.34, 37.48 |
| V6 | **Assertions.** Declarations and instances of properties and sequences, the callbacks and controls of clause 39. | #268 | 37.49 to 37.57, 39 |
| V7 | **Running objects.** Threads and frames, callbacks on statements, objects of classes ([proposal](vpi-running-objects-proposal.md)). | #265, #267 | 37.33, 37.43, 37.44, 38.36.1 |
| V8 | **Values and writes** of #273 ([proposal](vpi-values-proposal.md)), among them strings as arguments of system tasks, force and release of selects, and strengths. The bugs [#346](https://github.com/kurochan001/kirimasim/issues/346), [#347](https://github.com/kurochan001/kirimasim/issues/347) and [#348](https://github.com/kurochan001/kirimasim/issues/348). | #273 | 38.15, 38.34 |
| V9 | **Coverage** (clause 40) and the **compatibility modes** (36.12). | #269, #272 | 36.12, 40 |
| V10 | **The objects that are left**: definitions and tables of UDPs, attributes, the names of the library, cell and configuration of an instance, and the devices of interconnect delays (added 2026-12-25). | #266, #267 | 37.36, 37.83 |

Saving and restarting (#270) needs the checkpoint of P11 and waits for it. `svdpi.h` (#271) is done but for [three tests](#outside-this-plan).

## Results of the parts

Matching tests are those of the 426 that did not match in kirimasim-tests with 0.7.3 and this plan's names (V1). The cost is that of an idle library, in retired instructions and peak memory of compiling and starting the design.

| Part | Date | Matrix | Tests that match | Cost |
| --- | --- | --- | ---: | --- |
| V1 | 2026-12-24 | Each name against the numbers of the annexes (`vpi_names.c`) | 20 | None |
| V2 | 2026-12-24 | 130 statements in 10 places, 44 items in 3, and the rules of identity, selects, names and delays: 14 cases in the VM, with native code and from a saved design (`cli/vpi_model`) | 63 | Ibex: +8.6% instructions, 37.0 to 45.0 MiB. 4,000 instances of one module: −18% instructions, 226 to 282 MiB |
| V3 | 2026-12-24 | 14 forms of use on 6 shapes of a net or variable, in a module, a generate block, an array of instances and behind ports of each direction; every kind of port and net declaration; `force` and `assign` in and out of effect: 60 cases in the same three ways (`cli/vpi_connections`) | 83 | Ibex: +9.3%, 45.8 MiB. 4,000 instances: −15%, 301 MiB |
| V4, types and parameters | 2026-12-24 | 40 forms of a type in 9 places: variables, nets, ports, arguments, results, parameters, elements; six ways to give parameters their values: 270 cases in the same three ways (`cli/vpi_types`) | 96 | Ibex: +11.4%, 46.4 MiB. 4,000 instances: −14%, 317 MiB |
| V4, structures and packed arrays | 2026-12-24 | 19 forms of a type in 11 places, each read before and after it is assigned, written and watched part by part: 175 cases in the same three ways (`cli/vpi_aggregates`); two more shapes in `cli/vpi_connections`, now 74 cases | 106 | Ibex: +11.6%, 46.6 MiB. 4,000 instances: −13%, 311 MiB |
| V5, scopes | 2026-12-24 | What a scope holds, in each of the 9 kinds of scope that can hold it: declarations, sequences, specparams, aliases, clocking blocks, inherited defaults, virtual interfaces, arrays of instances, imports, generates; each object also asked for the way back: 57 cases in the same three ways (`cli/vpi_scopes`) | 130 | Ibex: +12.3%, 47.3 MiB. 4,000 instances: −11%, 313 MiB |
| V5, classes | 2026-12-24 | What a class declares in each of 6 places that can declare it: properties, methods, constraints, parameters, inheritance, classes in classes, virtual interfaces, classes of `std`; definitions and specializations, each member also asked for the way back and by name: 52 cases in the same three ways (`cli/vpi_classes`) | 147 | Ibex: +13.1%, 47.3 MiB. 4,000 instances: −8%, 313 MiB |
| V6, objects | 2026-12-24 | The statements of assertions with their labels, actions, clocks and disable conditions, every operator of sequences and properties with its bounds, clocked sequences, declarations with their formals and variables, instances with their arguments, `let`, inferred clocks and defaults, `expect`, in each of the 5 scopes that can hold them; properties and sequences are printed from their objects alone: 50 cases in the same three ways (`cli/vpi_assertions`) | 165 | Ibex: +13.1%, 47.3 MiB. 4,000 instances: −7%, 313 MiB |
| V6, callbacks and controls | 2026-12-24 | What is told of 9 forms of property as `assert`, `assume`, `cover` and `cover sequence`, with the steps of chosen attempts and the failing expression; every control on one assertion, on all, on a scope and by its task, alone and with the assertion locked; immediate and deferred assertions, `disable iff`, killing one attempt of two, aborts between clock events, two clocks, functions of the next global tick, 15 places, and what is refused: 154 cases in the same three ways (`cli/vpi_assertion_callbacks`) | 215 | Ibex: +12.0%, 47.7 MiB. 4,000 instances: −7%, 318 MiB. Four properties at each clock event: +1.6% without a library, +2.2% with an idle one |
| V6, compilation units | 2026-12-24 | The compilation unit as one more place in the matrices of scopes, classes and assertions, and three files as units of their own, two of which declare the same names: 17 more cases in the same three ways; calls of an application from routines, blocks and methods of a unit | 218 | Not measured again: without a library nothing changes |
| V8, arguments of calls | 2026-12-24 | 17 forms of a string, properties and elements, selects, objects without a value, arguments left out and `null`, and a callback on a class variable for each format (`run_vpi_tests.py`: 23 more cases) | 222 | Not measured again: only the arguments of a call change |

The instructions of 4,000 instances fall since the search for a reflected name was linear in the design and is now an index. The kernel asks for the rows at the first request of the application, so that an idle library does not hold them twice. With both, sharing the rows of equal instances is not needed for time; the memory of designs with many instances can ask for it later. CVA6 was not measured.

## Decisions

| Question | Recommendation, approved |
| --- | --- |
| Where do the numbers of the types live? | In `front` as named constants, compared with the public headers by a unit test. `front` does not depend on `kernel`. |
| Rows for every design, or on request? | Whenever a VPI library is loaded. An option would hide objects that the standard says are there. |
| Which text does `vpiDecompile` give? | The text that 37.59 describes: operators with one space around binary ones, parentheses only where the meaning needs them. |
| Do implicit conversions appear? | No. An expression appears as the source wrote it. |

## Outside this plan

- The value of `vpiProtected` objects: kirimasim reads no encrypted source.
- `SV_MASK` and the two macros beside it: three tests compare the tokens of the macros with those of the annex. kirimasim's macros give the same values with its own text, as the project does not copy text of the standard.
- An optimized design that drops objects. kirimasim keeps every declared object when a VPI library is loaded.
