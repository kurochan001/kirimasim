#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate %m, %t and %v of sscanf/fscanf (Table 21-7, SYSTEM_TASKS.md 6.3).

Axes: a literal and a runtime format; string and file input; the place of the
call (initial, always, final, static and automatic task, function, method, fork,
named block, generate, interface, package); real, realtime, shortreal, time and
int targets of %t; four- and two-state targets of %v; strings, bytes and packed
targets of %m. Table 21-7 gives the example of 10.345 ms. The expected values
below follow from the specification, independently of SIR.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
VERSION = 1
# The place of the call and the scope that %m gives there.
PLACES = {"initial": "top", "always": "top", "final": "top", "static_task": "top.run",
          "automatic": "top.run", "function": "top.run", "method": "top.worker_t::run",
          "fork": "top", "block": "top.outer.inner", "generate": "top.g",
          "interface": "top.u", "package": "tools_pkg::run"}
# tag, $timeformat arguments, format, input, targets, display format and arguments,
# result count, displayed values (PATH is the scope), the next unread byte of a file
CASES = [
    ("example", '-3, 2, " ms", 10', "%t", "10.345!", "r", "%0.1f", "r", 1, "10350000.0", 33),
    ("realtime", '-6, 0, "", 0', "%t,%d", "2.5,7!", "rt, a", "%0.1f %0d", "rt, a", 2, "3000.0 7",
     33),
    ("integral", '-9, 1, "", 0', "%t %t", "-2.55 1.24!", "a, t", "%0d %0d", "a, t", 2, "-3 1", 33),
    ("finer", '-10, 0, "", 0', "%t %t", "14 1e2!", "sr, r", "%0.2f %0.2f", "sr, r", 2, "1.40 10.00",
     33),
    ("coarser", '0, 0, " s", 0', "%t", "2!", "t", "%0d", "t", 1, "2000000000", 33),
    ("not_a_time", '-9, 0, "", 0', "%t", "ms!", "r", "%0.1f", "r", 0, "2.5", 109),
    ("path", None, "%m %d", "42!", "s, a", "%s %0d", "s, a", 2, "PATH 42", 33),
    ("path_only", None, "%m", "", "s", "%s", "s", 1, "PATH", -1),
    ("path_after_end", None, "%d%m%d", "42", "a, s, b", "%0d %s %0d", "a, s, b", 2, "42 PATH -9",
     -1),
    ("path_unassigned", None, "%*m%d", "5!", "a", "%0d", "a", 1, "5", 33),
    ("path_bits", None, "%m", "", "bits", "%s", "string'(bits)", 1, "LAST4", -1),
    ("names", None, "%v%v%v%v", "St1 Su0 HiZ PuX!", "v[3], v[2], v[1], v[0]", "%b", "v", 4, "10zx",
     33),
    ("digits", None, "%v %v", "65X 10 1!", "v[1:0], b", "%b %0d", "v, b", 1, "xx0x -9", 49),
    ("low_high", None, "%v %v", "StL PuH!", "v, d2", "%b %b", "v, d2", 2, "000x 0", 33),
    ("two_state", None, "%v%v", "HiZ We1!", "d2, b", "%b %0d", "d2, b", 2, "0 1", 33),
    ("unassigned", None, "%*v %v", "We0 La1!", "b", "%0d", "b", 1, "1", 33),
    ("not_a_strength", None, "%v", "Qq1", "v", "%b", "v", 0, "xxxx", 81),
    ("no_value", None, "%v", "St2", "v", "%b", "v", 0, "xxxx", 83),
]


def quote(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def test(form, place):
    name = f"scan_caller_{form}_{place}"
    path = PLACES[place]
    data = ["    int a, b;", "    time t;", "    real r;", "    shortreal sr;", "    realtime rt;",
            "    string s;", "    logic [3:0] v;", "    bit d2;", "    logic [31:0] bits;"]
    if place in ("static_task", "initial", "always", "final", "fork", "generate", "interface"):
        data = [line.replace("    ", "    static ", 1) for line in data]
        head = ["    static int n, fd, next_byte;", "    static string f;"]
    else:
        head = ["    int n, fd, next_byte;", "    string f;"]
    body, expected = [], []
    for mode in ("string", "file"):
        for tag, unit, fmt, text, targets, show, shown, n, values, next_byte in CASES:
            body += ['    a = -9; b = -9; t = 9; r = 2.5; sr = 2.5; rt = 2.5; s = "seed";',
                     "    v = 'x; d2 = 0; bits = 0;"]
            if unit is not None:
                body += [f"    $timeformat({unit});"]
            call = f"$sscanf({quote(text)}, "
            if mode == "file":
                body += ['    fd = $fopen("scan.txt", "w");',
                         *([f'    $fwrite(fd, "%s", {quote(text)});'] if text else []),
                         "    $fclose(fd);",
                         '    fd = $fopen("scan.txt", "r");']
                call = "$fscanf(fd, "
            if form == "runtime":
                body += [f"    f = {quote(fmt)};"]
            body += [f"    n = {call}{quote(fmt) if form == 'literal' else 'f'}, {targets});"]
            if mode == "file":
                body += ["    next_byte = $fgetc(fd);", "    $fclose(fd);"]
            body += [f'    $display("{mode} {tag} %0d {show}'
                     + (" %0d" if mode == "file" else "") + f'", n, {shown}'
                     + (", next_byte" if mode == "file" else "") + ");"]
            seen = values.replace("PATH", path).replace("LAST4", path[-4:])
            expected += [f"{mode} {tag} {n} {seen}" + (f" {next_byte}" if mode == "file" else "")]
    lines = ["/*", f":name: {name}",
             f":description: Conversions %m, %t and %v of a {form} format in {place}",
             ":tags: proc scan", ":type: simulation", ":lrm: 1800-2023 21.3.4.3",
             ":oracle: spec", ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
             f":generator: gen_scan_caller_matrix.py@{VERSION}", ":top_module: top",
             f":expected_stdout: @{name}.expected", "*/",
             "// Generated by tools/gen_scan_caller_matrix.py; edit the generator.",
             "`timescale 1ns/100ps"]
    if place == "package":
        lines += ["package tools_pkg;", "  function automatic void run();", *data, *head, *body,
                  "  endfunction", "endpackage", "module top;", "  initial tools_pkg::run();",
                  "endmodule"]
        return name, lines, expected
    lines += ["interface worker;" if place == "interface" else "module top;"]
    if place == "method":
        lines += ["  class worker_t;", "    function void run();", *data, *head, *body,
                  "    endfunction", "  endclass", "  worker_t w = new;", "  initial w.run();"]
    elif place in ("static_task", "automatic", "function"):
        opening = {"static_task": "task run();", "automatic": "task automatic run();",
                   "function": "function automatic void run();"}[place]
        lines += ["  " + opening, *data, *head, *body,
                  "  endfunction" if place == "function" else "  endtask", "  initial run();"]
    elif place == "block":
        lines += ["  initial begin : outer", "  begin : inner"]
        lines += [line.replace("    ", "    automatic ", 1) for line in data + head]
        lines += [*body, "  end", "  end"]
    else:
        opening = "  final begin" if place == "final" else "  initial begin"
        if place == "always":
            lines += ["  event go;", "  initial #1 ->go;"]
            opening = "  always @(go) begin"
        lines += ["  if (1) begin : g"] if place == "generate" else []
        lines += [opening, *data, *head]
        lines += ["    fork", "      begin", *body, "      end", "    join"] if place == "fork" else body
        lines += ["  end"]
        lines += ["  end"] if place == "generate" else []
    lines += (["endinterface", "module top;", "  worker u();", "endmodule"]
              if place == "interface" else ["endmodule"])
    return name, lines, expected


def files():
    result = {}
    for form in ("literal", "runtime"):
        for place in PLACES:
            name, lines, expected = test(form, place)
            result[name + ".sv"] = "\n".join(lines) + "\n"
            result[name + ".expected"] = "\n".join(expected) + "\n"
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    bad = False
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"{name}: run tools/gen_scan_caller_matrix.py", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
