#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate compiler directives whose arguments are on a later line (22.2, #79).

22.2 says that a compiler directive and its arguments are written on one
line (a macro text may continue on later lines after a backslash, 22.5.1).
slang ee345d42 read the arguments from the following lines; the pinned
slang patch for #79 reports a directive whose argument is on a later line.

Axes: the directive and where its line breaks (`define before the name, and
after a line comment; `undef, `ifdef with a name and with an expression,
`ifndef and `elsif before the argument; `timescale before the unit and
before the slash; `default_nettype, `begin_keywords, `unconnected_drive,
`default_decay_time and `default_trireg_strength before the argument); the
place (the compilation unit, a module body, a function body, a class body,
a package; the directives of 22.7 to 22.11 and Annex E stand only outside
design elements, so they are placed in the compilation unit). Legal
neighbours, the same with or without the patch: each directive on one line
(except the two of Annex E, which the simulator reports as not applied),
and a `define whose text continues on the next line after a backslash.
Each legal test prints the string its directives select.
The expected values below follow from 22.2 and 22.5 to 22.11,
independently of SIR.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "syntax"
PREFIX = "directive_split_line_"
VERSION = 1
PROBE = '<probe>'
# Directives that can stand anywhere. tag, description, directive name, legal lines,
# illegal lines (a "^" marks the argument the error stands at); <probe> declares
# MSG with the tag as its value.
ANYWHERE = [
    ("define", "`define with its name on the next line", "`define",
     ['`define SPLIT_MACRO "define"', "localparam string MSG = `SPLIT_MACRO;"],
     ["`define", '^SPLIT_MACRO "define"', "localparam string MSG = `SPLIT_MACRO;"]),
    ("define_after_comment", "`define with its name after a line comment", "`define",
     None,
     ["`define // the name follows", '^SPLIT_MACRO "define_after_comment"',
      "localparam string MSG = `SPLIT_MACRO;"]),
    ("undef", "`undef with its name on the next line", "`undef",
     ["`define GONE", "`undef GONE", "`ifdef GONE", 'localparam string MSG = "kept";', "`else",
      PROBE, "`endif"],
     ["`define GONE", "`undef", "^GONE", "`ifdef GONE", 'localparam string MSG = "kept";',
      "`else", PROBE, "`endif"]),
    ("ifdef", "`ifdef with its name on the next line", "`ifdef",
     ["`define FLAG", "`ifdef FLAG", PROBE, "`else", 'localparam string MSG = "other";',
      "`endif"],
     ["`define FLAG", "`ifdef", "^FLAG", PROBE, "`else", 'localparam string MSG = "other";',
      "`endif"]),
    ("ifdef_expression", "`ifdef with its expression on the next line", "`ifdef",
     ["`define FLAG", "`ifdef (FLAG && !NOT_DEFINED_FLAG)", PROBE, "`else",
      'localparam string MSG = "other";', "`endif"],
     ["`define FLAG", "`ifdef", "^(FLAG && !NOT_DEFINED_FLAG)", PROBE, "`else",
      'localparam string MSG = "other";', "`endif"]),
    ("ifndef", "`ifndef with its name on the next line", "`ifndef",
     ["`ifndef NOT_DEFINED_FLAG", PROBE, "`else", 'localparam string MSG = "other";', "`endif"],
     ["`ifndef", "^NOT_DEFINED_FLAG", PROBE, "`else", 'localparam string MSG = "other";',
      "`endif"]),
    ("elsif", "`elsif with its name on the next line", "`elsif",
     ["`define FLAG", "`ifdef NOT_DEFINED_FLAG", 'localparam string MSG = "first";',
      "`elsif FLAG", PROBE, "`endif"],
     ["`define FLAG", "`ifdef NOT_DEFINED_FLAG", 'localparam string MSG = "first";', "`elsif",
      "^FLAG", PROBE, "`endif"]),
]
# Directives outside design elements. tag, description, directive name, legal lines before
# the module, illegal lines before it, lines after the module.
UNIT_ONLY = [
    ("timescale_unit", "`timescale with its unit on the next line", "`timescale",
     ["`timescale 1ns / 1ps"], ["`timescale", "^1ns / 1ps"], []),
    ("timescale_slash", "`timescale with its slash on the next line", "`timescale",
     None, ["`timescale 1ns", "^/ 1ps"], []),
    ("default_nettype", "`default_nettype with its net type on the next line",
     "`default_nettype", ["`default_nettype wire"], ["`default_nettype", "^wire"], []),
    ("begin_keywords", "`begin_keywords with its version on the next line", "`begin_keywords",
     ['`begin_keywords "1800-2023"'], ["`begin_keywords", '^"1800-2023"'], ["`end_keywords"]),
    ("unconnected_drive", "`unconnected_drive with its strength on the next line",
     "`unconnected_drive", ["`unconnected_drive pull1"], ["`unconnected_drive", "^pull1"],
     ["`nounconnected_drive"]),
    ("default_decay_time", "`default_decay_time with its time on the next line",
     "`default_decay_time", None, ["`default_decay_time", "^100"], []),
    ("default_trireg_strength", "`default_trireg_strength with its strength on the next line",
     "`default_trireg_strength", None, ["`default_trireg_strength", "^50"], []),
]
# tag, description, lines with <here> where the directives stand; MSG is visible after them
PLACES = [
    ("unit", "the compilation unit",
     ["<here>", "module top;", "  initial $display(MSG);", "endmodule"]),
    ("module", "a module body", ["module top;", "<here>", "  initial $display(MSG);", "endmodule"]),
    ("function", "a function body",
     ["module top;", "  function automatic void f();", "<here>", "    $display(MSG);",
      "  endfunction", "  initial f();", "endmodule"]),
    ("class", "a class body",
     ["class c;", "<here>", "  function void show(); $display(MSG); endfunction", "endclass",
      "module top;", "  c obj;", "  initial begin", "    obj = new;", "    obj.show();", "  end",
      "endmodule"]),
    ("package", "a package",
     ["package p;", "<here>", "endpackage", "module top;", "  initial $display(p::MSG);",
      "endmodule"]),
]
CONTINUATION = ['`define SPLIT_MACRO \\', '  "define_continued"',
                "localparam string MSG = `SPLIT_MACRO;"]


def header(name, description, error, directive):
    lines = ["/*", f":name: {name}", f":description: {description} (#79)",
             ":tags: preprocessor directives", f":type: {'parsing' if error else 'simulation'}",
             ":lrm: 1800-2023 22.2 22.5.1", ":oracle: spec", ":spec_check: ai",
             ":fourstate: no", ":nondeterministic: no", ":issue: 79",
             f":generator: gen_directive_split_line_matrix.py@{VERSION}", ":top_module: top"]
    if error:
        lines += [f":should_fail_because: an argument of {directive} is on a later line than "
                  "the directive", ":expected_error: {where}"]
    else:
        lines += [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
    return lines + ["*/", "// Generated by tools/gen_directive_split_line_matrix.py; edit the "
                    "generator."]


def finish(name, lines, error, directive, output):
    text = "\n".join(lines) + "\n"
    if not error:
        return {name + ".sv": text, name + ".expected": output + "\n", name + ".stderr": ""}
    rows = text.splitlines()
    line = next(i for i, row in enumerate(rows) if "^" in row and not row.startswith(":"))
    column = rows[line].index("^") + 1
    text = text.replace("^", "", 1).replace(
        "{where}", f"{line + 1}:{column}: error: {directive} directive must be on a single line")
    return {name + ".sv": text}


def anywhere(tag, description, directive, body, place, error):
    ptag, pdesc, rows = place
    name = f"{PREFIX}{tag}_{ptag}" if error else f"{PREFIX}legal_{tag}_{ptag}"
    indent = "" if ptag == "unit" else "    " if ptag == "function" else "  "
    lines = header(name, f"{description if error else tag + ' on one line'}, in {pdesc}", error,
                   directive)
    for row in rows:
        if row == "<here>":
            for item in body:
                item = item.replace(PROBE, f'localparam string MSG = "{tag}";')
                # Directives start their line; the other lines are indented like the place.
                lines += [item if item.startswith(("`", "^")) else indent + item]
        else:
            lines += [row]
    return finish(name, lines, error, directive, tag)


def unit_only(tag, description, directive, before, after, error):
    name = f"{PREFIX}{tag}_unit" if error else f"{PREFIX}legal_{tag}_unit"
    lines = header(name, f"{description if error else tag + ' on one line'}, in the "
                   "compilation unit", error, directive)
    lines += before + ["module top;", f'  initial $display("{tag}");', "endmodule"] + after
    return finish(name, lines, error, directive, tag)


def files():
    out = {}
    for tag, description, directive, legal, illegal in ANYWHERE:
        for place in PLACES:
            out.update(anywhere(tag, description, directive, illegal, place, True))
            if legal and place[0] in ("unit", "module"):
                out.update(anywhere(tag, description, directive, legal, place, False))
    for place in PLACES[:3]:
        out.update(anywhere("define_continued", "", "`define", CONTINUATION, place, False))
    for tag, description, directive, legal, illegal, after in UNIT_ONLY:
        out.update(unit_only(tag, description, directive, illegal, after, True))
        if legal:
            out.update(unit_only(tag, description, directive, legal, after, False))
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
                print(f"{name}: run tools/gen_directive_split_line_matrix.py", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
