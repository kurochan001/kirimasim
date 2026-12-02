# P5.1 proposal: class handles with no format specifier

[日本語](p5-display-handles-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-02. Base `503a78a9`. Status: **approved on 2026-12-02** under the maintainer's blanket approval of that day ("おまかせ"), as recommended below. It amends SYSTEM_TASKS 3.9 as given in "Specification changes".

## Why

`uvm_pool#(KEY, T)::do_print` writes an element with `$swrite(v, pool[key])`, with no format specifier; for a pool of objects that is a class handle, which kirimasim reports as "display of a value of this type". 1800-2023 21.2.1 gives the default format of integral and real values only.

## The rule

kirimasim's rule, for SYSTEM_TASKS 3.9: a class handle that no format specifier takes is printed as `%p` prints it, `<class name>@<number>` or `null`, in `$display`, `$write`, `$swrite`, `$sformat` and their file forms. A specifier other than `%p` with a class handle stays reported.

## Where it is implemented

`front` only: the argument lowering of the display tasks (`lower_system.cpp`) formats such an argument with the pattern layout of `%p` and passes the string.

## Specification changes

SYSTEM_TASKS 3.9 gains: "A class handle that no format specifier takes is printed as `%p` prints it (rule of this document, approved 2026-12-02)."

## Tests

`tools/gen_display_handle_matrix.py` writes designs to `tests/cli/display_handle/` (a handle of a package class, of a derived object through a base handle, null) × (`$display`, `$write`, `$swrite`, mixed with `%p`), checked by `tests/cli/run_display_handle_tests.py`, as the form is kirimasim's. Mutant: the handle passed as an integral value instead.

## Recommendation

Implement as described.
