#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""foreach over an associative array whose body adds or deletes keys
(IEEE 1800-2023 12.7.3, 7.8, 7.9.6; UNSPECIFIED_BEHAVIOR J8, J9;
SIR_SPEC.md 5.8; TEST_SUITE.md).

  tools/gen_assoc_foreach_change_matrix.py           # writes the files
  tools/gen_assoc_foreach_change_matrix.py --check   # exit 1 if a file differs

The rule (J9, kirimasim's choice where 12.7.3 leaves the result
undefined): foreach starts at the least key present, and after each
iteration continues with the least key now present that is greater than
the key just visited, in the order of the index type. Deleting the
visited key does not move that point; a key inserted after it is visited
and one inserted before it is not; the loop ends when no greater key is
present.

The matrix: the index type (int, string, an unpacked structure of two
ints, a class, whose keys are ordered by creation, J8) x what the body
does when it visits the second key (nothing, delete the visited key,
delete a later key, delete an earlier key, insert a key between the
visited one and the next, insert a key before the visited one) x the
dimension iterated (`foreach (a[k])` over the outer dimension of
`int a[key][int]`, or `foreach (a[i, k])` over the inner dimension of
`int a[key][key]`, whose one outer key is also of the index type) x the
container (a module's initial procedure,
a class method over a property, an automatic task with a delay in the
body). The keys are labelled 10, 20, 30, 40 and 50; the inserted ones 25
(for a class, a new object, labelled 60, as a new object is the greatest)
and 15 (for a class, an object labelled 5 created before the others).
Each design prints the labels it visits and the size at the end. The
expected output is computed below from the rule; no other simulator's
output is used. All are simulation tests in tests/suite/containers/.

Not covered: a body that deletes the outer entry while an inner
dimension of it is iterated, after which the loop reads the inner array
through a key no longer present; that read is a separate mechanism.
"""
import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "containers"
PREFIX = "assoc_foreach_change_"
# The version of the rules below (TEST_SUITE.md, :generator:).
VERSION = 1
KEYS = ("int", "string", "struct", "class")
ACTIONS = ("none", "delete_visited", "delete_later", "delete_earlier", "insert_between",
           "insert_before")
PLACES = ("outer", "inner")
CONTAINERS = ("initial", "method", "task")
LABELS = (10, 20, 30, 40, 50)

KEY_DECLS = {
    "int": ["typedef int key_t;",
            "function automatic key_t mk(int n); return n; endfunction",
            "function automatic int label(key_t k); return k; endfunction"],
    "string": ["typedef string key_t;",
               'function automatic key_t mk(int n); return $sformatf("k%0d", n); endfunction',
               "function automatic int label(key_t k); return k.substr(1, 2).atoi(); endfunction"],
    "struct": ["typedef struct { int hi; int lo; } key_t;",
               "function automatic key_t mk(int n); key_t k; k.hi = n / 10; k.lo = n % 10; "
               "return k; endfunction",
               "function automatic int label(key_t k); return k.hi * 10 + k.lo; endfunction"],
    "class": ["class key_t; int v; function new(int n); v = n; endfunction endclass",
              "key_t made[int];",
              "function automatic key_t mk(int n); if (!made.exists(n)) made[n] = new(n); "
              "return made[n]; endfunction",
              "function automatic int label(key_t k); return k.v; endfunction"],
}


def inserted(key, action):
    if action == "insert_between":
        return 60 if key == "class" else 25
    return 5 if key == "class" else 15


def expected(key, action):
    """The labels visited and the size at the end, by J9."""
    present = set(LABELS)
    visits, current = [], min(present)
    while True:
        visits.append(current)
        if current == 20:
            if action == "delete_visited":
                present.discard(20)
            elif action == "delete_later":
                present.discard(40)
            elif action == "delete_earlier":
                present.discard(10)
            elif action in ("insert_between", "insert_before"):
                present.add(inserted(key, action))
        later = [k for k in present if k > current]
        if not later:
            break
        current = min(later)
    return " ".join(str(v) for v in visits) + f" | {len(present)}"


def statement(action, key, place, array):
    """What the body does at the second key."""
    target = array if place == "outer" else f"{array}[i]"
    if action == "none":
        return None
    if action == "delete_visited":
        return f"{target}.delete(k);"
    if action == "delete_later":
        return f"{target}.delete(mk(40));"
    if action == "delete_earlier":
        return f"{target}.delete(mk(10));"
    value = inserted(key, action)
    return f"{target}[mk({value})][0] = 0;" if place == "outer" else \
        f"{target}[mk({value})] = 0;"


def design(name, key, action, place, container):
    array = "a"
    decl = "int a[key_t][int];" if place == "outer" else "int a[key_t][key_t];"
    fill = ("foreach (labels[n]) a[mk(labels[n])][0] = 0;" if place == "outer"
            else "foreach (labels[n]) a[mk(1)][mk(labels[n])] = 0;")
    loop = "foreach (a[k])" if place == "outer" else "foreach (a[i, k])"
    size = "a.size()" if place == "outer" else "a[mk(1)].size()"
    act = statement(action, key, place, array)
    body = ["begin"]
    if container == "task":
        body.append("  #1;")
    body.append('  $write("%0d ", label(k));')
    if act:
        body.append(f"  if (label(k) == 20) {act}")
    body.append("end")
    walk = [loop] + body + [f'$display("| %0d", {size});']
    head = ["/*", f":name: {name}",
            ":description: foreach over an associative array whose body changes its keys "
            "continues with the least key now present that is greater than the key just "
            "visited (UNSPECIFIED_BEHAVIOR J9).",
            ":tags: containers associative foreach", ":type: simulation",
            ":lrm: 1800-2023 12.7.3 7.8 7.9.6", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_assoc_foreach_change_matrix.py@{VERSION}", ":issue: 224",
            ":top_module: top", f":expected_stdout: @{name}.expected", ":timeout: 15", "*/",
            "// Generated by tools/gen_assoc_foreach_change_matrix.py; change the generator, "
            "not this file."]
    labels = "int labels[] = '{" + ", ".join(str(v) for v in LABELS) + "};"
    # The class keys are made in label order, the one inserted before
    # first, so that creation order is label order (J8).
    make = "void'(mk(5));" if key == "class" else ""
    lines = ["module top;"] + ["  " + d for d in KEY_DECLS[key]]
    if container == "method":
        lines += ["  class runner;", f"    {decl}", f"    {labels}",
                  "    function void run();", f"      {fill}"]
        lines += ["      " + w for w in walk]
        lines += ["    endfunction", "  endclass", "  runner r = new;",
                  "  initial begin"]
        if make:
            lines.append(f"    {make}")
        lines += ["    foreach (r.labels[n]) void'(mk(r.labels[n]));" if key == "class" else None,
                  "    r.run();", "  end"]
        lines = [line for line in lines if line is not None]
    else:
        lines += [f"  {decl}", f"  {labels}"]
        inner = ["    " + w for w in walk]
        if container == "task":
            lines += ["  task automatic walk();"] + inner + ["  endtask"]
        lines += ["  initial begin"]
        if make:
            lines += [f"    {make}", "    foreach (labels[n]) void'(mk(labels[n]));"]
        lines.append(f"    {fill}")
        lines += ["    walk();"] if container == "task" else inner
        lines.append("  end")
    lines.append("endmodule")
    return {f"{name}.sv": "\n".join(head + lines) + "\n",
            f"{name}.expected": expected(key, action) + "\n"}


def files():
    out = {}
    for key in KEYS:
        for action in ACTIONS:
            for place in PLACES:
                for container in CONTAINERS:
                    name = f"{PREFIX}{key}_{action}_{place}_{container}"
                    out.update(design(name, key, action, place, container))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob(PREFIX + "*")} if OUT.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(OUT / name)
        if not args.check:
            (OUT / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    designs = sum(1 for name in wanted if name.endswith(".sv"))
    print(f"associative foreach change matrix: {designs} designs")
    return 0


if __name__ == "__main__":
    sys.exit(main())
