#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate array queries whose dimension is out of range (20.7, #75).

20.7 numbers the dimensions of an array from 1, the slowest varying, and
treats a keyword integer type as one packed [n-1:0] dimension and a string
as one dimension. When the dimension argument is out of range, $left,
$right, $low, $high, $increment and $size return 'x; their type is integer
whatever the dimension. slang ee345d42 rejected a constant dimension that is
out of range ("is not a valid dimension"), and gave such a query on an
associative array the type of its index; the slang fork patch for #75
returns 'x of type integer. A dimension held in a variable already gave 'x.

Axes: the subject: an unpacked array of a packed vector, the keyword type
int, a typedef of a packed vector, a string, an associative array with a
longint index, a dynamic array and a queue; the out-of-range dimensions 0,
-1 and one above the last, and the in-range dimensions as controls (their
values follow from the bounds by 20.7's rules; $right of the associative
dimension, its highest possible index, is not printed); the type of the
results ($typename); the container: a module's initial procedure, an
automatic task, a class method, the same queries with every dimension in a
variable (a control that passes without the patch), and, for the fixed-size
subjects, which may be queried in a constant expression, a module
localparam, a package localparam and a constant function. The illegal
neighbours stay errors: a dimension above 1 that names a dynamically sized
dimension (20.7.1), a dynamically sized type identifier with or without an
out-of-range dimension, an associative array with a string index, and the
constant queries 20.7 does not allow (a dynamic array, a variable
dimension).

$dimensions(string), which slang rejects as a dynamically sized type
identifier, and a constant out-of-range dimension of an associative array
with a string index are left out: the standard is not clear about either.
The expected values are computed below from 20.7, independently of SIR.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "arrays"
PREFIX = "array_query_dimension_range_"
VERSION = 1

FUNCTIONS = ("left", "right", "low", "high", "increment", "size")
X = "x"


def fixed(left, right):
    """The six results of 20.7 for a fixed-size dimension [left:right]."""
    increment = 1 if left >= right else -1
    low, high = (right, left) if increment == 1 else (left, right)
    return {"left": left, "right": right, "low": low, "high": high,
            "increment": increment, "size": high - low + 1}


def dynamic(size):
    """The six results for a dynamic array or queue dimension of this size."""
    return {"left": 0, "right": size - 1, "low": 0, "high": size - 1, "increment": -1,
            "size": size}


def associative(keys):
    """The results for an associative dimension with integral index; no $right."""
    return {"left": 0, "low": min(keys), "high": max(keys), "increment": -1, "size": len(keys)}


# tag: (name, declarations, statements that fill it, in-range dimensions,
#       number of dimensions, what it is, whether it has a fixed size)
SUBJECTS = {
    "unpacked_vector": ("v", ["logic [3:0] v [2];"], [], [fixed(0, 1), fixed(3, 0)], 2,
                        "an unpacked array of a packed vector", True),
    "int_keyword": ("int", [], [], [fixed(31, 0)], 1, "the keyword type int", True),
    "typedef_vector": ("nib_t", ["typedef bit [1:6] nib_t;"], [], [fixed(1, 6)], 1,
                       "a typedef of a packed vector", True),
    "string": ("s", ["string s;"], ['s = "abc";'], [], 1, "a string", False),
    "associative": ("aw", ["int aw[longint];"], ["aw[5] = 1;", "aw[-3] = 2;", "aw[12] = 3;"],
                    [associative((5, -3, 12)), fixed(31, 0)], 2,
                    "an associative array with a longint index", False),
    "dynamic": ("d", ["int d[];"], ["d = new[3];"], [dynamic(3), fixed(31, 0)], 2,
                "a dynamic array", False),
    "queue": ("q", ["int q[$];"], ["q.push_back(1);", "q.push_back(2);"],
              [dynamic(2), fixed(31, 0)], 2, "a queue", False),
}
RUN_CONTAINERS = ("initial", "task", "class_method", "variable_dimension")
CONSTANT_CONTAINERS = ("module_localparam", "package_localparam", "constant_function")
WHERE = {
    "initial": "in a module's initial procedure",
    "task": "in an automatic task",
    "class_method": "in a class method",
    "variable_dimension": "with the dimension in a variable",
    "module_localparam": "as module localparams",
    "package_localparam": "as package localparams",
    "constant_function": "in a constant function for localparams",
}


def lines_of(tag):
    """(label, [(function, dimension)], [expected]) for values, and the type line."""
    name, _, _, ranges, count, _, _ = SUBJECTS[tag]
    values = []
    for dimension in (0, -1, count + 1):
        values.append((f"dimension {dimension}", [(f, dimension) for f in FUNCTIONS],
                       [X] * len(FUNCTIONS)))
    for i, results in enumerate(ranges, 1):
        functions = [f for f in FUNCTIONS if f in results]
        values.append((f"dimension {i}", [(f, i) for f in functions],
                       [str(results[f]) for f in functions]))
    if tag == "string":
        values.append(("dimensions", [("dimensions", None)], ["1"]))
    types = [("left", count + 1), ("size", 0)]
    if ranges:
        types.append(("size", len(ranges)))
    return values, types


def call(function, subject, dimension, variable):
    if dimension is None:
        return f"${function}({subject})"
    if variable:
        return f"${function}({subject}, {dim_name(dimension)})"
    return f"${function}({subject}, {dimension})"


def dim_name(dimension):
    return f"dim_m{-dimension}" if dimension < 0 else f"dim_{dimension}"


def display(label, args, spec):
    fmt = label + ":" + (f" %{spec}" * len(args))
    return f'$display("{fmt}", {", ".join(args)});'


def run_test(tag, container):
    name, decls, fills, _, _, what, _ = SUBJECTS[tag]
    values, types = lines_of(tag)
    variable = container == "variable_dimension"
    body = list(fills)
    if variable:
        used = sorted({d for _, qs, _ in values for _, d in qs if d is not None})
        body = [f"{dim_name(d)} = {d};" for d in used] + body
    for label, queries, _ in values:
        body.append(display(label, [call(f, name, d, variable) for f, d in queries], "0d"))
    if not variable:
        body.append(display("types", [f"$typename({call(f, name, d, False)})"
                                      for f, d in types], "s"))
    expected = [f"{label}:" + "".join(f" {e}" for e in exp) for label, _, exp in values]
    if not variable:
        expected.append("types:" + " integer" * len(types))
    dims = []
    if variable:
        dims = ["int " + ", ".join(sorted({dim_name(d) for _, qs, _ in values for _, d in qs
                                           if d is not None})) + ";"]
    lines = header(f"{PREFIX}{tag}_{container}", container, what)
    if container in ("initial", "variable_dimension"):
        lines += ["module top;"] + [f"  {d}" for d in decls + dims] + ["  initial begin"]
        lines += [f"    {s}" for s in body] + ["  end", "endmodule"]
    elif container == "task":
        lines += ["module top;", "  task automatic run();"] + [f"    {d}" for d in decls]
        lines += [f"    {s}" for s in body] + ["  endtask", "  initial run();", "endmodule"]
    else:
        lines += ["class query_c;"] + [f"  {d}" for d in decls] + ["  function void run();"]
        lines += [f"    {s}" for s in body] + ["  endfunction", "endclass", "module top;",
                                               "  initial begin",
                                               "    automatic query_c c = new;", "    c.run();",
                                               "  end", "endmodule"]
    return {f"{PREFIX}{tag}_{container}.sv": "\n".join(lines) + "\n",
            f"{PREFIX}{tag}_{container}.expected": "\n".join(expected) + "\n",
            f"{PREFIX}{tag}_{container}.stderr": ""}


def constant_test(tag, container):
    name, decls, _, _, _, what, _ = SUBJECTS[tag]
    values, types = lines_of(tag)
    queries = [(f, d) for _, qs, _ in values for f, d in qs]
    prefix = "pkg::" if container == "package_localparam" else ""
    subject = name if name == "int" or not prefix else prefix + name
    params, shows, n = [], [], 0
    if container == "constant_function":
        function = ["  function automatic integer query(int which);"]
        function += [f"    {d}" for d in decls] + ["    case (which)"]
        function += [f"      {i}: return {call(f, name, d, False)};"
                     for i, (f, d) in enumerate(queries)]
        function += ["    endcase", "    return 0;", "  endfunction",
                     "  function automatic string types();"] + [f"    {d}" for d in decls]
        function += ["    return {" + ', " ", '.join(f"$typename({call(f, name, d, False)})"
                                                     for f, d in types) + "};",
                     "  endfunction"]
        params = [f"  localparam integer Q{i} = query({i});" for i in range(len(queries))]
        params.append("  localparam string T = types();")
    else:
        function = []
        params = [f"  localparam integer Q{i} = {call(f, name, d, False)};"
                  for i, (f, d) in enumerate(queries)]
    for label, qs, _ in values:
        shows.append("    " + display(label, [f"{prefix}Q{n + i}" for i in range(len(qs))], "0d"))
        n += len(qs)
    if container == "constant_function":
        shows.append('    $display("types: %s", T);')
    else:
        shows.append("    " + display("types", [f"$typename({call(f, subject, d, False)})"
                                                for f, d in types], "s"))
    expected = [f"{label}:" + "".join(f" {e}" for e in exp) for label, _, exp in values]
    expected.append("types:" + " integer" * len(types))
    lines = header(f"{PREFIX}{tag}_{container}", container, what)
    if container == "package_localparam":
        lines += ["package pkg;"] + [f"  {d}" for d in decls] + params
        lines += ["endpackage", "module top;"]
    elif container == "constant_function":
        lines += ["module top;"] + function + params
    else:
        lines += ["module top;"] + [f"  {d}" for d in decls] + params
    lines += ["  initial begin"] + shows + ["  end", "endmodule"]
    return {f"{PREFIX}{tag}_{container}.sv": "\n".join(lines) + "\n",
            f"{PREFIX}{tag}_{container}.expected": "\n".join(expected) + "\n",
            f"{PREFIX}{tag}_{container}.stderr": ""}


# tag, why, declarations, the statement, the text the error points at, the message
ILLEGAL = [
    ("dynamic_inner_dimension", "dimension 2 of a queue of queues is dynamically sized (20.7.1)",
     ["int dq[$][$];"], 'initial $display("%0d", $size(dq, 2));', "dq, 2",
     "cannot refer to a dynamically sized dimension with index 2 greater than 1"),
    ("dynamic_type", "the subject is a dynamically sized type identifier",
     ["typedef int da_t[];"], 'initial $display("%0d", $left(da_t));', "da_t)",
     "array query function '$left' cannot be called on a dynamically sized type identifier"),
    ("dynamic_type_out_of_range",
     "the subject is a dynamically sized type identifier, whatever the dimension",
     ["typedef int da_t[];"], 'initial $display("%0d", $left(da_t, 3));', "da_t, 3",
     "array query function '$left' cannot be called on a dynamically sized type identifier"),
    ("string_index", "the associative dimension has a string index",
     ["int sa[string];"], 'initial $display("%0d", $left(sa));', "sa)",
     "'$left' cannot be called with an associative array with non-integral (or wildcard)"
     " index type"),
    ("constant_dynamic", "a query of a dynamic array is not a constant expression",
     ["int dq[$][$];"], "localparam integer P = $size(dq, 1);", "dq, 1",
     "reference to non-constant variable 'dq' is not allowed in a constant expression"),
    ("constant_variable_dimension", "a dimension in a variable is not a constant expression",
     ["logic [3:0] v [2];", "int k = 0;"], "localparam integer P = $size(v, k);", "k)",
     "reference to non-constant variable 'k' is not allowed in a constant expression"),
]


def illegal_test(tag, why, declarations, statement, marker, message):
    name = f"{PREFIX}illegal_{tag}"
    lines = ["/*", f":name: {name}", f":description: illegal: {why} (#75)",
             ":tags: arrays query", ":type: elaboration", ":lrm: 1800-2023 20.7 20.7.1",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 75", f":generator: gen_array_query_dimension_range_matrix.py@{VERSION}",
             ":top_module: top", f":should_fail_because: {why}", None, "*/",
             "// Generated by tools/gen_array_query_dimension_range_matrix.py;"
             " edit the generator."]
    src = ["module top;"] + [f"  {d}" for d in declarations] + [f"  {statement}", "endmodule"]
    line = len(lines) + 1 + src.index(f"  {statement}")
    column = 2 + statement.index(marker) + 1
    lines[lines.index(None)] = f":expected_error: {line}:{column}: error: {message}"
    return {name + ".sv": "\n".join(lines + src) + "\n"}


def header(name, container, what):
    description = (f"array queries of {what} with out-of-range and in-range dimensions,"
                   f" {WHERE[container]}")
    return ["/*", f":name: {name}", f":description: {description} (#75)",
            ":tags: arrays query", ":type: simulation", ":lrm: 1800-2023 20.7 20.6.1",
            ":oracle: spec", ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
            ":issue: 75", f":generator: gen_array_query_dimension_range_matrix.py@{VERSION}",
            ":top_module: top", f":expected_stdout: @{name}.expected",
            f":expected_stderr: @{name}.stderr", "*/",
            "// Generated by tools/gen_array_query_dimension_range_matrix.py; edit the generator."]


def files():
    out = {}
    for tag, subject in SUBJECTS.items():
        for container in RUN_CONTAINERS:
            out.update(run_test(tag, container))
        if subject[6]:
            for container in CONSTANT_CONTAINERS:
                out.update(constant_test(tag, container))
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
                print(f"{name}: run tools/gen_array_query_dimension_range_matrix.py",
                      file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
