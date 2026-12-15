#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of a foreach over nested dimensions whose body
removes an entry of the outer dimension (UNSPECIFIED_BEHAVIOR.md J9 and
J11; TEST_SUITE.md, "Mechanism matrix") in tests/suite/proc/.

  tools/gen_foreach_holder_delete_matrix.py           # writes the files
  tools/gen_foreach_holder_delete_matrix.py --check   # exit 1 if a file differs from what it would write

The rules (12.7.3 leaves the result undefined; J11 approved 2026-12-15,
#238): an inner dimension goes on only while the entry of the outer
dimension that holds it is present, a key of an associative array that is
still in it, or an index of a queue or dynamic array below its current
size. The loop checks this before each step of the inner dimension, so
its own reads never warn. The outer dimension goes on by its own rule: an associative one with
the least key now present greater than the one just visited (J9), a
positional one up to the size it had on entry (12.7.3).

The axes: the kind of the outer dimension and of the inner one
(associative, queue, dynamic array), whether the two are inside a fixed
dimension of two elements (int a[2][..][..], whose element 1 is filled
and iterated as a[i, k, j]; not in a class, where such a property's
container methods are not supported yet), the container (an initial procedure,
a class method, an automatic task whose body waits), and what the body
removes when it visits the first element of the second outer entry: that
entry itself (delete(k) of an associative array or a queue, delete() of a
dynamic array), or another one (the next key, the next element, or the
last element by new[2](a)). The body reads no element itself, so the
standard error is empty. The expected visits come from model() below, without reading kirimasim's code.
"""

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "proc"
PREFIX = "foreach_holder_delete_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

KINDS = {"assoc": "[int]", "queue": "[$]", "dynamic": "[]"}
CONTAINERS = ["initial", "method", "task"]
SCENARIOS = ["this", "other"]


def model(outer_kind, inner_kind, scenario):
    """The visits (k, j) and the outer size at the end, by the rules above."""
    def inner():
        return {0: 0, 1: 0} if inner_kind == "assoc" else [0, 0]

    outer = {1: inner(), 2: inner(), 3: inner()} if outer_kind == "assoc" else \
        [inner(), inner(), inner()]
    trigger_k = 2 if outer_kind == "assoc" else 1
    state = {"outer": outer}
    visits = []

    def present(k):
        o = state["outer"]
        return k in o if outer_kind == "assoc" else k < len(o)

    def remove(k):
        o = state["outer"]
        if outer_kind == "assoc":
            if scenario == "this":
                del o[k]
            else:
                del o[min(x for x in o if x > k)]
        elif outer_kind == "queue":
            o.pop(k if scenario == "this" else k + 1)
        else:
            state["outer"] = [] if scenario == "this" else o[:2]

    def body(k, j):
        visits.append((k, j))
        if (k, j) == (trigger_k, 0):
            remove(k)

    def inner_loop(k):
        if not present(k):
            return
        container = state["outer"][k]
        if inner_kind == "assoc":
            if not container:
                return
            j = min(container)
            while True:
                body(k, j)
                if not present(k):
                    return
                container = state["outer"][k]
                later = [x for x in container if x > j]
                if not later:
                    return
                j = min(later)
        else:
            limit = len(container)
            j = 0
            while True:
                if not present(k) or j >= limit:
                    return
                body(k, j)
                j += 1

    if outer_kind == "assoc":
        if state["outer"]:
            k = min(state["outer"])
            while True:
                inner_loop(k)
                later = [x for x in state["outer"] if x > k]
                if not later:
                    break
                k = min(later)
    else:
        for k in range(len(state["outer"])):
            inner_loop(k)
    return visits, len(state["outer"])


def fill(outer_kind, inner_kind, name):
    """Statements that give the outer array three entries of two elements."""
    lines = []
    if inner_kind == "assoc":
        lines += ["e[0] = 0;", "e[1] = 0;"]
    elif inner_kind == "queue":
        lines += ["e = '{0, 0};"]
    else:
        lines += ["e = new[2];"]
    if outer_kind == "assoc":
        lines += [f"{name}[{k}] = e;" for k in (1, 2, 3)]
    elif outer_kind == "queue":
        lines += [f"{name}.push_back(e);" for _ in range(3)]
    else:
        lines += [f"{name} = new[3];"] + [f"{name}[{k}] = e;" for k in range(3)]
    return lines


def removal(outer_kind, scenario, name):
    if outer_kind == "assoc":
        return f"{name}.delete(k);" if scenario == "this" else f"{name}.delete(k + 1);"
    if outer_kind == "queue":
        return f"{name}.delete(k);" if scenario == "this" else f"{name}.delete(k + 1);"
    return f"{name}.delete();" if scenario == "this" else f"{name} = new[2]({name});"


def test(outer_kind, inner_kind, container, wrapped):
    fixed = "fixed_" if wrapped else ""
    name = f"{PREFIX}{fixed}{outer_kind}_of_{inner_kind}_{container}"
    trigger_k = 2 if outer_kind == "assoc" else 1
    decl = f"int a{'[2]' if wrapped else ''}{KINDS[outer_kind]}{KINDS[inner_kind]};"
    # The array whose entries are removed, and the loop's indices.
    target = "a[1]" if wrapped else "a"
    indices = "i, k, j" if wrapped else "k, j"
    shown = ('"%0d.%0d.%0d ", i, k, j' if wrapped else '"%0d.%0d ", k, j')
    when = f"i == 1 && k == {trigger_k}" if wrapped else f"k == {trigger_k}"
    edecl = f"int e{KINDS[inner_kind]};"
    lines = ["/*", f":name: {name}",
             f":description: a foreach over {outer_kind} of {inner_kind} dimensions"
             f"{' in a fixed array' if wrapped else ''} whose body "
             f"removes an outer entry, in {'an initial procedure' if container == 'initial' else 'a class method' if container == 'method' else 'an automatic task that waits'}: "
             "the inner dimension of a removed entry ends, and the loop's own reads do not warn",
             ":tags: proc", ":type: simulation", ":lrm: 1800-2023 12.7.3 7.8 7.10 7.5",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             f":generator: gen_foreach_holder_delete_matrix.py@{VERSION}", ":top_module: top",
             f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr", "*/",
             "// Generated by tools/gen_foreach_holder_delete_matrix.py; change the generator, "
             "not this file."]
    wait = "#1 " if container == "task" else ""
    body = []
    for scenario in SCENARIOS:
        body += [f"// {scenario}"] + fill(outer_kind, inner_kind, target)
        body += [f"foreach (a[{indices}]) begin",
                 f"  {wait}$write({shown});",
                 f"  if ({when} && j == 0) {removal(outer_kind, scenario, target)}",
                 "end",
                 f'$display("| %0d", {target}.size());',
                 f"{target}.delete();"]
        if inner_kind == "assoc":
            body.append("e.delete();")
    if container == "initial":
        lines += ["module top;", f"  {decl}", f"  {edecl}", "  initial begin"]
        lines += ["    " + b for b in body]
        lines += ["  end", "endmodule"]
    elif container == "method":
        lines += ["class holder;", f"  {decl}", f"  {edecl}", "  function void run();"]
        lines += ["    " + b for b in body]
        lines += ["  endfunction", "endclass", "module top;",
                  "  holder h;", "  initial begin", "    h = new;", "    h.run();", "  end",
                  "endmodule"]
    else:
        lines += ["module top;", "  task automatic run();", f"    {decl}", f"    {edecl}"]
        lines += ["    " + b for b in body]
        lines += ["  endtask", "  initial run();", "endmodule"]
    expected = []
    for scenario in SCENARIOS:
        visits, size = model(outer_kind, inner_kind, scenario)
        prefix = "1." if wrapped else ""
        expected.append("".join(f"{prefix}{k}.{j} " for k, j in visits) + f"| {size}")
    return name, lines, expected


def files():
    out = {}
    for wrapped in (False, True):
        for outer_kind in KINDS:
            for inner_kind in KINDS:
                for container in CONTAINERS:
                    # A method of a container in a fixed array that is a
                    # class property is not supported yet.
                    if wrapped and container == "method":
                        continue
                    name, lines, expected = test(outer_kind, inner_kind, container, wrapped)
                    out[f"{name}.sv"] = "\n".join(lines) + "\n"
                    out[f"{name}.expected"] = "\n".join(expected) + "\n"
                    # The loop's own reads give no warning.
                    out[f"{name}.stderr"] = ""
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    out = files()
    for name, text in out.items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_foreach_holder_delete_matrix: {name} is out of date; run "
                      "tools/gen_foreach_holder_delete_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    if args.check:
        for path in sorted(OUT.glob(f"{PREFIX}*")):
            if path.name not in out:
                print(f"gen_foreach_holder_delete_matrix: {path.name} is not generated; "
                      "remove it", file=sys.stderr)
                bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
