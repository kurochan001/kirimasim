#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of associative arrays whose elements are real numbers
or structures that have them (TEST_SUITE.md, "Mechanism matrix").

  tools/gen_associative_element_type_matrix.py           # writes the files
  tools/gen_associative_element_type_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 7.8, 7.9, 7.12, 13.5.2; SIR_SPEC.md 4.3 and 5.8) are
those of every element type:
- a read gives the entry, or without one the default of the array or of the
  type, 0.0; an increment, a compound assignment and a `ref` argument make a
  missing entry first, with that default;
- the methods that reduce, order and find take the elements, an assignment
  copies the entries, and two arrays are equal when their entries are;
- a real is assigned from and converts to other types as anywhere (6.12.1).

The axes: the element type (real, shortreal, a structure with
members of both); the key type; and the place of the array (a variable of a module, a
package, an interface and an automatic task, a property, a static property,
an element of a queue, of a fixed-size array and of another associative
array, a ref argument). Every design does the same steps on each place.

The expected outputs are computed here from a model of the rules, without
kirimasim. The designs are simulation tests in tests/suite/containers/.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "containers"
PREFIX = "associative_element_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it whenever they change.
VERSION = 1

# name: (the type, four keys in their order, how %p shows them)
KEYS = {
    "int": ("int", ["-7", "0", "3", "100"], ["-7", "0", "3", "100"]),
    "string": ("string", ['""', '"a"', '"ab"', '"b"'], ['""', '"a"', '"ab"', '"b"']),
    "vector": ("logic [69:0]", ["70'd1", "70'd2", "70'h10_0000_0000_0000_0000",
                                "70'h20_0000_0000_0000_0000"],
               ["1", "2", str(1 << 68), str(1 << 69)]),
}
PLACES = {
    "module": "m", "package": "pk::m", "interface": "b.m", "static_property": "holder::s",
    "property": "o.m", "queue": "q[1]", "fixed": "f[1]", "associative": "t[5]",
    "automatic": "l", "reference": "r",
}


def g(x):
    """A real as %p shows it."""
    return f"{x:g}"


def shown(entries, keys):
    return "'{" + ", ".join(f"{keys[k]}:{g(entries[k])}" for k in sorted(entries)) + "}"


def numbers(name, key):
    """The steps on an array of reals, and what they print."""
    index, k, text = KEYS[key]
    steps = f"""    A.delete();
    A[{k[2]}] = 1.5; A[{k[0]}] = 2.25; A[{k[2]}] += 1.0; A[{k[3]}]++; A[{k[1]}] = 7;
    $display("%0d %0.2f %0.2f %0.2f %0.2f", A.size(), A[{k[0]}], A[{k[1]}], A[{k[2]}], A[{k[3]}]);
    $display("%p", A);
    total = 0; foreach (A[at]) total = total * 2.0 + A[at];
    $display("%0.2f", total);
    found = A.find with (item > 2.3); $display("%p", found);
    found = A.max(); $display("%p", found); found = A.min(); $display("%p", found);
    keys = A.find_index with (item == 2.5); $display("%0d", keys.size() == 1 && keys[0] == {k[2]});
    found = A.unique(x) with (x > 2.0); $display("%0d", found.size());
    $display("%0d", A.sum() with (int'(item * 2.0)));
    copy = A; copy[{k[1]}] = 0.5; $display("%b %0.2f %0.2f", copy == A, copy[{k[1]}], A[{k[1]}]);
    copy[{k[1]}] = 7.0; $display("%b", copy == A);
    twice(A[{k[0]}]); twice(A[{k[1]}]); swap(A[{k[2]}], A[{k[3]}]);
    $display("%p", A);
    A = '{{{k[1]}: 0.5, default: 7.25}};
    $display("%0d %0.2f %0.2f", A.size(), A[{k[1]}], A[{k[2]}]);
    twice(A[{k[2]}]); A[{k[3]}] -= 0.25;
    $display("%0d %0.2f %0.2f", A.size(), A[{k[2]}], A[{k[3]}]);
    n = A[{k[2]}]; A[{k[0]}] = n; A[{k[1]}] = 8'shff; bits = $realtobits(A[{k[1]}]);
    $display("%0d %h %0d", n, bits, int'(A[{k[3]}]) + 1);
    A.delete({k[2]}); $display("%0d %0d %0d", A.num(), A.exists({k[2]}), A.exists({k[1]}));
    ok = A.last(where); $display("%0d %0.2f", ok, A[where]);
    ok = A.prev(where); $display("%0d %0.2f", ok, A[where]);
    A = other(1.5); $display("%0d %0.2f %0.2f", A.size(), A[{k[0]}], A[{k[3]}]);"""
    a = {2: 2.5, 0: 2.25, 3: 1.0, 1: 7.0}
    out = [f"4 {a[0]:.2f} {a[1]:.2f} {a[2]:.2f} {a[3]:.2f}", shown(a, text)]
    total = 0.0
    for i in range(4):
        total = total * 2.0 + a[i]
    # Doubled and rounded: 5, 14, 5 and 2.
    out += [f"{total:.2f}", "'{7, 2.5}", "'{7}", "'{1}", "1", "2", "26", "0 0.50 7.00", "1"]
    a = {0: 4.5, 1: 14.0, 2: 1.0, 3: 2.5}
    out += [shown(a, text), "1 0.50 7.25", "3 14.50 7.00",
            # 14.5 rounds away from zero (6.12.1); the byte is -1.
            "15 bff0000000000000 8", "3 0 1", "1 7.00", "1 -1.00", "2 1.50 3.00"]
    declared = f"""  function automatic a_t other(real x);
    other[{k[0]}] = x; other[{k[3]}] = x * 2.0;
  endfunction"""
    extra = "    a_t copy; e_t found[$], total; real x; longint n; logic [63:0] bits; int ok;\n"
    extra += f"    {index} keys[$], where;"
    return declared, extra, steps, out


def structures(name, key):
    """The same of an array of structures with real members."""
    _, k, text = KEYS[key]

    def pattern(entries):
        return ("'{" + ", ".join(
            f"{text[i]}:'{{r:{g(r)}, n:{n}, s:{g(s)}, a:'{{{x}, {y}}}}}"
            for i, (r, n, s, x, y) in sorted(entries.items())) + "}")

    steps = f"""    A.delete();
    A[{k[2]}] = '{{1.5, 2, 0.5, '{{3, 4}}}}; A[{k[0]}].r = 2.25; A[{k[2]}].a[1] += 1;
    A[{k[1]}].n = 7; A[{k[1]}].s = A[{k[2]}].r;
    $display("%0d %0.2f %0d %0.2f %0d", A.size(), A[{k[2]}].r, A[{k[2]}].a[1], A[{k[1]}].s,
             A[{k[0]}].a[0]);
    $display("%p", A);
    total = 0; foreach (A[at]) total += A[at].r + A[at].a[0];
    $display("%0.2f", total);
    copy = A; copy[{k[1]}].r = 0.5; $display("%0.2f %0.2f", copy[{k[1]}].r, A[{k[1]}].r);
    twice(A[{k[0]}].r); one = A[{k[0]}]; one.a = '{{1, 2}}; A[{k[3]}] = one;
    $display("%p", A);
    A.delete({k[2]}); $display("%0d %0d %0d", A.num(), A.exists({k[2]}), A.exists({k[3]}));
    other(1.5, A); $display("%0d %0.2f %0d", A.size(), A[{k[0]}].r, A[{k[3]}].a[1]);"""
    a = {2: (1.5, 2, 0.5, 3, 5), 0: (2.25, 0, 0.0, 0, 0), 1: (0.0, 7, 1.5, 0, 0)}
    out = ["3 1.50 5 1.50 0", pattern(a), "6.75", "0.50 0.00"]
    a[0] = (4.5, 0, 0.0, 0, 0)
    a[3] = (4.5, 0, 0.0, 1, 2)
    out += [pattern(a), "3 0 1", "2 1.50 3"]
    declared = f"""  function automatic void other(real x, output a_t y);
    y[{k[0]}].r = x; y[{k[3]}].a[1] = x * 2.0;
  endfunction"""
    return declared, "    a_t copy; e_t one; real total;", steps, out


# name: (the element type, the steps, the type of the arguments by reference)
ELEMENTS = {
    "real": ("real", numbers, "real"),
    "shortreal": ("shortreal", numbers, "shortreal"),
    "structure": ("struct { real r; int n; shortreal s; int a[2]; }", structures, "real"),
}


def design(element, key):
    name = f"{PREFIX}{element}_{key}"
    kind, model, argument = ELEMENTS[element]
    index = KEYS[key][0]
    declared, variables, steps, out = model(element, key)
    text = [
        "/*", f":name: {name}",
        f":description: an associative array of elements of type {element} with a key of type "
        f"{key} in every place: entries, defaults, methods, copies, references and %p",
        ":tags: containers", ":type: simulation",
        ":lrm: 1800-2023 7.8, 7.9, 7.12, 13.5.2, 6.12.1", ":oracle: spec", ":spec_check: ai",
        ":fourstate: yes", ":nondeterministic: no",
        f":generator: gen_associative_element_type_matrix.py@{VERSION}", ":top_module: top",
        f":expected_stdout: @{name}.expected", "*/",
        "// Generated by tools/gen_associative_element_type_matrix.py; change the generator, not "
        "this file.",
        "package pk;", f"  typedef {kind} e_t;", f"  typedef e_t a_t[{index}];", "  a_t m;",
        "  class holder; a_t m; static a_t s; endclass", declared,
        f"  task automatic twice(ref {argument} x); x = x * 2.0; endtask",
        f"  task automatic swap(ref {argument} x, y);",
        f"    {argument} z; z = x; x = y; y = z;", "  endtask", "endpackage",
        "interface bus; pk::a_t m; endinterface", "module top;", "  import pk::*;",
        "  a_t m, by;", "  holder o = new;", "  bus b();"]
    places = PLACES
    if element == "structure":
        # Containers of containers of structures take no whole element.
        places = {n: a for n, a in PLACES.items() if n not in ("queue", "fixed", "associative")}
    else:
        text.append("  a_t q[$], f[2], t[int];")
    expected, calls = [], []
    for place, array in places.items():
        head = {"automatic": f"  task automatic on_{place}();\n    a_t l;",
                "reference": f"  task automatic on_{place}(ref a_t r);"}.get(
                    place, f"  task automatic on_{place}();")
        text += [head, variables, f'    $display("{place}");', steps.replace("A[at]", "A[at]")
                 .replace("foreach (A[at])", "foreach (@[at])").replace("A[", f"{array}[")
                 .replace("A.", f"{array}.").replace("A = ", f"{array} = ").replace(
                     "= A;", f"= {array};").replace("== A", f"== {array}").replace(", A)", f", {array})")
                 .replace("@[at]", f"{array}[at]"), "  endtask"]
        calls.append(f"    on_{place}({'by' if place == 'reference' else ''});")
        expected += [place, *out]
    fill = ["    q.push_back(m); q.push_back(m);"] if "queue" in places else []
    text += ["  initial begin", *fill, *calls, "    $finish(0);",
             "  end", "endmodule", ""]
    return {f"{name}.sv": "\n".join(text), f"{name}.expected": "\n".join(expected) + "\n"}


def files():
    out = {}
    for element in ELEMENTS:
        for key in KEYS:
            out.update(design(element, key))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", type=Path, default=OUT, help="another directory for the files")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = args.out / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_associative_element_type_matrix: {name} is out of date; run "
                      "tools/gen_associative_element_type_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
