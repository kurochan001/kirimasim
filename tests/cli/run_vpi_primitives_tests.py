#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The definitions of user-defined primitives in the object model of VPI (IEEE
1800-2023 37.36, 38.15): their io declarations, the rows of their tables as text and
as characters, with every symbol of Table 29-1, and their initial statements, in both
forms of a declaration, in both tiers, from the source and from the saved SIR."""
import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

from run_vpi_tests import ROOT, build_plugin

# The name, whether it is sequential, the inputs, the initial value and the rows: the
# symbols of the inputs, of the state (none for a combinational one) and of the output.
DEFINITIONS = [
    ("buffer", False, 1, None, [("0", None, "0"), ("1", None, "1")]),
    ("levels", False, 5, None, [("1 1 1 1 1", None, "1"), ("0 ? b ? B", None, "0"),
                                ("x X x ? x", None, "X")]),
    ("wide", False, 10, None, [("1 0 1 0 1 0 1 0 1 0", None, "x")]),
    ("latch", True, 2, "1'b0", [("1 ?", "?", "1"), ("0 1", "?", "0"), ("0 0", "b", "-")]),
    ("edges", True, 3, "1", [("(01) 0 0", "?", "0"), ("(0x) 0 0", "?", "-"), ("(1?) 0 0", "?", "-"),
                             ("(x1) 0 0", "?", "-"), ("(X0) 0 0", "x", "-"), ("(?0) 1 1", "?", "-")]),
    ("letters", True, 1, "1'bx", [("r", "?", "1"), ("f", "?", "0")]),
    ("capitals", True, 1, None, [("R", "?", "1"), ("F", "?", "0")]),
    ("signs", True, 2, "1'B1", [("p ?", "?", "1"), ("n ?", "?", "0"), ("? *", "?", "-")]),
    ("glued", True, 3, "0", [("01(10)", "0", "1"), ("1?r", "1", "0")]),
]


def symbols(row):
    """The symbols of a row, each one or two characters."""
    found, at = [], 0
    text = row.replace(" ", "")
    while at < len(text):
        edge = text[at] == "("
        found.append(text[at + 1:at + 3] if edge else text[at])
        at += 4 if edge else 1
    return found


def declaration(name, sequential, inputs, initial, rows, ansi):
    ports = [f"i{n}" for n in range(inputs)]
    register = "reg " if sequential else ""
    if ansi:
        text = f"primitive {name}(output {register}q, input {', '.join(ports)});\n"
    else:
        text = f"primitive {name}(q, {', '.join(ports)});\n  output q;\n  input {', '.join(ports)};\n"
        text += "  reg q;\n" if sequential else ""
    text += f"  initial q = {initial};\n" if initial else ""
    text += "  table\n"
    for given, state, output in rows:
        text += f"    {given} : " + (f"{state} : " if state else "") + f"{output};\n"
    return text + "  endtable\nendprimitive\n"


def said(name, sequential, inputs, initial, rows, _):
    ports = "".join(f" i{n}/1/1" for n in range(inputs))
    lines = [f"{name} {'vpiSeqPrim' if sequential else 'vpiCombPrim'} {inputs} 0: q/2/1{ports}"
             + (f" initial q = {initial} 1" if initial else "")]
    for given, state, output in rows:
        parts = [symbols(given), *([[state]] if state else []), [output]]
        one = [f"({s})" if len(s) == 2 else s for s in parts[0]]
        text = " : ".join([" ".join(one), *([state] if state else []), output])
        every = sum(parts, [])
        lines.append(f"  {text} [{len(every)}] " + " ".join(s if len(s) == 2 else s + "_" for s in every)
                     + " 10 1")
    return lines


def design(ansi):
    text = "".join(declaration(*one, ansi) for one in DEFINITIONS)
    text += "primitive unused(output q, input i); table 0 : 1; 1 : 0; endtable endprimitive\n"
    text += "module top;\n  reg [9:0] i = 0;\n  wire [31:0] q;\n"
    names, definitions = [], {}
    for n, (name, _, inputs, *_) in enumerate(DEFINITIONS):
        ports = ", ".join(f"i[{k}]" for k in range(inputs))
        text += f"  {name} u{n}(q[{n}], {ports});\n"
        names.append((f"top.u{n}", name))
    text += ("  if (1) begin : gen\n    latch inner(q[20], i[0], i[1]);\n  end\n"
             "  buffer row[1:0](q[22:21], i[1:0]);\n  and gate(q[23], i[0], i[1]);\n"
             "  nmos pass(q[24], i[0], i[1]);\n")
    names += [("top.gen.inner", "latch"), ("top.row[0]", "buffer"), ("top.gate", "and"),
              ("top.pass", "nmos")]
    asked = ", ".join(f'"{path}"' for path, _ in names)
    text += f"  initial #1 $primitives({asked});\nendmodule\n"
    wanted = sum((said(*one, ansi) for one in DEFINITIONS), [])
    sequential = {name: kind for name, kind, *_ in DEFINITIONS}
    for path, name in names:
        kind = sequential.get(name)
        result = ("done" if kind else "vpi_put_value does not write a gate or a switch" if kind is None
                  else "vpi_put_value writes a sequential UDP, not a combinational one")
        wanted.append(f"{path}: {name} {'-' if kind is None else name} write {result}")
    return text, wanted


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    failed = []
    with tempfile.TemporaryDirectory(prefix="vpi primitives ") as tmp:
        root = Path(tmp)
        plugin = root / "primitives.vpi"
        build_plugin(args.cc, ROOT / "tests/probes/vpi/primitives.c", plugin)

        def run(*options):
            ran = subprocess.run([exe, "--vpi=" + str(plugin), *map(str, options)],
                                 cwd=root, capture_output=True, text=True, timeout=120)
            return ran.returncode, ran.stdout.splitlines(), ran.stderr

        for name, ansi in (("ansi", True), ("separate", False)):
            text, wanted = design(ansi)
            source = root / f"{name}.sv"
            source.write_text(text)
            code, dump, error = run("--dump-sir=1", source)
            encoded = [row for row in dump if row.startswith("sir 1 ")]
            if code != 0 or len(encoded) != 1:
                failed.append((name, "dump", code, error[-300:]))
                continue
            saved = root / f"{name}.sir"
            saved.write_text(encoded[0] + "\n")
            for tier in ("vm", "native"):
                for model in (source, f"--load-sir={saved}"):
                    code, got, error = run(f"--tier={tier}", model)
                    if code != 0 or got != wanted:
                        wrong = [pair for pair in zip(got, wanted) if pair[0] != pair[1]]
                        failed.append((name, tier, code, len(got), len(wanted), len(wrong), wrong[:3],
                                       error[-300:]))
    for row in failed:
        print(row)
    print(f"vpi primitives: 2 designs, {len(failed)} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
