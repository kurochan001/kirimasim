#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of semaphores and mailboxes (P5.1:
docs/notes/p5-semaphore-mailbox-proposal.md; TEST_SUITE.md, "Mechanism
matrix").

  tools/gen_sync_objects_matrix.py           # writes the files
  tools/gen_sync_objects_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 15.3, 15.4; SCHEDULER_SPEC.md 10.7): a semaphore
holds the keys new and put give; get waits until its keys are there, in a
first-in, first-out queue; try_get takes them or returns 0 at once. A
mailbox with a type parameter keeps its messages in order; put waits
while a bounded mailbox is full and get and peek while it is empty; the
try forms return 0 instead of waiting; peek leaves the message. A
process that ends while it waits leaves the queue.

Every step happens at a time of its own (#1 apart), so no two processes
meet in one time slot; the outputs follow from the rules. The axes: the
scenario x where the object is held (a module variable, a class property
used through a handle), and for mailboxes the message type (int, string,
class handle). All are simulation tests in tests/suite/proc/.
kirimasim's rule I11 (try_get does not pass a waiting get) has a design of
its own here, with the oracle `spec choice`.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "sync_object_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

HOLDERS = ("module", "property")

SEMAPHORE = {
    "keys": (["S = new(2);", "S.get(2);", '$display("got 2 at %0t", $time);', "S.put(1);",
              "r = S.try_get(1);", '$display("try %0d", r);', "r = S.try_get(1);",
              '$display("try %0d", r);'],
             ["got 2 at 0", "try 1", "try 0"]),
    "wait": (["S = new;",
              "fork begin S.get(1); $display(\"got at %0t\", $time); end "
              "begin #3 S.put(1); $display(\"put at %0t\", $time); end join"],
             ["put at 3", "got at 3"]),
    "order": (["S = new(1);",
               "fork begin S.get(2); $display(\"two at %0t\", $time); end "
               "begin #1 S.get(1); $display(\"one at %0t\", $time); end "
               "begin #3 S.put(1); #2 S.put(1); end join"],
              ["two at 3", "one at 5"]),
    "killed": (["S = new;",
                "fork begin p = process::self(); S.get(5); $display(\"not printed\"); end "
                "begin #1 S.get(1); $display(\"one at %0t\", $time); end "
                "begin #2 p.kill(); #1 S.put(1); end join"],
               ["one at 3"]),
}

MESSAGES = {"int": ("int", "{i}", "%0d", "{i}"), "string": ("string", '"m{i}"', "%s", "m{i}"),
            "handle": ("item", "it{i}", "%0d", "{i}")}

MAILBOX = {
    "order": (["M = new;", "M.put(V1);", "M.put(V2);", '$display("num %0d", M.num());', "M.get(x);",
               '$display("get FMT", SHOW);', "M.peek(x);", '$display("peek FMT num %0d", SHOW, M.num());',
               "M.get(x);", '$display("get FMT num %0d", SHOW, M.num());'],
              ["num 2", "get V1", "peek V2 num 1", "get V2 num 0"]),
    "wait_get": (["M = new;",
                  "fork begin M.get(x); $display(\"got FMT at %0t\", SHOW, $time); end "
                  "begin #2 M.put(V3); end join"],
                 ["got V3 at 2"]),
    "bounded": (["M = new(1);", "M.put(V1);", "r = M.try_put(V2);", '$display("try_put %0d", r);',
                 "fork begin M.put(V2); $display(\"put at %0t\", $time); end "
                 "begin #2 M.get(x); $display(\"got FMT at %0t\", SHOW, $time); end join",
                 "M.get(x);", '$display("then FMT", SHOW);'],
                ["try_put 0", "got V1 at 2", "put at 2", "then V2"]),
    "try_empty": (["M = new;", "r = M.try_get(x);", '$display("try_get %0d", r);',
                   "r = M.try_peek(x);", '$display("try_peek %0d", r);', "M.put(V1);",
                   "r = M.try_peek(x);", '$display("try_peek %0d FMT", r, SHOW);',
                   "r = M.try_get(x);", '$display("try_get %0d FMT num %0d", r, SHOW, M.num());'],
                  ["try_get 0", "try_peek 0", "try_peek 1 V1", "try_get 1 V1 num 0"]),
}


def wrap(holder, declaration, prologue, body):
    """The object as a module variable, or as a property of h."""
    lines = ["class item; int id; function new(int i); id = i; endfunction endclass"]
    if holder == "module":
        lines += ["module top;", f"  {declaration} obj;"] + [f"  {d}" for d in prologue]
        lines += ["  initial begin"] + [f"    {s}" for s in body] + ["  end", "endmodule"]
        return lines, "obj"
    lines += ["class holder;", f"  {declaration} obj;", "endclass", "module top;", "  holder h;"]
    lines += [f"  {d}" for d in prologue]
    lines += ["  initial begin", "    h = new;"] + [f"    {s}" for s in body] + ["  end", "endmodule"]
    return lines, "h.obj"


def header(name, description, lrm, choice=False):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc sync class",
            ":type: simulation", f":lrm: 1800-2023 {lrm}",
            ":oracle: spec choice" if choice else ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", f":nondeterministic: {'yes' if choice else 'no'}",
            f":generator: gen_sync_objects_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_sync_objects_matrix.py; change the generator, not this "
            "file."]


def files():
    out = {}
    for (scenario, (body, expected)), holder in itertools.product(SEMAPHORE.items(), HOLDERS):
        name = f"{PREFIX}semaphore_{scenario}_{holder}"
        lines, ref = wrap(holder, "semaphore", ["int r;", "process p;"], [])
        lines, ref = wrap(holder, "semaphore", ["int r;", "process p;"],
                          [s.replace("S.", ref + ".").replace("S =", ref + " =") for s in body])
        text = header(name, f"a semaphore held as a {holder.replace('module', 'module variable')}"
                            f": {scenario.replace('_', ' ')}", "15.3 9.7") + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    for (scenario, (body, expected)), holder, (kind, (t, value, fmt, shown)) in itertools.product(
            MAILBOX.items(), HOLDERS, MESSAGES.items()):
        name = f"{PREFIX}mailbox_{scenario}_{kind}_{holder}"
        prologue = [f"{t} x;", "int r;"]
        if kind == "handle":
            prologue.append("item it1, it2, it3;")
        show = "x.id" if kind == "handle" else "x"
        steps = []
        if kind == "handle":
            steps.append("it1 = new(1); it2 = new(2); it3 = new(3);")
        for s in body:
            for i in (1, 2, 3):
                s = s.replace(f"V{i}", value.format(i=i))
            s = s.replace("FMT", fmt).replace("SHOW", show)
            steps.append(s)
        lines, ref = wrap(holder, f"mailbox #({t})", prologue, [])
        lines, ref = wrap(holder, f"mailbox #({t})", prologue,
                          [s.replace("M.", ref + ".").replace("M =", ref + " =") for s in steps])
        exp = []
        for line in expected:
            for i in (1, 2, 3):
                line = line.replace(f"V{i}", shown.format(i=i))
            exp.append(line)
        text = header(name, f"a mailbox of {kind} messages held as a "
                            f"{holder.replace('module', 'module variable')}: "
                            f"{scenario.replace('_', ' ')}", "15.4") + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(exp) + "\n"
    # I11: try_get does not pass a waiting get. The standard leaves this
    # open, so the other outcome is allowed too.
    name = f"{PREFIX}semaphore_try_behind_waiter"
    lines, _ = wrap("module", "semaphore", ["int r;"],
                    ["obj = new(1);",
                     "fork begin obj.get(2); $display(\"two at %0t\", $time); end "
                     "begin #1 r = obj.try_get(1); $display(\"try %0d\", r); #2 obj.put(1); end "
                     "join"])
    out[f"{name}.sv"] = "\n".join(header(name, "a semaphore's try_get while a get waits", "15.3",
                                         choice=True) + lines) + "\n"
    out[f"{name}.expected"] = "try 0\ntwo at 3\n---\ntry 1\n"
    out[f"{name}.choice"] = "try 0\ntwo at 3\n"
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
    return 0


if __name__ == "__main__":
    sys.exit(main())
