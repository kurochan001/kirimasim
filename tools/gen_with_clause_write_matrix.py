#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of locator methods whose with clause writes the array
they search (7.12, 7.12.1, #297; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_with_clause_write_matrix.py           # writes the files
  tools/gen_with_clause_write_matrix.py --check   # exit 1 if a file differs

The standard leaves the results of a with clause with side effects
unpredictable (7.12). kirimasim's rule is in VALUE_SEMANTICS.md 7.9: the
receiver is captured once, so every element and index is that of the array
as it was when the call started, and the writes are seen after the call.

The axes:
- the method: the eight locators;
- the array: an int queue, dynamic array and fixed array (ascending and
  descending) of a module, a queue of strings, a queue of unpacked
  structures, a queue that is a class property, and a dynamic array that is
  a local variable of an automatic function;
- the write: a function that writes an element, changes the size or assigns
  the whole array at its first call; an assignment and an increment in the
  clause itself; and a pop in the clause.

Every array holds four elements, and the write hits one that is visited
later, so that reading the changed array gives another result.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "with_clause_write_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

METHODS = ("find", "find_index", "find_first", "find_first_index", "find_last",
           "find_last_index", "unique", "unique_index")
ARRAYS = ("queue", "dynamic", "fixed_up", "fixed_down", "string_queue", "record_queue",
          "property_queue", "local_dynamic")
WRITES = ("element", "size", "whole", "assign", "increment", "pop")

SIZE = 4
# The values in the order of the visit, and the position of the one that
# the write changes: visited third.
VISITED = (1, 2, 6, 3)
HIT = 2


def writes_of(array):
    """The writes that the array can have."""
    if array.startswith("fixed"):
        return ("element", "whole", "assign", "increment")
    if array == "local_dynamic":
        return ("assign", "increment")  # no function outside reaches it
    if array == "dynamic":
        return ("element", "size", "whole", "assign", "increment")
    if array == "string_queue":
        return ("element", "size", "whole", "pop")
    if array == "record_queue":
        return ("element", "size", "whole", "assign", "increment")
    return WRITES


def methods_of(array):
    # unique on a container of structures is not supported yet.
    return METHODS[:6] if array == "record_queue" else METHODS


def backward(method):
    return method.startswith("find_last")


def initial(method):
    """The elements from position 0 upward."""
    return list(reversed(VISITED)) if backward(method) else list(VISITED)


def hit_position(method):
    return SIZE - 1 - HIT if backward(method) else HIT


def declared(array, position):
    """The declared index of a position."""
    return SIZE - 1 - position if array == "fixed_down" else position


def value(array, number):
    """How an element is written."""
    if array == "string_queue":
        return '"' + "s" * number + '"'
    if array == "record_queue":
        return f"mk({number})"
    return str(number)


def model(array, method, write):
    """The result, the number of evaluations and the array afterwards."""
    start = initial(method)
    order = range(SIZE - 1, -1, -1) if backward(method) else range(SIZE)
    taken, seen, calls = [], [], 0
    after = list(start)
    hit = hit_position(method)
    for position in order:
        calls += 1
        if write == "element" and calls == 1:
            after[hit] = 0
        elif write == "size" and calls == 1:
            del after[1:]
        elif write == "whole" and calls == 1:
            after = [0] * SIZE
        elif write == "assign":
            after[hit] = 0
        elif write == "increment":
            after[hit] += 1
        elif write == "pop":
            after.pop()
        item = start[position]
        if method.startswith("unique"):
            if item % 4 not in seen:
                seen.append(item % 4)
                taken.append(position)
        elif item > 2:
            taken.append(position)
            if method != "find" and method != "find_index":
                break
    result = [declared(array, p) if method.endswith("_index") else start[p] for p in taken]
    return result, calls, after


def clause(array, method, write):
    item = {"string_queue": "item.len()", "record_queue": "item.v"}.get(array, "item")
    target = f"a[{declared(array, hit_position(method))}]" + (".v" if array == "record_queue"
                                                             else "")
    unique = method.startswith("unique")
    if write in ("element", "size", "whole"):
        return f"touch({item}) % 4" if unique else f"touch({item}) > 2"
    effect = {"assign": f"(({target} = 0) == 0)", "increment": f"({target}++ < 100)",
              "pop": "(a.pop_back().len() < 100)" if array == "string_queue"
                     else "(a.pop_back() < 100)"}[write]
    return f"{effect} ? {item} % 4 : 100" if unique else f"{effect} && {item} > 2"


def body(array, method, indent):
    """One call for each write."""
    element = {"string_queue": "{}.len()", "record_queue": "{}.v"}.get(array, "{}")
    index = method.endswith("_index")
    pad = " " * indent
    lines, expected = [], []
    target = "r" if index else "e"
    for write in writes_of(array):
        start = initial(method)
        if array in ("dynamic", "local_dynamic"):
            lines.append(f"{pad}a = new[{SIZE}];")
        elif not array.startswith("fixed"):
            lines.append(f"{pad}a.delete();")
        for position, number in enumerate(start):
            if array.startswith("fixed") or array in ("dynamic", "local_dynamic"):
                lines.append(f"{pad}a[{declared(array, position)}] = {number};")
            else:
                lines.append(f"{pad}a.push_back({value(array, number)});")
        if write in ("element", "size", "whole"):
            lines.append(f"{pad}calls = 0; kind = {('element', 'size', 'whole').index(write)};")
        lines.append(f"{pad}{target} = a.{method} with ({clause(array, method, write)});")
        shown = "r[i]" if index else element.format("e[i]")
        lines.append(f'{pad}$write("{write}:");')
        lines.append(f'{pad}foreach ({target}[i]) $write(" %0d", {shown});')
        lines.append(f'{pad}$write(" after");')
        lines.append(f'{pad}foreach (a[i]) $write(" %0d", {element.format("a[i]")});')
        lines.append(f'{pad}$display("");')
        result, _, after = model(array, method, write)
        # foreach goes from the left bound, which is position 0.
        expected.append(" ".join([f"{write}:"] + [str(x) for x in result] + ["after"] +
                                 [str(x) for x in after]))
    return lines, expected


def touch(array, method, indent):
    """The function that writes at its first call."""
    pad = " " * indent
    hit = declared(array, hit_position(method))
    if array.startswith("fixed"):
        size, whole = ";", "a = '{0, 0, 0, 0};"
    elif array == "dynamic":
        size, whole = "a = new[1](a);", "a = '{0, 0, 0, 0};"
    else:
        size = "while (a.size() > 1) a.delete(a.size() - 1);"
        whole = f"begin a.delete(); repeat ({SIZE}) a.push_back({value(array, 0)}); end"
    return [f"{pad}function int touch(int v);",
            f"{pad}  calls++;",
            f"{pad}  if (calls == 1)",
            f"{pad}    case (kind)",
            f"{pad}      0: a[{hit}] = {value(array, 0)};",
            f"{pad}      1: {size}",
            f"{pad}      2: {whole}",
            f"{pad}    endcase",
            f"{pad}  return v;",
            f"{pad}endfunction"]


def source(array, method):
    element = {"string_queue": "string", "record_queue": "rec_t"}.get(array, "int")
    dims = {"dynamic": "[]", "local_dynamic": "[]", "fixed_up": f"[0:{SIZE - 1}]",
            "fixed_down": f"[{SIZE - 1}:0]"}.get(array, "[$]")
    results = [f"{element} e[$];", "int r[$];"]
    state = [f"{element} a{dims};", "int calls, kind;"]
    if array == "property_queue":
        statements, expected = body(array, method, 4)
        lines = ["class holder;"] + [f"  {line}" for line in state]
        lines += touch(array, method, 2)
        lines += ["  function void run();"] + [f"    {line}" for line in results] + statements
        lines += ["  endfunction", "endclass", "", "module top;", "  initial begin",
                  "    automatic holder h = new;", "    h.run();", "  end", "endmodule"]
        return lines, expected
    if array == "local_dynamic":
        statements, expected = body(array, method, 4)
        lines = ["module top;", "  function automatic void run();",
                 f"    {element} a{dims};"] + [f"    {line}" for line in results] + statements
        return lines + ["  endfunction", "  initial run();", "endmodule"], expected
    statements, expected = body(array, method, 4)
    lines = ["module top;"]
    if array == "record_queue":
        lines += ["  typedef struct { int v; string name; } rec_t;",
                  "  function automatic rec_t mk(int v);", "    mk.v = v;",
                  '    mk.name = "n";', "  endfunction"]
    lines += [f"  {line}" for line in state + results] + touch(array, method, 2)
    return lines + ["  initial begin"] + statements + ["  end", "endmodule"], expected


def files():
    out = {}
    for array, method in itertools.product(ARRAYS, METHODS):
        if method not in methods_of(array):
            continue
        name = f"{PREFIX}{method}_{array}"
        lines, expected = source(array, method)
        header = ["/*", f":name: {name}",
                  f":description: {method} on a {array.replace('_', ' ')} whose with clause "
                  "writes the array",
                  ":tags: arrays", ":type: simulation", ":lrm: 1800-2023 7.12 7.12.1",
                  ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
                  f":generator: gen_with_clause_write_matrix.py@{VERSION}",
                  ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
                  "// Generated by tools/gen_with_clause_write_matrix.py; change the generator, "
                  "not this file."]
        out[f"{name}.sv"] = "\n".join(header + lines) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in SUITE.glob(PREFIX + "*")} if SUITE.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = SUITE / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(SUITE / name)
        if not args.check:
            (SUITE / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
