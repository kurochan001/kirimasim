#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Event controls on a member reached through a virtual interface handle
(IEEE 1800-2023 9.4.2, 25.9; SCHEDULER_SPEC.md 9.5; UNSPECIFIED_BEHAVIOR
D10; TEST_SUITE.md).

  tools/gen_event_handle_member_matrix.py           # writes the files
  tools/gen_event_handle_member_matrix.py --check   # exit 1 if a file differs

The rules: a fixed signal, which a slot subscription watches, is a static
variable or net, or a part of one at a constant position. A member reached
through a handle is chosen when the expression is evaluated, so an event
control on it is an expression that a monitor record watches (SCHEDULER_SPEC
9.5), whatever holds the event control: the head of an always_ff or always
procedure, a wait in an initial procedure, an automatic task or a fork
branch, or an intra-assignment event control of a blocking or nonblocking
assignment (D10: it is a procedural statement and runs). Waiting on the
member writes nothing, so another process may write it, including when an
always_ff procedure waits on it or writes it (9.2.2.4 lets only the
always_ff procedure write what it writes). The handle is evaluated when the wait is armed, at
0 ns here; a null handle then is the positioned fatal error of SIR_SPEC
3.2.3: standard error gets `<file>:<line>: fatal: null virtual interface
[<scope> @ 0ns]` at the event control (SYSTEM_TASKS.md 10.1), and the run
ends with exit code 1 (CLI.md 5).

The matrix: the container (above) x the event (posedge, negedge, any
change, posedge with iff) x the spelling of the member (a scalar member, a
bit of a vector member at a constant index, a scalar member through a
modport handle) x the handle (set by its declaration, or null) x the
writer of the member (an initial procedure, or an always_ff procedure that
copies a variable into it with a nonblocking assignment). The writer
changes the member through the instance at 10, 25, 40, 55 and 70 ns, and
the count is printed 5 ns after each change. The expected outputs are
computed below from those rules; no other simulator's output is used. All
are simulation tests in tests/suite/sched/.
"""
import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "sched"
PREFIX = "event_handle_member_"
# The version of the rules below (TEST_SUITE.md, :generator:).
VERSION = 1
CONTAINERS = ("always_ff", "always", "initial", "task", "fork", "blocking", "nonblocking")
EVENTS = {"pos": "posedge {m}", "neg": "negedge {m}", "any": "{m}", "iff": "posedge {m} iff en"}
# The member as the waiter names it, and as the writer names it.
SPELLINGS = {"scalar": ("v.clk", "bus.clk"), "bit": ("v.vec[1]", "bus.vec[1]"),
             "modport": ("v.clk", "bus.clk")}
HANDLES = ("bound", "null")
WRITERS = ("by_initial", "by_ff")
# The writer's steps: (en, value of the member).
STEPS = ((1, 1), (1, 0), (0, 1), (0, 0), (1, 1))


def fires(event, old, new, en):
    if event == "pos":
        return old == 0 and new == 1
    if event == "neg":
        return old == 1 and new == 0
    if event == "any":
        return old != new
    return old == 0 and new == 1 and en == 1


def expected(container, event):
    """The count printed after each step: the number of events so far, or,
    for the one nonblocking assignment, 1 from the first event on."""
    counts, value, n = [], 0, 0
    for en, new in STEPS:
        if fires(event, value, new, en):
            n += 1
        value = new
        counts.append(min(n, 1) if container == "nonblocking" else n)
    return counts


def waiter(container, control):
    """The one line that holds the event control, and any lines before it."""
    if container == "always_ff":
        return [], f"  always_ff @({control}) n <= n + 1;"
    if container == "always":
        return [], f"  always @({control}) n = n + 1;"
    if container == "initial":
        return [], f"  initial forever @({control}) n = n + 1;"
    if container == "task":
        return ["  task automatic count();"], f"    forever @({control}) n = n + 1;"
    if container == "fork":
        return ["  initial fork"], f"    forever @({control}) n = n + 1;"
    if container == "blocking":
        return [], f"  initial forever n = @({control}) n + 1;"
    return [], f"  initial n <= @({control}) 1;"


def after(container):
    if container == "task":
        return ["  endtask", "  initial count();"]
    if container == "fork":
        return ["  join_none"]
    return []


def scope(container):
    """The scope that the message names (SYSTEM_TASKS.md 10.1)."""
    return "top.count" if container == "task" else "top"


def design(name, container, event, spelling, handle, writer):
    member, written = SPELLINGS[spelling]
    control = EVENTS[event].format(m=member)
    kind = "virtual clk_if.tb" if spelling == "modport" else "virtual clk_if"
    init = " = bus" if handle == "bound" else ""
    before, line = waiter(container, control)
    head = ["/*", f":name: {name}",
            ":description: An event control on a member reached through a virtual interface "
            "handle is an expression evaluated when the wait is armed, in every container; "
            "waiting on it writes nothing, so another process may write the member" +
            (", and a null handle is the fatal error at the event control." if handle == "null"
             else "."),
            ":tags: sched edge interface virtual-interface", ":type: simulation",
            ":lrm: 1800-2023 9.4.2 25.9" + (" 9.4.2.3" if event == "iff" else ""),
            ":oracle: spec", ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
            f":generator: gen_event_handle_member_matrix.py@{VERSION}", ":issue: 208",
            ":top_module: top", f":expected_stdout: @{name}.expected"]
    if handle == "null":
        head += [":expected_exit: 1", f":expected_stderr: @{name}.stderr"]
    head += [":timeout: 15", "*/",
             "// Generated by tools/gen_event_handle_member_matrix.py; change the generator, "
             "not this file.",
             "`timescale 1ns/1ns"]
    body = ["interface clk_if;", "  logic clk = 1'b0;", "  logic [3:0] vec = 4'b0000;",
            "  modport tb(input clk, input vec);", "endinterface", "module top;",
            "  clk_if bus();", f"  {kind} v{init};", "  logic en = 1'b1;", "  int n = 0;"]
    body += before + [line] + after(container)
    if writer == "by_ff":
        body += ["  logic d = 1'b0;", f"  always_ff @(d) {written} <= d;"]
        target = "d"
    else:
        target = written
    body += ["  initial begin"]
    for en, value in STEPS:
        body.append(f"    #10 en = 1'b{en}; {target} = 1'b{value};")
        body.append('    #5 $display("n=%0d", n);')
    body += ["  end", "endmodule"]
    text = "\n".join(head + body) + "\n"
    out = {f"{name}.sv": text}
    if handle == "bound":
        out[f"{name}.expected"] = "".join(f"n={c}\n" for c in expected(container, event))
    else:
        out[f"{name}.expected"] = ""
        number = 1 + text.splitlines().index(line)
        out[f"{name}.stderr"] = (f"{name}.sv:{number}: fatal: null virtual interface "
                                 f"[{scope(container)} @ 0ns]\n")
    return out


def files():
    out = {}
    for container in CONTAINERS:
        for event in EVENTS:
            for spelling in SPELLINGS:
                for handle in HANDLES:
                    for writer in WRITERS:
                        name = f"{PREFIX}{container}_{event}_{spelling}_{handle}_{writer}"
                        out.update(design(name, container, event, spelling, handle, writer))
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
    print(f"event handle member matrix: {designs} designs")
    return 0


if __name__ == "__main__":
    sys.exit(main())
