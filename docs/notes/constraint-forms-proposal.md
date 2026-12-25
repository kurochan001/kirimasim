# Proposal: more forms of constraints

[日本語](constraint-forms-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-25. Status: **approved on 2026-12-25** with the recommended answers. It is the third group in the [order of the remaining work](stream-ranges-proposal.md).

## Summary

Of the tests that kirimasim still reports as unsupported, 64 stop at a form of a constraint. This proposal takes the forms that fit the present way of solving, in two phases (sizes, then values). About 42 of the 64 tests need nothing else.

| Form | Clause | Example | In this proposal |
| --- | --- | --- | --- |
| Array reductions | 18.5.7.2 | `a.sum() with (int'(item)) < 100` | yes |
| Dropping soft constraints | 18.5.13.2 | `disable soft x;` | yes |
| The rest of the values in `dist` | 18.5.3 | `x dist {0 := 1, default :/ 9}` | yes |
| Tolerance ranges | 11.4.13 | `x inside {[100 +%- 5]}` | yes |
| Static constraint blocks | 18.5.10 | `static constraint c { … }` | yes |
| Sizes in an ordering | 18.5.9 | `solve q.size() before x;` | yes |
| Prototypes without a block | 18.5.1 | `constraint c;` | yes |
| Function calls | 18.5.11 | `x == f(y)` | later: needs phases of its own |
| Random `real` values, and multidimensional and associative arrays | 18.4 | `rand real r;` | later |
| `rand_mode` of an element, `randc` arrays, static random variables | 18.8, 18.4.2 | `a.rand_mode(0)` on `a[3]` | later |

## How each form works

**One place for each meaning.** `front` turns each form into rows of the constraint table (SIR_SPEC 5.11). The VM binds the rows for a call, and the solver sees only operations it already has. So a form works the same way in a class block, in `with` and in `std::randomize`.

```systemverilog
class packet;
  rand bit [7:0] data[];
  rand bit [3:0] kind;
  constraint size  { data.size() inside {[2:4]}; }
  constraint total { data.sum() with (int'(item)) == 100; }
  constraint kinds { kind dist {0 := 1, [1:3] :/ 3, default :/ 6}; }
  constraint usual { soft kind == 0; }
endclass

class odd_packet extends packet;
  constraint any { disable soft kind; }   // drops "usual"
endclass
```

| Step of a call | Array reduction | `disable soft` | `default` |
| --- | --- | --- | --- |
| Sizes | left out: it reads elements | drops the items that name a size | counts for a size |
| Values | one operation per element | drops the items that name the variable | the values in no other range |

- **A reduction** is a new row `Reduce`: the array, the operator and a row for one element. The number of operations is known only after the sizes are chosen, so the VM makes them for each call.
- **`disable soft`** is an item of its own with a priority. It works on the soft items of all blocks of the call, by the order of priorities that `randomize()` already has (#213).
- **A static block** has a static slot that says it is off. The mode bit in each object cannot hold it, because there is one mode for all objects.

## Questions

1. **What does a soft constraint refer to?** For `if (y) soft x == 3;`, `disable soft y` could drop the item or leave it.
   - **Recommended: leave it.** The soft constraint is `x == 3`; `y` belongs to the condition. The clause speaks of the soft constraints that refer to the variable. Recorded as K12.
2. **What of a `disable soft` under a condition that a random variable decides?** Whether the item is dropped would depend on the values, and the values on the item.
   - **Recommended: report it as unsupported** (`kirima-constraint-unsupported`), as for other constraints that kirimasim does not take.
3. **What does `solve q.size() before x` do?** Sizes are chosen first in any case.
   - **Recommended: accept it, and count it in the check for a circle.** `solve x before q.size()` is accepted too and does not change the order, as 18.5.7.1 puts the sizes first. A pair of two sizes sets their order.

## Tests

[`run_constraint_form_tests.py`](../../tests/cli/run_constraint_form_tests.py) makes the designs. Where the values are few, it lists every solution itself:

- **Reductions:** 4 kinds of arrays × 5 methods × 6 `with` clauses, with random types, sizes and bounds. The set of values that many calls give must be the set of solutions.
- **`dist`:** the frequency of each value against its weight, within six standard deviations.
- **`disable soft`:** order, guards, elements, sizes, handles, inline blocks and `std::randomize`.
- **Both tiers** run every design.
