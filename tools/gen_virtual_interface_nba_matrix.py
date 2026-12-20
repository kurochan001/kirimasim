#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Nonblocking updates through virtual interfaces (10.4.2, 25.9).

Cross a single target and a concatenation with all four timing controls
and changes to the handle, index, source, or all three. Check every cell
before delivery, the number of selector evaluations, and the final update.
"""

import itertools

from target_matrix import design, generate

PREFIX = "virtual_interface_nba_"
CONTROLS = {"now": "", "delay": "#2 ", "event": "@(ev) ", "repeat": "repeat (2) @(ev) "}


def cases():
    for concat, timing, change in itertools.product(
            (False, True), CONTROLS, ("handle", "index", "source", "all")):
        shape = "concat" if concat else "single"
        name = f"{PREFIX}{shape}_{timing}_{change}"
        lines = ["interface bus; bit [7:0] a[2]; endinterface", "module top;",
                 "  bus first(), second();", "  virtual bus ports[2] = '{first, second};",
                 "  int idx = 1, calls;", "  bit [7:0] data = 8'h5c, other;",
                 "  event ev;", "  function int pick(int v); calls++; return v; endfunction",
                 "  initial begin"]
        dest = "ports[pick(0)].a[pick(idx)]"
        lhs, rhs = ("{other, " + dest + "}", "{8'h34, data}") if concat else (dest, "data")
        lines.append(f"    {lhs} <= {CONTROLS[timing]}{rhs};")
        if change in ("handle", "all"):
            lines.append("    ports[0] = second;")
        if change in ("index", "all"):
            lines.append("    idx = 0;")
        if change in ("source", "all"):
            lines.append("    data = 8'hf3;")
        show = ('    $display("%h %h %h %h %h %0d", first.a[0], first.a[1], second.a[0], '
                'second.a[1], other, calls);')
        expected = ["00 00 00 00 00 2"]
        lines.append(show)
        if timing == "repeat":
            lines += ["    #1 -> ev;", "    #1;", show]
            expected.append(expected[0])
        if timing in ("event", "repeat"):
            lines.append("    #1 -> ev;")
        if timing == "delay":
            lines += ["    #1;", show, "    #1;"]
            expected.append(expected[0])
        lines += ["    #1;", show, "  end", "endmodule"]
        expected.append(f"00 5c 00 00 {'34' if concat else '00'} 2")
        yield from design(name, f"Virtual interface {shape} update with {timing} timing, "
                          f"change {change}", "10.4.2 11.4.12 25.9", lines, expected)


if __name__ == "__main__":
    generate(PREFIX, cases())
