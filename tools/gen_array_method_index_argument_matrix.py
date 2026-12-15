#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate array method calls that give an index argument after no iterator (7.12, #175).

In the array method call syntax of 7.12 (Syntax 7-5) the iterator argument
and the comma with the index argument are separately optional. With no
iterator argument the iterator is called item; the index argument names the
index method of the iterator (7.12.4), index by default. So a.find(, p) with
(item > 4) is legal, and item.p is the position of the element. slang
ee345d42 rejected the empty iterator argument; the slang fork patch for #175
accepts it.

Axes: the spelling of the arguments, (, p) or (x, p) (a control that passes
either way); every locator, reduction and ordering method that takes a with
clause (7.12.1 to 7.12.3); a fixed-size array, a dynamic array and a queue;
the container: a module's initial procedure, an automatic task, a class
method (the array is a class property; kirimasim does not run the methods
of a fixed-size class property yet, so that one is left out) and a package
function, run at run time. kirimasim does not run the
index method yet ("system function index" is reported as unsupported), so
the calls run at run time do not call it; the calls that do are evaluated
as constants, by a constant function for a module or package localparam,
on the same three arrays and on an associative array with int keys. The
illegal neighbours leave the index argument empty, give a number for it, or
give three arguments; they stay errors.

Locators return their results in an unspecified order (7.12.1), so they are
sorted before they are printed; unique() and unique_index() keep one element
of each group, which one is left open, so only their sizes are printed; the
with expressions of min(), max(), sort() and rsort() have no ties. The
expected values are computed below from 7.12, independently of SIR.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "arrays"
PREFIX = "array_method_index_argument_"
VERSION = 1

VALUES = (6, 5, 2, 7, 3)
KEYS = (10, 20, 30, 40, 50)  # of the associative array
KINDS = {
    "fixed": "int a[5] = '{6, 5, 2, 7, 3};",
    "dynamic": "int a[] = '{6, 5, 2, 7, 3};",
    "queue": "int a[$] = '{6, 5, 2, 7, 3};",
    "associative": "int a[int] = '{10:6, 20:5, 30:2, 40:7, 50:3};",
}
RUN_CONTAINERS = ("initial", "task", "class_method", "package_function")
CONSTANT_CONTAINERS = ("constant_module", "constant_package")
SPELLINGS = {"omitted": ("", "item"), "named": ("x", "x")}


def run_calls(it):
    """(method, with expression, how the result is shown, expected text)."""
    v = VALUES
    keyed = {"%5": [x % 5 for x in v], "^1": [x ^ 1 for x in v]}
    big = [i for i, x in enumerate(v) if x > 4]

    def words(xs):
        return "".join(f" {x}" for x in xs)

    def acc(op, xs):
        out = xs[0]
        for x in xs[1:]:
            out = op(out, x)
        return out

    by = sorted(range(5), key=lambda i: keyed["^1"][i])
    return [
        ("find", f"{it} > 4", "sorted", words(sorted(v[i] for i in big))),
        ("find_index", f"{it} > 4", "sorted", words(big)),
        ("find_first", f"{it} > 4", "queue", words([v[big[0]]])),
        ("find_first_index", f"{it} > 4", "queue", words([big[0]])),
        ("find_last", f"{it} > 4", "queue", words([v[big[-1]]])),
        ("find_last_index", f"{it} > 4", "queue", words([big[-1]])),
        ("sum", f"{it} * 2", "value", f" {sum(2 * x for x in v)}"),
        ("product", f"{it} - 1", "value", f" {acc(lambda a, b: a * b, [x - 1 for x in v])}"),
        ("and", f"{it} | 8", "value", f" {acc(lambda a, b: a & b, [x | 8 for x in v])}"),
        ("or", f"{it} & 3", "value", f" {acc(lambda a, b: a | b, [x & 3 for x in v])}"),
        ("xor", f"{it}", "value", f" {acc(lambda a, b: a ^ b, list(v))}"),
        ("min", f"{it} % 5", "queue", words([v[keyed['%5'].index(min(keyed['%5']))]])),
        ("max", f"{it} % 5", "queue", words([v[keyed['%5'].index(max(keyed['%5']))]])),
        ("unique", f"{it} % 2", "size", f" {len({x % 2 for x in v})}"),
        ("unique_index", f"{it} % 2", "size", f" {len({x % 2 for x in v})}"),
        ("sort", f"{it} ^ 1", "array", words(v[i] for i in by)),
        ("rsort", f"{it} ^ 1", "array", words(v[i] for i in reversed(by))),
    ]


def run_body(spelling, pad):
    name, it = SPELLINGS[spelling]
    args = f"({name}, p)"
    body, expected = [], []
    for method, expr, show, text in run_calls(it):
        call = f"a.{method}{args} with ({expr})"
        if show == "sorted":
            body += [f"{pad}r = {call};", f"{pad}r.sort();",
                     f'{pad}$display("{method}:%s", text(r));']
        elif show == "queue":
            body += [f"{pad}r = {call};", f'{pad}$display("{method}:%s", text(r));']
        elif show == "size":
            body += [f"{pad}r = {call};", f'{pad}$display("{method}: %0d", r.size());']
        elif show == "value":
            body += [f'{pad}$display("{method}: %0d", {call});']
        else:
            body += [f"{pad}{call};", f'{pad}t = "";',
                     f'{pad}foreach (a[i]) t = {{t, $sformatf(" %0d", a[i])}};',
                     f'{pad}$display("{method}:%s", t);']
        expected.append(f"{method}:{text}")
    return body, expected


def text_function(pad, method=False):
    lifetime = "" if method else "automatic "
    return [f"{pad}function {lifetime}string text(int r[$]);", f'{pad}  string t = "";',
            f'{pad}  foreach (r[i]) t = {{t, $sformatf(" %0d", r[i])}};', f"{pad}  return t;",
            f"{pad}endfunction"]


def constant_cases(kind, it):
    """(statements, return expression, expected value) of the constant function."""
    pairs = list(zip(KEYS if kind == "associative" else range(5), VALUES))
    first = next(i for i, _ in pairs if i > 1)
    return [
        ([], f"a.sum(_ARGS_) with ({it}.p)", sum(i for i, _ in pairs)),
        ([], f"a.sum(_ARGS_) with ({it} * {it}.p)", sum(i * x for i, x in pairs)),
        (["r = a.find_index(_ARGS_) with (" + it + " > " + it + ".p);"], "r.size()",
         sum(1 for i, x in pairs if x > i)),
        (["r = a.find_first_index(_ARGS_) with (" + it + ".p > 1);"], "r[0]", first),
        (["s = a.max(_ARGS_) with (" + it + ".p);"], "s[0]", max(pairs)[1]),
        (["s = a.min(_ARGS_) with (" + it + ".p);"], "s[0]", min(pairs)[1]),
        (["s = a.find(_ARGS_) with (" + it + " == " + it + ".p + 4);"], "s.sum()",
         sum(x for i, x in pairs if x == i + 4)),
    ]


def run_test(container, kind, spelling):
    name = f"{PREFIX}{spelling}_{container}_{kind}"
    body, expected = run_body(spelling, "    ")
    decl = KINDS[kind]
    where = {"initial": "a module's initial procedure", "task": "an automatic task",
             "class_method": "a class method", "package_function": "a package function"}
    lines = header(name, f"{describe(spelling)} on a {kind} array in {where[container]}",
                   "7.12 7.12.1 7.12.2 7.12.3", fourstate="no", stdout=True)
    locals_ = ["    int r[$];", '    string t;']
    if container == "initial":
        lines += ["module top;", f"  {decl}"] + text_function("  ")
        lines += ["  initial begin"] + locals_ + body + ["  end", "endmodule"]
    elif container == "task":
        lines += ["module top;"] + text_function("  ") + ["  task automatic run();", f"    {decl}"]
        lines += locals_ + body + ["  endtask", "  initial run();", "endmodule"]
    elif container == "class_method":
        lines += ["class holder_c;", f"  {decl}"] + text_function("  ", method=True)
        lines += ["  function void run();"] + locals_ + body + ["  endfunction", "endclass",
                                                                 "module top;", "  initial begin",
                                                                 "    automatic holder_c h = new;",
                                                                 "    h.run();", "  end",
                                                                 "endmodule"]
    else:
        lines += ["package pkg;"] + text_function("  ")
        lines += ["  function automatic void run();", f"    {decl}"] + locals_ + body
        lines += ["  endfunction", "endpackage", "module top;", "  initial pkg::run();",
                  "endmodule"]
    return {name + ".sv": "\n".join(lines) + "\n",
            name + ".expected": "\n".join(expected) + "\n", name + ".stderr": ""}


def constant_test(container, kind, spelling):
    name = f"{PREFIX}{spelling}_{container}_{kind}"
    arg, it = SPELLINGS[spelling]
    cases = constant_cases(kind, it)
    function = ["  function automatic int value(int which);", f"    {KINDS[kind]}",
                "    int r[$];",
                "    int s[$];", "    case (which)"]
    for i, (statements, result, _) in enumerate(cases):
        stmts = " ".join(s.replace("_ARGS_", f"{arg}, p") for s in statements)
        ret = result.replace("_ARGS_", f"{arg}, p")
        function.append(f"      {i}: begin {stmts + ' ' if stmts else ''}return {ret}; end")
    function += ["    endcase", "    return -1;", "  endfunction"]
    params = [f"  localparam int V{i} = value({i});" for i in range(len(cases))]
    prefix = "pkg::" if container == "constant_package" else ""
    shows = [f'    $display("V{i}: %0d", {prefix}V{i});' for i in range(len(cases))]
    where = "a module localparam" if container == "constant_module" else "a package localparam"
    lines = header(name, f"{describe(spelling)} on a {kind} array, calling the index method in a"
                   f" constant function for {where}", "7.12 7.12.1 7.12.3 7.12.4 13.4.3",
                   fourstate="no", stdout=True)
    if container == "constant_package":
        lines += ["package pkg;"] + function + params + ["endpackage", "module top;"]
    else:
        lines += ["module top;"] + function + params
    lines += ["  initial begin"] + shows + ["  end", "endmodule"]
    expected = [f"V{i}: {value}" for i, (_, _, value) in enumerate(cases)]
    return {name + ".sv": "\n".join(lines) + "\n",
            name + ".expected": "\n".join(expected) + "\n", name + ".stderr": ""}


# tag, why, the call, the text slang reports, the text the error points at
ILLEGAL = [
    ("empty_arguments", "the index argument after the comma is empty",
     "r = a.find(,) with (item > 4);", "empty argument not allowed", ")"),
    ("empty_index", "the index argument after the iterator argument is empty",
     "r = a.find(x, ) with (x > 4);", "empty argument not allowed", ")"),
    ("number_index", "the index argument is a number, not a name",
     "r = a.find(, 1) with (item > 4);", "expected name of iterator for use with 'with' expression",
     "1)"),
    ("three_arguments", "the call gives three arguments",
     "r = a.find(, p, q) with (item > 4);",
     "too many arguments for 'find'; expected 2 but 3 were provided", "(, p, q)"),
]


def illegal_test(tag, why, call, message, marker):
    name = f"{PREFIX}illegal_{tag}"
    head = header(name, f"illegal: {why}", "7.12 7.12.4", fourstate="no", stdout=False,
                  why=why)
    src = ["module top;", "  int a[5] = '{6, 5, 2, 7, 3};", "  int r[$];", "  initial begin",
           f"    {call}", "  end", "endmodule"]
    line = len(head) + 1 + src.index(f"    {call}")
    column = len("    ") + call.index(marker) + 1
    head[head.index(None)] = f":expected_error: {line}:{column}: error: {message}"
    return {name + ".sv": "\n".join(head + src) + "\n"}


def describe(spelling):
    if spelling == "omitted":
        return "array methods given an index argument and no iterator argument, (, p),"
    return "array methods given both arguments, (x, p),"


def header(name, description, clauses, fourstate, stdout, why=None):
    lines = ["/*", f":name: {name}", f":description: {description} (#175)",
             ":tags: arrays methods", f":type: {'simulation' if stdout else 'elaboration'}",
             f":lrm: 1800-2023 {clauses}", ":oracle: spec", ":spec_check: ai",
             f":fourstate: {fourstate}", ":nondeterministic: no", ":issue: 175",
             f":generator: gen_array_method_index_argument_matrix.py@{VERSION}",
             ":top_module: top"]
    if stdout:
        lines += [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
    else:
        lines += [f":should_fail_because: {why}", None]
    lines += ["*/", "// Generated by tools/gen_array_method_index_argument_matrix.py;"
              " edit the generator."]
    return lines


def files():
    out = {}
    for spelling in SPELLINGS:
        for container in RUN_CONTAINERS:
            for kind in ("fixed", "dynamic", "queue"):
                # kirimasim does not run the array methods of a fixed-size
                # array that is a class property yet.
                if (container, kind) != ("class_method", "fixed"):
                    out.update(run_test(container, kind, spelling))
        for container in CONSTANT_CONTAINERS:
            for kind in KINDS:
                out.update(constant_test(container, kind, spelling))
    for case in ILLEGAL:
        out.update(illegal_test(*case))
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    bad = False
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"{name}: run tools/gen_array_method_index_argument_matrix.py",
                      file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
