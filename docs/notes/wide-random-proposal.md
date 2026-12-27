# Proposal: random values of more than 64 bits

[日本語](wide-random-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-28. Status: **approved on 2026-12-28** under the maintainer's standing approval of recommended answers. Issue [#349](https://github.com/kurochan001/kirimasim/issues/349).

## Summary

A `rand` variable can have 64 bits at most today, and so can every value in a constraint. A bus of 128 bits or more needs an array of random words as a way around. This proposal lifts the limit by one rule: **in the constraints, a wide value is its words of 64 bits.** The solver, the choice of values and every rule for narrow variables stay as they are.

| Form | Example | In this proposal |
| --- | --- | --- |
| Random variables of any width, also as elements and members | `rand bit [511:0] data;` | yes |
| `std::randomize` of them | `std::randomize(data)` | yes |
| Comparisons, `inside`, `unique` | `data inside {[128'h10:128'hff << 80]}` | yes |
| Selects, concatenations, conversions, `?:` | `data[127:120] == 8'h5a` | yes |
| Bitwise operators, reductions, shifts, `+`, `-` | `(data & mask) == key` | yes |
| `*`, `/`, `%` of more than 64 bits | `data % 3 == 0` | no: reported as unsupported |
| `dist` over a wide value | `data dist {0 := 1, default :/ 9}` | no |
| Wide elements in a list or a sum | `data inside {table}`, `words.sum() == 5` | no |
| Functions with wide arguments or results | `data == mix(seed)` | no |
| `randc` | `randc bit [127:0] id;` | no: `randc` has 16 bits at most |

## The rule

A value of W bits is ⌈W / 64⌉ words. Word 0 has the lowest 64 bits, and the last one the bits that are left. The last word is signed when the value is; the others are unsigned.

- **Each word of a random variable is a number of its own** for the choice of values (RANDOMIZE_SPEC, K7). The words are chosen from the highest one down. Halving the range of a wide variable until one value is left decides its bits in the same order, so this is the choice that K7 describes.
- **A word that no constraint reads** is drawn uniformly and apart from the rest, as such a variable is. So a constraint on `data[7:0]` costs nothing for the other 448 bits of a line of 512 bits, and a variable without a constraint needs no solving at all.
- **Operators** work on the words. `front` writes them as rows of at most 64 bits: `==` is the `&&` of the words' `==`, `<` compares the highest words that differ, and `+` hands a carry on.
- **`solve ... before`, `disable soft`, `rand_mode`** and the calls that name variables mean the whole variable.

## Changes of the specifications

- **RANDOMIZE_SPEC**: a section "Random values of more than 64 bits" with the rule and the limits above; the sentence that lists such variables as unsupported goes.
- **UNSPECIFIED_BEHAVIOR K7**: a variable of more than 64 bits is chosen as its words, the highest first. The bound of 16 random bits counts the bits of the words in the group.
- **SIR_SPEC 5.11**: the rows `Constant`, `Random`, `Field`, `Argument` and `Element` get the optional field `word`, the number of the word that the row gives. It is written only when it is not 0, so existing documents keep their bytes. Every row still has 64 bits at most.

## Other ways that were looked at

- **Wide numbers in the solver's interface and in the choice of values.** Every evaluation, range and question would work on lists of words, also for the narrow variables that nearly all test benches use. The gain would be `*`, `/` and `%` on wide values, which are rare in constraints.
- **Only variables without constraints.** This covers most uses, but the first constraint on a field of the bus stops the design again.

## Checks

A matrix of tests goes over the place of the variable (property, member of a structure, element of a fixed-size array, a queue and an associative array, a property of an object behind a `rand` handle, `std::randomize`), the width (65, 128, 200 bits; signed and unsigned) and the operator. A run with many seeds checks that every constraint holds, that every word changes and that each bit is about as often 0 as 1. Small ranges that cross the border between two words are compared with a list of all their values.
