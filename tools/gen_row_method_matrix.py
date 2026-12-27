#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of array methods on containers of fixed-size arrays and
on one such array that a container holds (IEEE 1800-2023 7.12, 7.4.5, 7.10;
VALUE_SEMANTICS.md 7.9, SIR_SPEC.md 5.8).

  tools/gen_row_method_matrix.py           # writes the files
  tools/gen_row_method_matrix.py --check   # exit 1 if a file differs

The item of a method on the container is a whole fixed-size array: the with
clause selects from it, passes it on or calls a method of it, and a locator
returns it as it is. A method on one array of the container reads and orders
its elements only, and its index is evaluated once.

The axes: the type of the element with the bounds, and what holds the arrays.
Each design does all methods; the expected values come from the lists in this
file.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "row_method_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: (type, bounds, the indices from the left, bits, rows)
ELEMENTS = {
    "int_up": ("int", "[0:2]", (0, 1, 2), 32,
               [[3, 1, 2], [5, -4, 7], [3, 1, 2], [-6, 0, 9], [5, 8, -1]]),
    "signed5_down": ("logic signed [4:0]", "[4:2]", (4, 3, 2), 5,
                     [[-16, 15, 2], [7, -1, 3], [-16, 4, 2], [0, 0, -9]]),
    "wide_negative": ("bit signed [64:0]", "[-1:1]", (-1, 0, 1), 65,
                      [[1, 2, 3], [-(1 << 63), 1 << 62, -5], [1, 9, 3]]),
}
# name: (declaration of the holder, the array, keys, whether the order can change)
HOLDERS = {
    "fixed": ("row_t a[COUNT];", "a", None, True),
    "queue": ("row_t a[$];", "a", None, True),
    "bounded": ("row_t a[$:9];", "a", None, True),
    "dynamic": ("row_t a[];", "a", None, True),
    "held": ("row_t h[2][$];", "h[1]", None, True),
    "nested": ("row_t h[$][$] = '{'{}, '{}};", "h[one]", None, True),
    "property": ("class holder;\nrow_t a[$];\nendclass\nholder o = new;", "o.a", None, True),
    "integer_keys": ("row_t a[int];", "a", [-7, 0, 4, 11, 90], False),
    "string_keys": ("row_t a[string];", "a", ["", "a", "b", "ba", "c"], False),
}


def shown(row):
    return "'{" + ", ".join(str(v) for v in row) + "}"


def listed(rows):
    return "'{" + ", ".join(rows) + "}"


def quoted(key):
    return f'"{key}"' if isinstance(key, str) else str(key)


def wrapped(value, bits):
    value &= (1 << bits) - 1
    return value - (1 << bits) if value >> (bits - 1) else value


def design(element, holder):
    leaf, bounds, (left, middle, right), bits, rows = ELEMENTS[element]
    declared, a, keys, ordered = HOLDERS[holder]
    declared = declared.replace("COUNT", str(len(rows)))
    keys = keys[:len(rows)] if keys else list(range(len(rows)))
    named = isinstance(keys[0], str)
    index = "string" if named else "int"
    out = []
    body = [f"typedef {leaf} leaf_t;", f"typedef leaf_t row_t{bounds};", "module top;",
            "int one = 1, calls = 0;", *declared.split("\n"),
            "function automatic int pick(int i);", "calls++;", "return i;", "endfunction",
            "function automatic leaf_t middle(row_t x);", f"return x[{middle}];", "endfunction",
            "row_t found[$], r;", f"{index} where[$];", "leaf_t values[$], v;"]
    source = ", ".join((f"{quoted(k)}: " if not ordered else "") + shown(row)
                       for k, row in zip(keys, rows))
    body += ["initial begin", f"{a} = '{{{source}}};"]

    def show(expression, value):
        body.append(f'$display("%p", {expression});')
        out.append(value)

    def arrays(call, chosen):
        body.append(f"found = {a}.{call};")
        show("found", listed([shown(rows[i]) for i in chosen]))

    def places(call, chosen):
        body.append(f"where = {a}.{call};")
        show("where", listed([quoted(keys[i]) for i in chosen]))

    def number(call, value):
        body.append(f"v = {a}.{call};")
        body.append('$display("%0d", v);')
        out.append(str(wrapped(value, bits)))

    everyone = range(len(rows))
    first = rows[0][0]
    arrays(f"find with (item[{left}] == {first})", [i for i in everyone if rows[i][0] == first])
    arrays("find(x) with (middle(x) > 0)", [i for i in everyone if rows[i][1] > 0])
    arrays("find with (item == r)", [])
    arrays(f"find_first with (item[{right}] < 0)",
           [i for i in everyone if rows[i][2] < 0][:1])
    arrays(f"find_last with (item[{left}] == {first})",
           [i for i in everyone if rows[i][0] == first][-1:])
    places(f"find_index with (item[{middle}] > 0)", [i for i in everyone if rows[i][1] > 0])
    places(f"find_first_index(x) with (x[{right}] == 2 || x[{right}] == 3)",
           [i for i in everyone if rows[i][2] in (2, 3)][:1])
    places(f"find_last_index(x) with (x[{right}] == 2 || x[{right}] == 3)",
           [i for i in everyone if rows[i][2] in (2, 3)][-1:])
    arrays(f"min with (item[{middle}])", [min(everyone, key=lambda i: rows[i][1])])
    arrays(f"max with (item[{right}])", [max(everyone, key=lambda i: rows[i][2])])
    seen = [i for i in everyone if rows[i][0] not in [rows[j][0] for j in range(i)]]
    arrays(f"unique with (item[{left}])", seen)
    places(f"unique_index with (item[{left}])", seen)
    number(f"sum with (item[{middle}])", sum(row[1] for row in rows))
    number("sum with (item.sum())", sum(sum(row) for row in rows))
    number(f"xor with (item[{right}])", eval("^".join(f"({row[2]})" for row in rows)))
    if not named:
        number("sum with (leaf_t'(item.index))", sum(keys))
    kind = (f"[{index}]" if not ordered else "[$]" if "[$" in declared
            else "[]" if "[]" in declared else f"[{len(rows)}]")
    body.append("begin")
    body.append(f"leaf_t each{kind};")
    body.append(f"row_t turned{kind};")

    def entries(values):
        if not ordered:
            values = [f"{quoted(k)}:{v}" for k, v in zip(keys, values)]
        return listed(values)

    body.append(f"each = {a}.map with (item[{right}]);")
    show("each", entries([str(row[2]) for row in rows]))
    body.append(f"turned = {a}.map(x) with (row_t'{{x[{right}], x[{middle}], x[{left}]}});")
    show("turned", entries([shown(row[::-1]) for row in rows]))
    body.append(f"turned = {a}.map with (item);")
    show("turned", entries([shown(row) for row in rows]))
    body.append("end")
    if ordered:
        for call, key, back in ((f"sort with (item[{right}])", 2, False),
                                ("rsort(x) with (middle(x))", 1, True)):
            rows = sorted(rows, key=lambda row: row[key], reverse=back)
            body.append(f"{a}.{call};")
            show(a, listed([shown(row) for row in rows]))
        rows = rows[::-1]
        body.append(f"{a}.reverse();")
        show(a, listed([shown(row) for row in rows]))
        body.append(f"{a}.shuffle();")
        number(f"sum with (item[{middle}])", sum(row[1] for row in rows))
        body.append(f"{a}.sort with (item[{left}] * 40 + item[{middle}]);")
        rows = sorted(rows, key=lambda row: wrapped(row[0] * 40 + row[1], max(bits, 32)))
        show(a, listed([shown(row) for row in rows]))
    # One array of the container.
    rows = [list(row) for row in rows]
    at, key = 1, quoted(keys[1])
    row = rows[at]
    one = f"{a}[{key}]" if named else f"{a}[pick({key})]"
    calls = 0

    def of_one(call, value):
        nonlocal calls
        body.append(f"v = {one}.{call};")
        body.append('$display("%0d", v);')
        out.append(str(wrapped(value, bits)))
        calls += 1

    of_one("sum()", sum(row))
    of_one("sum with (item * 2)", 2 * sum(row))
    of_one("product with (item == 0 ? 1 : 2)", 2 ** len([v for v in row if v]))
    body.append(f"values = {one}.find with (item > 0);")
    show("values", listed([str(v) for v in row if v > 0]))
    body.append(f"values = {one}.min();")
    show("values", listed([str(min(row))]))
    body.append(f"r = {one}.map with (~item);")
    show("r", shown([~v for v in row]))
    calls += 3
    for call, result in (("reverse()", row[::-1]), ("sort()", sorted(row)),
                         ("rsort()", sorted(row, reverse=True)),
                         # In the width of the element: the least value stays.
                         ("sort with (-item)", sorted(row, key=lambda v: wrapped(-v, bits)))):
        body.append(f"{one}.{call};")
        rows[at] = result
        calls += 1
        show(a, entries([shown(x) for x in rows]))
    body.append(f"{one}.shuffle();")
    of_one("sum()", sum(row))
    calls += 1
    body.append('$display("%0d", calls);')
    out.append(str(0 if named else calls))
    body += ["end", "endmodule"]
    return body, out


def files():
    out = {}
    for element, (leaf, bounds, *_) in ELEMENTS.items():
        for holder in HOLDERS:
            full = f"{PREFIX}{element}_{holder}"
            body, expected = design(element, holder)
            head = ["/*", f":name: {full}",
                    f":description: array methods on {holder.replace('_', ' ')} arrays of "
                    f"{leaf} {bounds.replace(':', ' to ')}, and on one of them",
                    ":tags: arrays", ":type: simulation", ":lrm: 1800-2023 7.12 7.4.5 7.10",
                    ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
                    f":generator: gen_row_method_matrix.py@{VERSION}", ":top_module: top",
                    f":expected_stdout: @{full}.expected", ":timeout: 20", "*/",
                    "// Generated by tools/gen_row_method_matrix.py; change the generator, not "
                    "this file."]
            out[f"{full}.sv"] = "\n".join(head + body) + "\n"
            out[f"{full}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="compare, and write nothing")
    args = parser.parse_args()
    generated = files()
    if not args.check:
        for name, text in generated.items():
            (SUITE / name).write_text(text)
        print(f"wrote {len(generated)} files")
        return 0
    known = {p.name for p in SUITE.glob(f"{PREFIX}*")}
    different = sorted(known - set(generated)) + [
        name for name, text in generated.items()
        if not (SUITE / name).exists() or (SUITE / name).read_text() != text]
    for name in different:
        print(f"differs from tools/gen_row_method_matrix.py: tests/suite/arrays/{name}")
    return 1 if different else 0


if __name__ == "__main__":
    sys.exit(main())
