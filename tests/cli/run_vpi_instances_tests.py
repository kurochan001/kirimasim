#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""What VPI says of the directives and the configuration of an instance (IEEE
1800-2023 37.10): the default net type and the drive of unconnected ports that were
in force where the definition begins (22.8, 22.9, 22.3), and the library, the cell
and the configuration that bound it (33.7), in both tiers, from the source and from
the saved SIR."""
import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

from run_vpi_tests import ROOT, build_plugin

# The names of `default_nettype and what vpiDefNetType gives.
NETS = {"wire": "vpiWire", "wand": "vpiWand", "wor": "vpiWor", "tri": "vpiTri",
        "tri0": "vpiTri0", "tri1": "vpiTri1", "trireg": "vpiTriReg", "triand": "vpiTriAnd",
        "trior": "vpiTriOr", "none": "vpiNone", "uwire": "vpiUwire"}
# What sets the drive of unconnected ports, and vpiUnconnDrive.
DRIVES = {"`nounconnected_drive": "vpiHighZ", "`unconnected_drive pull1": "vpiPull1",
          "`unconnected_drive pull0": "vpiPull0"}
USUAL = ("vpiWire", "vpiHighZ")
KINDS = {"module": "endmodule", "interface": "endinterface", "program": "endprogram"}


def line(path, net, drive, cell, config="-"):
    return f"{path} {net} {drive} vpiDelayModeNone 0 {int('.' not in path)} work {cell} {config}"


def directives():
    """Every net type and every drive, on each kind of definition."""
    text, inside, wanted, package = [], {kind: [] for kind in KINDS}, {kind: [] for kind in KINDS}, []
    drives = list(DRIVES)
    for number, (name, net) in enumerate(NETS.items()):
        for step, (kind, end) in enumerate(KINDS.items()):
            drive = drives[(number + step) % len(drives)]
            text.append(f"`default_nettype {name}\n{drive}\n{kind} {kind[0]}_{name}; {end}\n")
            inside[kind].append(f"  {kind[0]}_{name} i{kind[0]}_{name}();\n")
            wanted[kind].append(line(f"top.i{kind[0]}_{name}", net, DRIVES[drive], f"{kind[0]}_{name}"))
        text.append(f"package p_{name}; endpackage\n")
        package.append(f"p_{name}:: {net}")
    text.append("`resetall\nmodule top;\n" + "".join(sum(inside.values(), []))
                + "  initial $instances;\nendmodule\n")
    return "".join(text), [line("top", *USUAL, "top"), *sum(wanted.values(), []), *package], []


# A configuration, an instance and a cell clause, one configuration that uses another, and a
# generate block and an array under it (33.4.1, 33.4.2).
CONFIGURED = """module leaf; endmodule
module other; endmodule
module mid;
  leaf below();
endmodule
module top;
  leaf plain(), chosen(), row[1:0]();
  mid same(), nested();
  if (1) begin : gen
    leaf inner();
  end
  initial $instances;
endmodule
"""
CONFIGURATIONS = """config outer;
  design work.top;
  default liblist work;
  instance top.chosen use work.other;
  instance top.nested use work.inner_config:config;
endconfig
config inner_config;
  design work.mid;
  cell leaf use work.other;
endconfig
"""


def configured(config):
    outer, inner = ("work.outer", "work.inner_config") if config else ("-", "-")
    other = "other" if config else "leaf"
    # The top module takes the configuration that has it in its design statement (CLI.md 2.1).
    return CONFIGURED + (CONFIGURATIONS if config else ""), [
        line("top", *USUAL, "top", outer),
        line("top.plain", *USUAL, "leaf", outer),
        line("top.chosen", *USUAL, other, outer),
        line("top.row[1]", *USUAL, "leaf", outer),
        line("top.row[0]", *USUAL, "leaf", outer),
        line("top.same", *USUAL, "mid", outer),
        line("top.same.below", *USUAL, "leaf", outer),
        line("top.nested", *USUAL, "mid", inner),
        line("top.nested.below", *USUAL, other, inner),
    ], ["--top=outer" if config else "--top=top"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    cases = {"directives": directives(), "configured": configured(True), "bare": configured(False)}
    failed = []
    with tempfile.TemporaryDirectory(prefix="vpi instances ") as tmp:
        root = Path(tmp)
        plugin = root / "instances.vpi"
        build_plugin(args.cc, ROOT / "tests/probes/vpi/instances.c", plugin)

        def run(*options):
            ran = subprocess.run([exe, "--vpi=" + str(plugin), *map(str, options)],
                                 cwd=root, capture_output=True, text=True, timeout=120)
            return ran.returncode, ran.stdout.splitlines(), ran.stderr

        for name, (text, wanted, options) in cases.items():
            source = root / f"{name}.sv"
            source.write_text(text)
            code, dump, error = run("--dump-sir=1", *options, source)
            encoded = [row for row in dump if row.startswith("sir 1 ")]
            if code != 0 or len(encoded) != 1:
                failed.append((name, "dump", code, error[-300:]))
                continue
            saved = root / f"{name}.sir"
            saved.write_text(encoded[0] + "\n")
            for tier in ("vm", "native"):
                for model in ([*options, source], [f"--load-sir={saved}"]):
                    code, got, error = run(f"--tier={tier}", *model)
                    if code != 0 or sorted(got) != sorted(wanted):
                        failed.append((name, tier, len(model), code, len(got), len(wanted),
                                       sorted(set(got) - set(wanted))[:4],
                                       sorted(set(wanted) - set(got))[:4], error[-300:]))
    for row in failed:
        print(row)
    print(f"vpi instances: {len(cases)} designs, {len(failed)} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
