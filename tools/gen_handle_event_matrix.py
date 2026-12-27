#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of events of a handle (#274, #423; TEST_SUITE.md,
"Mechanism matrix").

  tools/gen_handle_event_matrix.py           # writes the files
  tools/gen_handle_event_matrix.py --check   # exit 1 if a file differs

The rule (1800-2023 9.4.2): an event expression is a singular value, and a
handle is one. Its event is a write that makes it name another object, or
none; a write of the handle that it holds is no event, and a change inside
the object is none either.

The axes: the kind of the handle (class, interface class, virtual
interface, process, mailbox) x where it is (a variable of the module, of a
package or of an interface, a static property, an element of an array by a
constant or a variable index, a member of a structure; and, chosen while the design runs, a property of an
object, an element of a queue, a local variable of an automatic task and a
reference argument). Each test asks every way to observe it that the place
allows: an event control of a statement, of an always procedure, in a list,
with iff, repeated and inside an assignment, a wait; and for the fixed
places also the event of a nonblocking assignment and of a covergroup,
always_ff, its iff, a continuous assignment, a force and $monitor. All are
simulation tests in tests/suite/sched/.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "sched"
PREFIX = "handle_event_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# The type, and two values of it that name different objects.
KINDS = {
    "class": ("item", "new", "new"),
    "interface_class": ("face", "item::make()", "item::make()"),
    "virtual_interface": ("virtual link", "l0", "l1"),
    "process": ("process", "process::self()", None),
    "mailbox": ("mailbox #(int)", "new", "new"),
}
WHAT = {"class": "a class handle", "interface_class": "a handle of an interface class",
        "virtual_interface": "a virtual interface", "process": "a process handle",
        "mailbox": "a mailbox handle"}
# Where the handle is: how it is declared in the package, in the interface
# `bus` and in the module, and how it is named.
FIXED = {
    "module": ("", "", "handle h;", "h"),
    "package": ("handle h;", "", "", "work::h"),
    "interface": ("", "handle h;", "", "bus.h"),
    "static_property": ("class store; static handle h; endclass", "", "", "store::h"),
    "array_element": ("", "", "handle a[2];", "a[1]"),
    "structure_member": ("", "", "struct { int n; handle h; } s;", "s.h"),
    "chosen_element": ("", "", "handle a[2]; int pick = 1;", "a[pick]"),
}
CHOSEN = {
    "property": ("class store; handle h; endclass", "", "store o = new;", "o.h"),
    "queue_element": ("", "", "handle q[$] = '{null};", "q[0]"),
    "local": ("", "", "", "h"),
    "reference": ("", "", "handle given;", "h"),
}
PLACES = {"module": "a variable of the module", "package": "a variable of a package",
          "interface": "a variable of an interface", "static_property": "a static property",
          "array_element": "an element of an array", "structure_member": "a member of a structure",
          "chosen_element": "an element that an index chooses",
          "property": "a property of an object", "queue_element": "an element of a queue",
          "local": "a local variable of a task", "reference": "a reference argument"}

# The writes: at 1 the first object, at 2 the same again, at 3 the second, at
# 4 none, at 5 none again. The events are at 1, 3 and 4.
EXPECTED = {"statement": "1 3 4", "always": "1 3 4", "list": "1 3 4 6", "iff": "3 4",
            "repeat": "3", "inside": "1", "wait": "1", "nonblocking": "1", "covergroup": "60",
            "always_ff": "1 3 4", "always_ff_iff": "0 2 6", "continuous": "101111 -> 100011",
            "force": "", "monitor": ""}


def program(kind, place):
    """The source and the expected lines."""
    handle, first, second = KINDS[kind]
    fixed = place in FIXED
    package, interface, module, name = (FIXED if fixed else CHOSEN)[place]
    lines = ["`timescale 1ns/1ns", "interface link; logic x; endinterface", "package work;"]
    if kind in ("class", "interface_class"):
        lines += ["  interface class face; endclass",
                  "  class item implements face;",
                  "    int content;",
                  "    static function item make(); make = new; endfunction",
                  "  endclass"]
    lines.append(f"  typedef {handle} handle;")
    if package:
        lines.append(f"  {package}")
    lines += ["endpackage", "import work::*;"]
    if interface:
        lines.append(f"interface port; {interface} endinterface")
    lines.append("module top;")
    lines.append("  link l0(), l1();")
    if interface:
        lines.append("  port bus();")
    if module:
        lines.append(f"  {module}")
    lines += ["  handle one, two;", "  bit on, tick;", "  int step;"]

    # Each observer keeps the times of its events. The first group waits in
    # procedural code, where the handle can be anywhere.
    waits = [("statement", f"forever begin @({name}); saw.statement = add(saw.statement); end"),
             ("list", f"forever begin @({name} or tick); saw.list = add(saw.list); end"),
             ("iff", f"forever begin @({name} iff on); saw.iff_ = add(saw.iff_); end"),
             ("repeat", f"begin repeat (2) @({name}); saw.repeat_ = add(saw.repeat_); end"),
             ("inside", f"begin y = @({name}) 1; saw.inside_ = add(saw.inside_); end"),
             ("wait", f"begin wait ({name} != null); saw.wait_ = add(saw.wait_); end")]
    keys = {"statement": "statement", "list": "list", "iff": "iff_", "repeat": "repeat_",
            "inside": "inside_", "wait": "wait_", "always": "always_", "nonblocking": "nba",
            "always_ff": "ff", "always_ff_iff": "ffiff"}
    order = ["statement", "list", "iff", "repeat", "inside", "wait"]
    if place not in ("local", "reference"):
        order.append("always")
    if fixed:
        order += ["nonblocking", "always_ff", "always_ff_iff"]
    lines.append("  struct { string " + ", ".join(keys[k] for k in order) + "; } saw;")
    lines += ["  int y;",
              "  function automatic string add(string s);",
              '    return {s, $sformatf(" %0t", $time)};', "  endfunction"]

    writes = [f"      #1 step = 1; {name} = one;", f"      #1 step = 2; on = 1; {name} = one;",
              f"      #1 step = 3; {name} = two;", f"      #1 step = 4; {name} = null;",
              f"      #1 step = 5; {name} = null;", "      #1 tick = 1;", "      #1;"]
    if kind in ("class",):
        writes[1] = f"      #1 step = 2; on = 1; {name} = one; one.content = 1;"
    forks = ["    fork"] + [f"      {text}" for _, text in waits] + ["    join_none"]
    if place in ("local", "reference"):
        argument = "ref handle h" if place == "reference" else ""
        lines.append(f"  task automatic run({argument});")
        if place == "local":
            lines.append("    handle h;")
        if place == "reference":
            # A reference argument may not be used in a fork that outlives
            # the call (9.3.2), so the branches end with it.
            forks = (["    fork"] + [f"      {text}" for _, text in waits]
                     + ["      begin", *["  " + w for w in writes], "        disable watching;",
                        "      end", "    join"])
            lines.append("    begin : watching")
            lines += ["  " + f for f in forks]
            lines.append("    end")
        else:
            lines += forks + writes
        lines.append("  endtask")

    lines.append("  initial begin")
    if kind == "virtual_interface":
        lines.append("    one = l0; two = l1;")
    elif kind == "process":
        lines.append("    fork one = process::self(); two = process::self(); join")
    else:
        lines.append(f"    one = {first}; two = {second};")
    if place == "local":
        lines.append("    run();")
    elif place == "reference":
        lines.append("    run(given);")
    else:
        lines += forks + writes
    lines.append("  end")

    expected = [f"{k}: {EXPECTED[k]}" for k in order if k != "always_ff_iff"]
    if "always" in order:
        lines.append(f"  always @({name}) saw.always_ = add(saw.always_);")
    if fixed:
        lines += [f"  int late;",
                  f"  initial begin late <= @({name}) 1; @(late) saw.nba = add(saw.nba); end",
                  f"  always_ff @({name}) saw.ff <= add(saw.ff);",
                  f"  always_ff @(posedge tick iff {name} == null) saw.ffiff <= add(saw.ffiff);",
                  f"  covergroup sampled @({name});",
                  "    coverpoint step { bins at[] = {[1:5]}; }", "  endgroup",
                  "  sampled group = new;",
                  f"  wire empty = {name} == null;", "  bit forced;",
                  f"  initial force forced = {name} == null;",
                  '  string continuous, forces;',
                  "  initial repeat (6) begin",
                  "    #0 #0 continuous = {continuous, $sformatf(\"%b\", empty)};",
                  "    forces = {forces, $sformatf(\"%b\", forced)};", "    #1;", "  end",
                  f'  initial $monitor("monitor: %0d", {name} == null);']
        expected.append("always_ff_iff: 6")
        expected += ["covergroup: 60", "continuous: 100011", "force: 100011"]
    lines.append("  final begin")
    for k in order:
        lines.append(f'    $display("{k}:%s", saw.{keys[k]});')
    if fixed:
        lines += ['    $display("covergroup: %0.0f", group.get_inst_coverage());',
                  '    $display("continuous: %s", continuous);',
                  '    $display("force: %s", forces);']
        expected = ["monitor: 1", "monitor: 0", "monitor: 1"] + expected
    lines += ["  end", "endmodule"]
    return lines, expected


def header(name, description):
    return ["/*", f":name: {name}", f":description: {description}",
            ":tags: sched class wait event", ":type: simulation",
            ":lrm: 1800-2023 9.4.2 9.4.3 9.4.5 10.3.2 10.6.2 19.3 21.2.3 25.9", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no", ":issue: 274 423",
            f":generator: gen_handle_event_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_handle_event_matrix.py; change the generator, not this "
            "file."]


def files():
    out = {}
    for kind in KINDS:
        for place, where in PLACES.items():
            if (kind, place) == ("virtual_interface", "interface"):
                continue  # 25.9: an interface has no virtual interface as an item.
            name = f"{PREFIX}{kind}_{place}"
            lines, expected = program(kind, place)
            text = header(name, f"The events of {WHAT[kind]} that is {where}") + lines
            out[f"{name}.sv"] = "\n".join(text) + "\n"
            out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", type=Path, default=OUT, help=argparse.SUPPRESS)
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in args.out.glob(PREFIX + "*")} if args.out.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = args.out / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(args.out / name)
        if not args.check:
            (args.out / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.name}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
