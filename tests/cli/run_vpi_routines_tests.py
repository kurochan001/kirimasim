#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""What VPI says of tasks and functions of the foreign language interface (IEEE
1800-2023 37.41, details 6 to 10; 35.5.4, 35.7): each way to import or to export a
routine, with and without a C name, and routines that are neither, in every place
that declares one, in both tiers, from the source and from the saved SIR."""
import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

from run_vpi_tests import ROOT, build_plugin

# vpiAccessType and vpiDPICStr.
EXPORT, IMPORT, DPI_C = "vpiDPIExportAcc", "vpiDPIImportAcc", "vpiDPIC"
ARGUMENTS = "input logic [3:0] a, inout int b"
SHOWN = " a:1 b:3"
# The qualifier of an import, its result type, pure and context.
IMPORTS = {
    "pure": ("pure ", "byte", 1, 0),
    "context": ("context ", "int", 0, 1),
    "plain": ("", "void", 0, 0),
    "context_task": ("context ", None, 0, 1),
    "plain_task": ("", None, 0, 0),
}
RESULTS = {"byte": " size 8 result vpiByteVar", "int": " size 32 result vpiIntVar",
           "void": " size 0 result -"}
# What declares routines, and the names of the scopes that it makes.
PLACES = {
    "module": (("top.one", "top.two"), "module leaf;\n{}endmodule\n"),
    "package": (("pack",), "package pack;\n{}endpackage\n"),
    "unit": (("$unit",), "{}"),
    "interface": (("top.link",), "interface bus;\n{}endinterface\n"),
    "generate": (("top.gen",), None),
}


def routines(place):
    """The declarations, and what VPI says of each."""
    text, said = [], {}

    def tell(name, kind, access, version, linkage, pure, context, result, shown):
        said[name] = (f"{kind} {access} {version} as {linkage} pure {pure} "
                      f"context {context}{'' if kind == 'vpiTask' else RESULTS[result]}{shown}")

    for name, (qualifier, result, pure, context) in IMPORTS.items():
        for given in ("", "c_" + name + " = "):
            routine = "in_" + name + ("_named" if given else "")
            kind = f"function {result}" if result else "task"
            # A pure function has inputs only (35.5.2).
            arguments = "input logic [3:0] a" if pure else ARGUMENTS
            text.append(f'  import "DPI-C" {qualifier}{given}{kind} {routine}({arguments});\n')
            tell(routine, "vpiFunction" if result else "vpiTask", IMPORT, DPI_C,
                 given[:-3] or routine, pure, context, result, " a:1" if pure else SHOWN)
    for result in ("byte", None):
        for given in ("", "c_out = "):
            kind = "function" if result else "task"
            routine = f"out_{kind}" + ("_named" if given else "")
            # One name of C has one signature in the whole design (35.5.4).
            linkage = f"{place}_{routine}" if given else routine
            if given:
                text.append(f'  export "DPI-C" {linkage} = {kind} {routine};\n')
            else:
                text.append(f'  export "DPI-C" {kind} {routine};\n')
            body = " return 1;" if result else ""
            text.append(f"  {kind} {result or ''} {routine}({ARGUMENTS});{body} end{kind}\n")
            tell(routine, "vpiFunction" if result else "vpiTask", EXPORT, DPI_C, linkage, 0, 0,
                 result, SHOWN)
    for result in ("int", None):
        kind = "function" if result else "task"
        body = " return 1;" if result else ""
        text.append(f"  {kind} automatic {result or ''} own_{kind}({ARGUMENTS});{body} end{kind}\n")
        tell(f"own_{kind}", "vpiFunction" if result else "vpiTask", "-", "-", "-", 0, 0, result, SHOWN)
    return "".join(text), said


def design(place):
    scopes, around = PLACES[place]
    text, said = routines(place)
    names = {f"{scope}{'::' if place in ('package', 'unit') else '.'}{name}": told
             for scope in scopes for name, told in said.items()}
    asked = ", ".join(f'"{name}"' for name in names)
    inside = {"module": "  leaf one(), two();\n", "interface": "  bus link();\n",
              "package": "  import pack::*;\n",
              "generate": f"  if (1) begin : gen\n{text}  end\n"}.get(place, "")
    return ((around.format(text) if around else "")
            + f"module top;\n{inside}  initial $routines({asked});\nendmodule\n",
            [f"{name}: {told}" for name, told in names.items()])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    failed = []
    with tempfile.TemporaryDirectory(prefix="vpi routines ") as tmp:
        root = Path(tmp)
        plugin = root / "routines.vpi"
        build_plugin(args.cc, ROOT / "tests/probes/vpi/routines.c", plugin)

        def run(*options):
            ran = subprocess.run([exe, "--vpi=" + str(plugin), *map(str, options)],
                                 cwd=root, capture_output=True, text=True, timeout=120)
            return ran.returncode, ran.stdout.splitlines(), ran.stderr

        for place in PLACES:
            text, wanted = design(place)
            source = root / f"{place}.sv"
            source.write_text(text)
            code, dump, error = run("--dump-sir=1", source)
            encoded = [line for line in dump if line.startswith("sir 1 ")]
            if code != 0 or len(encoded) != 1:
                failed.append((place, "dump", code, error[-300:]))
                continue
            saved = root / f"{place}.sir"
            saved.write_text(encoded[0] + "\n")
            for tier in ("vm", "native"):
                for model in (source, f"--load-sir={saved}"):
                    code, got, error = run(f"--tier={tier}", model)
                    if code != 0 or got != wanted:
                        wrong = [pair for pair in zip(got, wanted) if pair[0] != pair[1]]
                        failed.append((place, tier, code, len(got), len(wanted), len(wrong),
                                       wrong[:2], error[-300:]))
    for row in failed:
        print(row)
    print(f"vpi routines: {len(PLACES)} designs, {len(failed)} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
