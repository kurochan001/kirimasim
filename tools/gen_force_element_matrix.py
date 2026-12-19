#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate force and assign of unpacked elements and members (10.6.1, 10.6.2, #286).

10.6.1 and 10.6.2 let assign, deassign, force and release name a singular
variable and bar bit-selects and part-selects of variables. An element of a fixed-size unpacked array and a
member of an unpacked structure are variables of their own (6.5) and singular
when their type is (6.4), so they are legal targets.

Axes of the legal tests: how the target is reached (an element of an array of
one or two dimensions and of either direction, a constant expression as the
index, a member, a nested member, a member of an element, an element of a
member, and the same through an instance, a generate block, a package, an
interface and a static class property); its type (four-state, two-state, int,
an enumeration, a packed structure, wider than 64 bits); where the statements
are; a concatenation; a continuous assignment to the element; a mixture of
assignments that does not reach the element. assign and deassign take the same
ways to reach a target, with a force over the assign.

Every target takes the same steps. It is written, forced to a value that reads
src, read after src changes, written while it is forced, released, read at once
and written again. A neighbour in the same variable is written in between and
keeps following its own writes. The expected values follow from 10.6.2: the
force holds its right side, which is evaluated again when src changes; a
released variable keeps its value until the next procedural assignment, or goes
back to its continuous assignment.

Illegal neighbours, rejected with or without the fix: a bit-select and a
part-select of a variable, of an element and of a member, a member of a packed
structure, an element of a dynamic array, of a queue and of an associative
array, and a class property (6.21).
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "force_element_"
VERSION = 1
MESSAGE = ("lvalue of force/release must be a net, a variable, a constant select of a net, or a "
           "concatenation of these")
ASSIGN_MESSAGE = ("lvalue of procedural assign/deassign must be a variable or concatenation of "
                  "variables -- bit-selects, part-selects, and references to nets are disallowed")
MARK = "<^>"

# Types: tag -> (typedef of t, width, four-state).
TYPES = {
    "logic": ("typedef logic [7:0] t;", 8, True),
    "bit": ("typedef bit [7:0] t;", 8, False),
    "int": ("typedef int t;", 32, False),
    "enum": ("typedef enum logic [7:0] {A = 8'h11, B = 8'h22} t;", 8, True),
    "packed_struct": ("typedef struct packed { logic [2:0] hi; bit [4:0] lo; } t;", 8, None),
    "wide": ("typedef logic [99:0] t;", 100, True),
}

# Shapes: tag -> (description, lines before top, declarations, target, neighbour).
SHAPES = {
    "element": ("an element of an unpacked array", [], ["t mem [4];"], "mem[1]", "mem[2]"),
    "element_down": ("an element of an array with a descending range", [], ["t mem [5:2];"],
                     "mem[4]", "mem[3]"),
    "element_constant": ("an element at a constant expression", [],
                         ["localparam int P = 1;", "t mem [4];"], "mem[P + 2]", "mem[P]"),
    "element_two": ("an element of an array of two dimensions", [], ["t mem [2][3];"],
                    "mem[1][2]", "mem[0][2]"),
    "member": ("a member of an unpacked structure", [], ["struct { t x; t y; } s;"], "s.x", "s.y"),
    "member_nested": ("a member of a nested structure", [],
                      ["struct { t y; struct { t x; t z; } in; } s;"], "s.in.x", "s.in.z"),
    "member_of_element": ("a member of an element", [],
                          ["typedef struct { t x; t y; } s_t;", "s_t arr [2];"], "arr[1].x",
                          "arr[0].x"),
    "element_of_member": ("an element of a member", [], ["struct { t y; t a [3]; } s;"], "s.a[1]",
                          "s.a[2]"),
    "instance": ("an element in an instance", ["module child;", "  t mem [2];", "endmodule"],
                 ["child c ();"], "c.mem[1]", "c.mem[0]"),
    "generate": ("a member in a generate block", [],
                 ["if (1) begin : g", "  struct { t x; t y; } s;", "end"], "g.s.x", "g.s.y"),
    "package": ("an element in a package", ["package p;", "  {typedef}", "  t mem [2];", "endpackage",
                                            "import p::t;"], [],
                "p::mem[1]", "p::mem[0]"),
    "interface": ("a member in an interface",
                  ["interface bus_if;", "  struct { t x; t y; } s;", "endinterface"],
                  ["bus_if bus ();"], "bus.s.x", "bus.s.y"),
    "static_property": ("an element of a static class property",
                        ["class k;", "  static t mem [2];", "endclass"], [], "k::mem[1]",
                        "k::mem[0]"),
}

# Places: tag -> (description, lines before top, lines of top, with {body} for the steps).
PLACES = {
    "task": ("a static task", ["task run;", "{body}", "endtask", "initial run();"]),
    "automatic_task": ("an automatic task",
                       ["task automatic run;", "{body}", "endtask", "initial run();"]),
    "always": ("an always procedure",
               ["logic go = 1'b0;", "initial #1 go = 1'b1;", "always @(posedge go) begin",
                "{body}", "end"]),
    "fork": ("a branch of a fork",
             ["initial begin", "  fork", "    begin", "{body}", "    end", "  join", "end"]),
    "generate": ("a generate block", ["if (1) begin : g", "  initial begin", "{body}", "  end",
                                      "end"]),
    "final_call": ("two initial procedures, one that forces and one that releases", None),
}


def header(name, description, error, fourstate="no"):
    lines = ["/*", f":name: {name}", f":description: {description}", ":tags: proc force",
             f":type: {'elaboration' if error else 'simulation'}",
             ":lrm: 1800-2023 10.6.1 10.6.2 6.4 6.5", ":oracle: spec", ":spec_check: ai",
             f":fourstate: {fourstate}", ":nondeterministic: no", ":issue: 286",
             f":generator: gen_force_element_matrix.py@{VERSION}", ":top_module: top"]
    if error:
        lines += [f":should_fail_because: {description}", ":expected_error: {where}"]
    else:
        lines += [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
    return lines + ["*/",
                    "// Generated by tools/gen_force_element_matrix.py; edit the generator."]


def legal(name, description, rows, output, fourstate="no"):
    name = PREFIX + name
    return {name + ".sv": "\n".join(header(name, description, False, fourstate) + rows) + "\n",
            name + ".expected": "\n".join(output) + "\n", name + ".stderr": ""}


def illegal(name, description, rows, message=MESSAGE):
    name = PREFIX + "illegal_" + name
    rows = header(name, description, True) + rows
    line = next(i for i, row in enumerate(rows) if MARK in row)
    column = rows[line].index(MARK) + 1
    rows[line] = rows[line].replace(MARK, "", 1)
    text = "\n".join(rows) + "\n"
    return {name + ".sv": text.replace("{where}", f"{line + 1}:{column}: error: {message}")}


def steps(target, neighbour, width, pad="    "):
    """The steps of one target, and the lines they show."""
    mask = (1 << width) - 1
    digits = (width + 3) // 4
    sv, out = [], []
    value = {"target": 0x15, "other": 0x21}

    def show(tag, delay):
        wait = "#1 " if delay else ""
        sv.append(f'{pad}{wait}$display("{tag} %h %h", {target}, {neighbour});')
        out.append(f"{tag} {value['target']:0{digits}x} {value['other']:0{digits}x}")

    def held(src):
        return ~src & mask

    sv += [f"{pad}src = 8'h0f;", f"{pad}{target} = t'(8'h15);", f"{pad}{neighbour} = t'(8'h21);"]
    show("start", True)
    sv.append(f"{pad}force {target} = t'(~{width}'(src));")
    value["target"] = held(0x0F)
    show("forced", True)
    sv += [f"{pad}src = 8'h3c;", f"{pad}{neighbour} = t'(8'h43);"]
    value.update(target=held(0x3C), other=0x43)
    show("follows", True)
    sv += [f"{pad}{target} = t'(8'h55);", f"{pad}{neighbour} <= t'(8'h65);"]
    value["other"] = 0x65
    show("written", True)
    sv.append(f"{pad}release {target};")
    show("released", False)
    sv.append(f"{pad}src = 8'h01;")
    show("kept", True)
    sv.append(f"{pad}{target} = t'(8'h77);")
    value["target"] = 0x77
    show("after", False)
    return sv, out


def assign_steps(target, neighbour, pad="    "):
    """assign and deassign of one 8-bit target, with a force over it (10.6.1, 10.6.2)."""
    sv, out = [], []

    def show(tag, values, delay=True):
        sv.append(f'{pad}{"#1 " if delay else ""}$display("{tag} %h %h", {target}, {neighbour});')
        out.append(f"{tag} {values}")

    sv += [f"{pad}src = 8'h0f;", f"{pad}{target} = 8'h15;", f"{pad}{neighbour} = 8'h21;"]
    show("start", "15 21")
    sv.append(f"{pad}assign {target} = ~src;")
    show("assigned", "f0 21")
    sv += [f"{pad}src = 8'h3c;", f"{pad}{neighbour} = 8'h43;"]
    show("follows", "c3 43")
    sv += [f"{pad}{target} = 8'h55;", f"{pad}{neighbour} <= 8'h65;"]
    show("written", "c3 65")
    sv.append(f"{pad}force {target} = 8'h5a;")
    show("forced", "5a 65")
    sv.append(f"{pad}release {target};")
    show("released", "c3 65")
    sv += [f"{pad}deassign {target};", f"{pad}src = 8'h01;"]
    show("kept", "c3 65")
    sv.append(f"{pad}{target} = 8'h77;")
    show("after", "77 65", delay=False)
    return sv, out


def legal_files():
    out = {}
    # assign and deassign, for a four-state and a two-state type.
    for tag, (text, before, declare, target, neighbour) in SHAPES.items():
        for kind in ("logic", "bit"):
            typedef = TYPES[kind][0]
            body, lines = assign_steps(target, neighbour)
            inside = any("{typedef}" in row for row in before)
            rows = [] if inside else [typedef]
            rows += [row.replace("{typedef}", typedef) for row in before]
            rows += ["module top;", "  logic [7:0] src;"]
            rows += ["  " + row for row in declare] + ["  initial begin"] + body
            rows += ["  end", "endmodule"]
            out.update(legal(f"assign_{tag}_{kind}", f"assign and deassign of {text}, {kind}",
                             rows, lines))
    # assign of a concatenation that holds an element and a member.
    out.update(legal(
        "assign_concat", "assign and deassign of a concatenation of an element, a member and a "
        "variable",
        ["module top;", "  logic [7:0] mem [2], v;", "  struct { logic [3:0] x; logic [3:0] y; } s;",
         "  initial begin", "    mem[0] = 8'h01; mem[1] = 8'h02; v = 8'h03; s.x = 4'h4; s.y = 4'h5;",
         "    assign {mem[1], s.x, v} = 20'habcde;",
         "    mem[0] = 8'h11; mem[1] = 8'h12; v = 8'h13; s.x = 4'h6; s.y = 4'h7;",
         '    #1 $display("%h %h %h %h %h", mem[0], mem[1], v, s.x, s.y);',
         "    deassign {mem[1], s.x, v};",
         '    #1 $display("%h %h %h %h %h", mem[0], mem[1], v, s.x, s.y);',
         "    mem[1] = 8'h22; v = 8'h23; s.x = 4'h8;",
         '    #1 $display("%h %h %h %h %h", mem[0], mem[1], v, s.x, s.y);', "  end", "endmodule"],
        ["11 ab de c 7", "11 ab de c 7", "11 22 23 8 7"]))
    # How the target is reached, for a four-state and a two-state type.
    for tag, (text, before, declare, target, neighbour) in SHAPES.items():
        for kind in ("logic", "bit"):
            typedef, width, _ = TYPES[kind]
            body, lines = steps(target, neighbour, width)
            # A package cannot refer to the compilation unit (26.3): it has the type itself.
            inside = any("{typedef}" in row for row in before)
            rows = [] if inside else [typedef]
            rows += [row.replace("{typedef}", typedef) for row in before]
            rows += ["module top;", "  logic [7:0] src;"]
            rows += ["  " + row for row in declare] + ["  initial begin"] + body
            rows += ["  end", "endmodule"]
            out.update(legal(f"{tag}_{kind}", f"force and release of {text}, {kind}", rows, lines))
    # The other types, for an element and a member.
    for kind in ("int", "enum", "packed_struct", "wide"):
        typedef, width, _ = TYPES[kind]
        for tag in ("element", "member"):
            text, before, declare, target, neighbour = SHAPES[tag]
            body, lines = steps(target, neighbour, width)
            rows = [typedef] + before + ["module top;", "  logic [7:0] src;"]
            rows += ["  " + row for row in declare] + ["  initial begin"] + body
            rows += ["  end", "endmodule"]
            out.update(legal(f"{tag}_{kind}", f"force and release of {text}, {kind}", rows, lines))
    # Where the statements are.
    typedef, width, _ = TYPES["logic"]
    for tag, (text, place) in PLACES.items():
        _, _, declare, target, neighbour = SHAPES["member_of_element"]
        body, lines = steps(target, neighbour, width, "      ")
        rows = [typedef, "module top;", "  logic [7:0] src;"] + ["  " + row for row in declare]
        if place is None:
            rows += ["  initial begin", "    arr[1].x = 8'h15;", "    arr[0].x = 8'h21;",
                     "    force arr[1].x = 8'h5a;", "    #2 arr[1].x = 8'h16;",
                     '    $display("%h %h", arr[1].x, arr[0].x);', "  end",
                     "  initial begin", '    #1 $display("%h %h", arr[1].x, arr[0].x);',
                     "    #2 release arr[1].x;", '    $display("%h %h", arr[1].x, arr[0].x);',
                     "    arr[1].x = 8'h17;", '    $display("%h %h", arr[1].x, arr[0].x);',
                     "  end"]
            lines = ["5a 21", "5a 21", "5a 21", "17 21"]
        else:
            for row in place:
                rows += body if row == "{body}" else ["  " + row]
        rows.append("endmodule")
        out.update(legal(f"in_{tag}", f"force and release of a member of an element in {text}",
                         rows, lines))
    # A concatenation of an element, a member and a variable.
    out.update(legal(
        "concat", "force and release of a concatenation of an element, a member and a variable",
        ["module top;", "  logic [7:0] mem [2], v;", "  struct { logic [3:0] x; logic [3:0] y; } s;",
         "  initial begin", "    mem[0] = 8'h01; mem[1] = 8'h02; v = 8'h03; s.x = 4'h4; s.y = 4'h5;",
         "    force {mem[1], s.x, v} = 20'habcde;",
         '    #1 $display("%h %h %h %h %h", mem[0], mem[1], v, s.x, s.y);',
         "    mem[0] = 8'h11; mem[1] = 8'h12; v = 8'h13; s.x = 4'h6; s.y = 4'h7;",
         '    #1 $display("%h %h %h %h %h", mem[0], mem[1], v, s.x, s.y);',
         "    release {mem[1], v};", "    mem[1] = 8'h22; v = 8'h23; s.x = 4'h8;",
         '    #1 $display("%h %h %h %h %h", mem[0], mem[1], v, s.x, s.y);',
         "    release s.x;", "    s.x = 4'h9;",
         '    #1 $display("%h %h %h %h %h", mem[0], mem[1], v, s.x, s.y);', "  end", "endmodule"],
        ["01 ab de c 5", "11 ab de c 7", "11 22 23 c 7", "11 22 23 9 7"]))
    # Two elements of one array forced at the same time.
    out.update(legal(
        "two_at_once", "two elements of an array forced and released on their own",
        ["module top;", "  logic [7:0] mem [3];", "  initial begin",
         "    mem[0] = 8'h01; mem[1] = 8'h02; mem[2] = 8'h03;",
         "    force mem[0] = 8'ha0;", "    force mem[2] = 8'ha2;",
         "    foreach (mem[i]) mem[i] = 8'h10 + i;",
         '    #1 $display("%h %h %h", mem[0], mem[1], mem[2]);', "    release mem[0];",
         "    foreach (mem[i]) mem[i] = 8'h20 + i;",
         '    #1 $display("%h %h %h", mem[0], mem[1], mem[2]);', "    release mem[2];",
         "    foreach (mem[i]) mem[i] = 8'h30 + i;",
         '    #1 $display("%h %h %h", mem[0], mem[1], mem[2]);', "  end", "endmodule"],
        ["a0 11 a2", "20 21 a2", "30 31 32"]))
    # A write of the whole array or structure while a part of it is forced.
    out.update(legal(
        "whole_write", "a write of the whole variable while an element or a member is forced",
        ["module top;", "  logic [7:0] mem [3];", "  struct { logic [7:0] x; logic [7:0] y; } s;",
         "  initial begin", "    mem = '{8'h01, 8'h02, 8'h03};", "    s = '{8'h04, 8'h05};",
         "    force mem[1] = 8'haa;", "    force s.y = 8'hbb;",
         "    mem = '{8'h11, 8'h12, 8'h13};", "    s = '{8'h14, 8'h15};",
         '    #1 $display("%h %h %h %h %h", mem[0], mem[1], mem[2], s.x, s.y);',
         "    release mem[1];", "    release s.y;",
         "    mem = '{8'h21, 8'h22, 8'h23};", "    s = '{8'h24, 8'h25};",
         '    #1 $display("%h %h %h %h %h", mem[0], mem[1], mem[2], s.x, s.y);', "  end",
         "endmodule"], ["11 aa 13 14 bb", "21 22 23 24 25"]))
    # x and z, into a four-state and a two-state element.
    out.update(legal(
        "unknown", "x and z forced into a four-state and a two-state element",
        ["module top;", "  logic [3:0] a [2];", "  bit [3:0] b [2];", "  initial begin",
         "    a[0] = 4'h1; a[1] = 4'h2; b[0] = 4'h3; b[1] = 4'h4;",
         "    force a[1] = 4'b1x0z;", "    force b[1] = 4'b1x0z;",
         '    #1 $display("%b %b %b %b", a[0], a[1], b[0], b[1]);', "    release a[1];",
         "    release b[1];", '    #1 $display("%b %b %b %b", a[0], a[1], b[0], b[1]);', "  end",
         "endmodule"], ["0001 1x0z 0011 1000"] * 2, "yes"))
    # A continuous assignment to the element: a release brings it back (10.6.2).
    out.update(legal(
        "continuous", "force and release of an element and a member that continuous assignments "
        "drive",
        ["module top;", "  logic [7:0] src, mem [2];", "  struct { logic [7:0] x; logic [7:0] y; } s;",
         "  assign mem[1] = src;", "  assign s.x = src + 8'h01;", "  initial begin",
         "    src = 8'h10;", "    #1 force mem[1] = 8'haa;", "    force s.x = 8'hbb;",
         '    #1 $display("%h %h", mem[1], s.x);', "    src = 8'h20;",
         '    #1 $display("%h %h", mem[1], s.x);', "    release mem[1];", "    release s.x;",
         '    #1 $display("%h %h", mem[1], s.x);', "    src = 8'h30;",
         '    #1 $display("%h %h", mem[1], s.x);', "  end", "endmodule"],
        ["aa bb", "aa bb", "20 21", "30 31"]))
    # Elements of one variable, each written in its own way (6.5).
    out.update(legal(
        "other_assignments", "force of an element or member beside one that is written in "
        "another way",
        ["module top;", "  logic [7:0] src, mem [2];", "  struct { logic [7:0] x; logic [7:0] y; } s;",
         "  assign mem[0] = src;", "  assign s.x = src;", "  initial begin",
         "    src = 8'h10;", "    mem[1] = 8'h01;", "    s.y = 8'h02;",
         "    force mem[0] = 8'ha0;", "    force mem[1] = 8'ha1;", "    force s.x = 8'ha2;",
         "    force s.y = 8'ha3;", '    #1 $display("%h %h %h %h", mem[0], mem[1], s.x, s.y);',
         "    release mem[0];", "    release mem[1];", "    release s.x;", "    release s.y;",
         '    #1 $display("%h %h %h %h", mem[0], mem[1], s.x, s.y);', "    mem[1] = 8'h03;",
         "    s.y = 8'h04;", '    #1 $display("%h %h %h %h", mem[0], mem[1], s.x, s.y);', "  end",
         "endmodule"], ["a0 a1 a2 a3", "10 a1 10 a3", "10 03 10 04"]))
    # Processes that wait for the element see the force and the release.
    out.update(legal(
        "observed", "a force and a release of an element are events for what reads it",
        ["module top;", "  logic [7:0] src, mem [2];", "  wire [7:0] w = mem[1];",
         "  logic [7:0] c;", "  always_comb c = mem[1] + 8'h01;",
         "  always @(mem[1]) $display(\"%0d event %h\", $time, mem[1]);",
         "  initial begin", "    #1 mem[1] = 8'h10;", "    #1 force mem[1] = 8'h20;",
         "    #1 mem[1] = 8'h30;", "    #1 release mem[1];", "    #1 mem[1] = 8'h40;",
         '    #1 $display("%h %h", w, c);', "  end", "endmodule"],
        ["1 event 10", "2 event 20", "5 event 40", "40 41"]))
    return out


# Illegal targets: tag -> (description, declarations, target with MARK at the error).
ILLEGAL = {
    "bit": ("a bit-select of a variable", ["logic [7:0] v;"], "<^>v[3]"),
    "part": ("a part-select of a variable", ["logic [7:0] v;"], "<^>v[3:0]"),
    "element_bit": ("a bit-select of an element", ["logic [7:0] mem [2];"], "<^>mem[1][0]"),
    "element_part": ("a part-select of an element", ["logic [7:0] mem [2];"], "<^>mem[1][3:0]"),
    "member_bit": ("a bit-select of a member", ["struct { logic [7:0] x; } s;"], "<^>s.x[2]"),
    "packed_member": ("a member of a packed structure",
                      ["struct packed { logic [3:0] a; logic [3:0] b; } p;"], "<^>p.a"),
    "element_packed_member": ("a member of a packed structure in an element",
                              ["typedef struct packed { logic a; logic b; } p_t;", "p_t mem [2];"],
                              "<^>mem[1].a"),
}


STATEMENTS = {"force": "force {} = 1;", "release": "release {};", "assign": "assign {} = 1;",
              "deassign": "deassign {};"}


def illegal_files():
    out = {}
    for tag, (text, declare, target) in ILLEGAL.items():
        for kind, statement in STATEMENTS.items():
            rows = ["module top;"] + ["  " + row for row in declare]
            rows += [f"  initial {statement.format(target)}", "endmodule"]
            article = "an" if kind == "assign" else "a"
            message = MESSAGE if kind in ("force", "release") else ASSIGN_MESSAGE
            out.update(illegal(f"{tag}_{kind}", f"{article} {kind} of {text}", rows, message))
    return out


def files():
    return legal_files() | illegal_files()


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    bad = False
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"{name}: run tools/gen_force_element_matrix.py", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
