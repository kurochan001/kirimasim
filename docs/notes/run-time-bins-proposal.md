# Proposal: bins laid out from values of the run

[日本語](run-time-bins-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-28. Status: **approved on 2026-12-28** under the maintainer's standing approval of recommended answers; steps 1 and 2, and of step 3 the transitions and set expressions, are done. Issue [#433](https://github.com/kurochan001/kirimasim/issues/433).

## Summary

The bins of a covergroup may read its arguments (IEEE 1800-2023 19.3, 19.5). Today kirimasim lays them out when it reads the source, so every argument that a bin reads needs a constant value. Test benches pass values of the run instead: a configuration object has the ranges, and the constructor of the monitor hands them on.

```systemverilog
covergroup cg (int lo, int hi);
  cp: coverpoint v { bins in_range[] = {[lo:hi]}; bins others = default; }
endgroup
...
g = new(cfg.lo, cfg.hi);
```

This proposal lays such bins out **when the instance is constructed**, by the same code that lays out the constant ones. Covergroups whose bins read constants keep their SIR, their results and their speed.

| Form | Example | Step |
| --- | --- | --- |
| Values and ranges | `bins a = {lo, [hi:$]};` | 2 |
| Arrays of bins | `bins b[] = {[lo:hi]};`, `bins b[n] = {[0:hi]};` | 2 |
| `ignore_bins`, `illegal_bins`, `wildcard` | `ignore_bins i = {lo};` | 2 |
| `default` bins, one or an array | `bins d = default;` | 2 |
| Constants of an instance of the enclosing class | `bins full = {depth};` | 2 |
| Automatic crosses over such points | `cross a, b;` | 2 |
| Transitions | `bins t = (lo => hi);` | 3 |
| Set expressions | `bins s[] = choices;` | 3 |
| `with` clauses | `bins e[] = {[lo:hi]} with (item % n == 0);` | 3 |
| Bins of a cross | `binsof(a) intersect {[lo:hi]}` | 4 |

## Where the layout is

The rules of the layout stand in one place. They are: which values a bound gives a point (19.5.7), the members of an array and how they are shared out (19.5.1), what ignored and illegal values take away (19.5.5, 19.5.6), what `default` is left with, and the names of the bins.

That place becomes `sir`, beside the records it already reads for the verifier and the VM (`coverage_layout.h`). `front` uses it for constant bins as it uses its own functions today, and the VM uses it at a construction. No library gets a new dependency: `front` and `vm` depend on `sir` already. The kernel keeps matching samples and counting, and learns nothing new.

## What the record says

An item whose bins read values of the run has **declared bins** in its record, in the order of the source. One entry has its kind (`bins`, `ignore_bins`, `illegal_bins`), name, guard, its form (one bin, `[]` or `[n]` with the operand `n`), and its values: single values, ranges and wildcard patterns, each as operands of their own types. The operands are ordinary values, which the constructor evaluates once, in the order of the source, before the instance exists (19.3).

The VM lays the entries out and gives the kernel the same items that a constant record gives. Two constructions with equal values share one definition.

## Rules at the construction

- **Values that the point does not hold** take no part (19.5.7). `front` warns about them when it reads the source; a construction warns once for each bound of the declaration, at its position in the source.
- **A bound with x or z bits** that its expression computes takes no part, with the same warning.
- **A size below 1** and an array of more than 65,536 bins are errors of the run, which stops with exit code 2. The same limits are errors at elaboration for constants.
- **`$` as a bound** is the limit of the point's type, as for constants.
- **Type coverage and `merge_instances`** go by the names of the bins, as they do today for instances whose constant arguments differ.

## Other ways that were looked at

- **A second layout in the kernel.** It would be the shortest way, but the rules of 19.5 would stand in two places, and each fix would have to be made twice.
- **Statements that compute the layout, written by `front` into the constructor.** The run would need no new code, but the sharing-out and the exclusion are loops over sets, which are hard to read and slow as SIR.
- **All covergroups laid out at the construction.** One way for all, but the SIR of every design with coverage would change, and samples of simple covergroups would lose the match that generated code does.

## Steps

1. Move the layout from `front` to `sir`, over values of any width. No result, SIR document or diagnostic changes.
2. Declared bins of values: the first six rows of the table.
3. Transitions, set expressions and `with` clauses.
4. Bins of crosses.

Each step amends ASSERTION_COVERAGE_SPEC ("Constructor arguments") and SIR_SPEC ("Bins the kernel matches") for what it adds.

## Checks

The oracle is the constant layout: the matrix of bin forms (`tools/gen_coverage_bin_forms.py`) runs a second time with every bound passed through a variable, and the coverage files, the names and the results of the queries have to be the same byte for byte. Tests of their own check the warnings, the errors, instances with different values in one run, merging, and a saved SIR.
