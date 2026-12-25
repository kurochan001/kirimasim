# Telling when the antecedent of an assertion matched

[日本語](vpi-antecedent-proposal.ja.md)

Date: 2026-12-25. Status: approved on 2026-12-25 by the maintainer, with the recommended choice of each question, and implemented. [VPI_SPEC](../spec/VPI_SPEC.md#what-kirimasim-adds-to-vpi) holds the rules.

## Why

An attempt of `start ##[1:4] req |=> ##[0:1] ack` can have several matches of its antecedent. In the run below, the attempt begins at 15 ns, `req` is 1 at 25 ns and at 45 ns, and only the second one gets no `ack`. The attempt fails at 65 ns. A callback on the failure gives 15 and 65, and neither of them leads to the `req` at 45 ns.

IEEE 1800-2023 has no callback for a match of an antecedent (39.4.2). `cbAssertionStepSuccess` gives the expressions that matched at a clock event and numbers for the states, and an application cannot tell from them that the antecedent as a whole has matched. The property engine of kirimasim knows it: at this moment it begins the consequent (`PropertyEngine::progressNode`, `PImp`).

## Proposal

A reason for `vpi_register_assertion_cb` that only kirimasim has, in a header of its own.

```c
/* kirimasim_vpi_user.h */
#define cbKirimasimAssertionAntecedent 100001
typedef struct t_kirimasim_antecedent_info {
    s_vpi_attempt_info attempt; /* attemptStartTime; no detail */
    PLI_INT32 implication;      /* from 0, in the order they are written */
} s_kirimasim_antecedent_info, *p_kirimasim_antecedent_info;
```

- When: at each clock event at which a match of the antecedent of `|->`, `|=>`, `#-#` or `#=#` ends, before the result of the same event. `cb_time` is that clock event, for `|=>` too.
- Once: matches of one implication in one attempt that end at one event are told once.
- Not told: an empty match, which is no end point (16.12.7), and a match at an event at which an abort (`reject_on`, `accept_on`) or `disable iff` ends the attempt.
- Not said: which match led to a failure. The last one is not always it.
- An older kirimasim refuses the registration (tried with 0.7.3), and an application that checks the handle goes on without these times.

## Choices

The maintainer chose the first column of answers.

| # | Question | Chosen | Otherwise |
| ---: | --- | --- | --- |
| 1 | Where it is declared | A new header, `kirimasim_vpi_user.h` | In `sv_vpi_user.h`. The headers of the standard would then hold what the standard does not have |
| 2 | The number | 100001, far from the reasons in the headers (up to 702). Whether the standard keeps a range for tools is not confirmed | A number next to `cbAssertion*`, which a later edition may use |
| 3 | Nested implications | All are told, with a number | Only the outermost. `a \|-> ##1 b \|=> c` would not give the time of `b` |
| 4 | Instances of properties | Refused, as every reason but start, success and failure is | Accepted where the instance is the whole property |

## What was checked with the prototype

On `98338a64`, before the approval. GCC 13.3, Ubuntu 24.04, no Z3. The source had two calls of `append_range` replaced, which the library of this compiler does not have.

| Check | Result |
| --- | --- |
| Random properties on one clock, against an evaluation of 16.9 written apart from the engine: `##`, `[*]`, `or`, `and`, `intersect`, `first_match`, `throughout`, `within`, the four operators, and a second implication inside | 32,641 properties in 600 designs, 556,266 callbacks, no difference |
| 5 of these designs with `--tier=native`, `--state=2` and `--sim-threads=2` | No difference |
| Two clocks, a local variable, `always`, `not`, `and` of two implications, `cover property`, `reject_on`, one property each, against the waveform | No difference |
| Existing tests: unit tests of the engine, VPI callbacks, VPI assertions, the five SVA matrices | 27, 465, 162 and 984 cells pass |

Instructions of the simulation without the start-up, counted with Cachegrind. 100 assertions `$rose(req) |-> ##[1:4] gnt`, 2,000 clock cycles, 39,975 matches; the callback writes one line of text.

| Callbacks | Before | Prototype |
| --- | ---: | ---: |
| None | 3,739 M | 3,743 M (+0.1%) |
| Failure | 4,219 M | 4,259 M (+1.0%) |
| Failure and success | 4,320 M | 4,366 M (+1.1%) |
| Failure, success and antecedent | – | 4,494 M (+4.0% over failure and success before) |

Not checked: checkers, `expect`, and designs with many long antecedents.

## What was done

1. The code of the prototype, 5 files and the header, about 80 lines.
2. [VPI_SPEC](../spec/VPI_SPEC.md) "Callbacks and controls of assertions" has the reason and "The antecedent", and "What kirimasim adds to VPI" is new.
3. The matrix has its own generator, `tools/gen_vpi_antecedent_matrix.py`, instead of cases in that of the other callbacks: 12 cases by hand and 12 random designs of 40 properties, each in the VM, with generated code and from a saved design (`cli/vpi_antecedents`). `tests/cli/run_vpi_model_tests.py --matrix antecedent --designs 600` compares more of them.
4. `tools/mutants.py` has two mistakes for it: a match of `|=>` told one clock event late, and one number for nested implications.

## The same way for other events

The recorder of the run database needs four more things that VPI does not tell: calls of `randomize()`, the first hit of a coverage point, the order of events within one time step, and a force that no statement makes, as `uvm_hdl_force`. Each can have a reason in the same header. They are not part of this proposal, and none of them has been tried.
