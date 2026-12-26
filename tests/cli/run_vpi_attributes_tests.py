#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The attributes of the source in the object model of VPI (IEEE 1800-2023 37.83,
5.12): every construct of the diagram that the grammar gives one, in each container that
can hold it, and every form of a value, in both tiers, from the source and from the saved
SIR. A constant, which the diagram does not have, refuses the relation."""
import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

from run_vpi_tests import ROOT, build_plugin

# What an attribute is written as, and what vpiObjTypeVal gives.
VALUES = [("= 23", "23"), ("= -4", "-4"), ("= 3 + 4", "7"), ("= 4'b1x0z", "c/5"), ("= 2.5", "2.5"),
          ('= "text"', '"text"'), ("", "bit 1"), ("= 1'b0", "bit 0"), ("= 40'h12", "12/0")]
# The constructs: the source, with @1, @2, ... for the attributes, the containers that
# can have it (m: module and generate block, M: module, i: interface, p: package, g: program), and
# the objects that have each attribute.
CONSTRUCTS = [
    ("@1 wire w;", "mi", ["Net w"]),
    ("@1 wire [3:0] wa[1:0];", "mi", ["NetArray wa"]),
    ("@1 logic [3:0] v;", "mipg", ["Reg v"]),
    ("@1 int one, two;", "mipg", ["IntVar one|IntVar two"]),
    ("@1 int list[2];", "mipg", ["RegArray list"]),
    ("@1 real r;", "mipg", ["RealVar r"]),
    ("@1 string text;", "mipg", ["StringVar text"]),
    ("@1 event e;", "mipg", ["NamedEvent e"]),
    ("@1 specparam T = 3;", "M", ["SpecParam T"]),
    ("wire y; logic a; @1 and gate(y, a, a);", "m", ["Gate gate"]),
    ("wire y; logic a; @1 bufif1 (y, a, a);", "m", ["Gate -"]),
    ("wire y; logic a; @1 keep prim(y, a);", "m", ["Udp prim"]),
    ("wire [1:0] y; logic a; @1 keep row[1:0](y, a);", "m", ["Udp row[1]|Udp row[0]"]),
    ("int n; @1 task t; @2 n <= 1; endtask", "mig", ["Task t", "Assignment -"]),
    ("@1 function int f(int a); return a; endfunction", "mipg", ["Function f"]),
    ("logic a; @1 sequence s; a; endsequence", "mig", ["SequenceDecl s"]),
    ("logic a; @1 property p; a; endproperty", "mig", ["PropertyDecl p"]),
    ("logic a, k; @1 named: assert property (@(posedge k) a);", "mig", ["Assert named"]),
    ("logic a, k; @1 clocking cb @(posedge k); input a; endclocking", "mig", ["ClockingBlock cb"]),
    ("@1 class c; @2 rand int x; @3 constraint k { x > 0; } @4 function void f; endfunction "
     "endclass", "mpg", ["ClassDefn c", "IntVar x", "Constraint k", "Function f"]),
    ("int n; logic a; @1 always @(a) @2 n = n + @3 1;", "mi",
     ["Always -", "Assignment -", "Operation -"]),
    ("int n; @1 initial @2 n = ! @3 n;", "mig", ["Initial -", "Assignment -", "Operation -"]),
    ("int n; @1 final n = 1;", "mig", ["Final -"]),
    ("int n; initial @1 begin n = 1; end", "mig", ["Begin -"]),
    ("int n; initial @1 begin : named n = 1; end", "mig", ["NamedBegin named"]),
    ("int n; initial @1 fork n = 1; join", "mig", ["Fork -"]),
    ("int n; initial begin @1 if (n == @2 1) @3 n = 2; else @4 n = 3; end", "mig",
     ["IfElse -", "Operation -", "Assignment -", "Assignment -"]),
    ("int n; initial begin @1 for (int i = 0; i < 2; i++) @2 n = i; end", "mig",
     ["For -", "Assignment -"]),
    ("int n; initial begin @1 repeat (2) @2 n++; end", "mig", ["Repeat -", "Assignment -"]),
    ("int n; initial begin @1 n = n ? @2 1 : 2; end", "mig", ["Assignment -", "Operation -"]),
    ("initial begin @1 $display; @2 t; end task t; endtask", "mig",
     ["SysTaskCall $display", "TaskCall -"]),
    ("initial begin a1: @1 assert (1); end", "mig", ["ImmediateAssert a1"]),
]
CELLS = """@1 primitive keep(output q, input a);
  table 0 : 0; 1 : 1; endtable
endprimitive
@2 module ansi(@3 input a, output b);
  @4 parameter P = 1;
  parameter Q = 1;
  specify
    (a => b) = 1;
    $setup(a, b, 1);
  endspecify
endmodule
@5 module separate(a, b);
  @6 input a;
  output b;
endmodule
@7 interface plain;
endinterface
@8 package pack;
endpackage
@9 module top;
  logic a;
  wire y, z;
  keep prim(y, a);
  @10 ansi #(.P(2), .Q(3)) first(@11 .a(a), @12 .b());
  @13 separate second(@14 a, z);
  @15 ansi more[1:0](.a(a), .b());
  @16 plain bus();
  initial $attributes;
endmodule
"""
OF_CELLS = {1: "Udp prim", 2: "Module first|Module more[1]|Module more[0]",
            3: "Port a@first|Port a@more|Port a@more|Net a@first|Net a@more|Net a@more",
            4: "ParamAssign -", 5: "Module second", 6: "Port a@second|Net a@second",
            7: "Interface bus", 8: "Package pack", 9: "Module top", 10: "Module first",
            11: "Port a@first", 12: "Port b", 13: "Module second", 14: "Port a@second",
            15: "Module more[1]|Module more[0]", 16: "Interface bus"}
DEFINITION = {1, 2, 4, 5, 7, 8, 9}
CONTAINERS = {
    "module": ("mM", "module top;\n{}\n  initial $attributes;\nendmodule\n"),
    "generate": ("m", "module top;\n  if (1) begin : g\n{}\n  end\n  initial $attributes;\nendmodule\n"),
    "interface": ("i", "interface plain;\n{}\nendinterface\nmodule top;\n  plain bus();\n"
                       "  initial $attributes;\nendmodule\n"),
    "package": ("p", "package pack;\n{}\nendpackage\nmodule top;\n  initial $attributes;\nendmodule\n"),
    "program": ("g", "program inner;\n{}\nendprogram\nmodule top;\n  inner u();\n"
                     "  initial $attributes;\nendmodule\n"),
}
KEEP = "primitive keep(output q, input a); table 0 : 0; 1 : 1; endtable endprimitive\n"


def attached(text, number, value):
    """The text with its attributes, whose names say which one each is."""
    for n in range(20, 0, -1):
        text = text.replace(f"@{n} ", f"(* a{number}_{n} {value} *) ")
    return text


def of_constructs(container):
    """One line for each construct: the line is what vpiDefLineNo gives."""
    letters, frame = CONTAINERS[container]
    frame = KEEP + frame
    first = frame[:frame.index("{}")].count("\n") + 1
    lines, wanted = [], []
    rows = [one for one in CONSTRUCTS if set(letters) & set(one[1])]
    for number, (text, _, objects) in enumerate(rows):
        value, given = VALUES[number % len(VALUES)]
        body = attached(text, number, value)
        lines.append(rename(body, number))
        for n, names in enumerate(objects, 1):
            for name in names.split("|"):
                wanted.append(f"{rename(name, number)}: a{number}_{n}={given} {first + number}")
    return frame.replace("{}", "\n".join(lines)), wanted


NAMES = ("w", "wa", "v", "one", "two", "list", "r", "text", "e", "T", "gate", "prim", "row", "t", "f",
         "s", "p", "named", "cb", "c", "x", "k", "y", "a", "n", "a1")


def rename(text, number):
    """Each name that a construct declares, with the number of the construct."""
    out, word = [], ""
    quoted = False
    for char in text + " ":
        if char.isalnum() or char in "_$":
            word += char
            continue
        out.append(word + f"_{number}" if word in NAMES and not quoted else word)
        quoted ^= char == '"'
        out.append(char)
        word = ""
    return "".join(out)[:-1]


def of_cells():
    text, wanted = CELLS, []
    for n in range(16, 0, -1):
        text = text.replace(f"@{n} ", f"(* a{n} = {n} *) ")
    for n, names in OF_CELLS.items():
        line = next(i for i, row in enumerate(text.splitlines(), 1) if f"(* a{n} " in row)
        for name in names.split("|"):
            definition = "definition " if n in DEFINITION or name.startswith("Port") and n < 9 else ""
            wanted.append(f"{name.partition('@')[0]}: a{n}={n} {definition}{line}")
    return text, wanted


def split(lines):
    """Each attribute that a line gives, with the object in front of it."""
    found = []
    for line in lines:
        name, _, rest = line.partition(": ")
        part, own = [], []
        for word in rest.split(" "):
            part.append(word)
            if word.isdigit() and "=" not in word and (len(part) > 1):
                if not (part[0].endswith("bit") and len(part) == 2):
                    own.append(f"{name}: {' '.join(part)}")
                    part = []
        found += own if len(own) == len(set(own)) else [f"{line} (one of them twice)"]
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    failed, count = [], 0
    designs = {name: of_constructs(name) for name in CONTAINERS} | {"cells": of_cells()}
    with tempfile.TemporaryDirectory(prefix="vpi attributes ") as tmp:
        root = Path(tmp)
        plugin = root / "attributes.vpi"
        build_plugin(args.cc, ROOT / "tests/probes/vpi/attributes.c", plugin)

        def run(*options):
            ran = subprocess.run([exe, "--vpi=" + str(plugin), *map(str, options)], cwd=root,
                                 capture_output=True, text=True, timeout=120)
            return ran.returncode, ran.stdout.splitlines(), ran.stderr

        for name, (text, wanted) in designs.items():
            source = root / f"{name}.sv"
            source.write_text(text)
            code, dump, error = run("--dump-sir=1", source)
            encoded = [row for row in dump if row.startswith("sir 1 ")]
            if code != 0 or len(encoded) != 1:
                failed.append((name, "dump", code, error[-600:]))
                continue
            saved = root / f"{name}.sir"
            saved.write_text(encoded[0] + "\n")
            for tier in ("vm", "native"):
                for model in (source, f"--load-sir={saved}"):
                    code, lines, error = run(f"--tier={tier}", model)
                    count += 1
                    got = split(row for row in lines if " wrong," not in row and row)
                    end = [row for row in lines if " wrong," in row]
                    if (code != 0 or sorted(set(got)) != sorted(set(wanted))
                            or end != ["0 wrong, some without attributes: 1"]):
                        failed.append((name, tier, code, end, sorted(set(got) - set(wanted))[:6],
                                       sorted(set(wanted) - set(got))[:6], error[-200:]))
    for row in failed:
        print(row)
    print(f"vpi attributes: {count} runs, {sum(len(w) for _, w in designs.values())} attributes, "
          f"{len(failed)} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
