#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""What the matrix of ref ports (tools/gen_ref_port_matrix.py) cannot show:
the forms that SIR_SPEC.md 3.5 reports as unsupported, each at its position,
and the second name of a variable in a waveform (WAVEFORM.md 2).
"""

import argparse
import re
import subprocess
import sys
import tempfile
from pathlib import Path

REFUSED = {
    "bounds": ("module m(ref int x[3]); endmodule\n"
               "module top; int v[1:3]; m u(v); endmodule\n",
               "2:29: error: unsupported: ref port of an array whose bounds are not those of its "
               "variable"),
    "direction": ("module m(ref int x[0:2]); endmodule\n"
                  "module top; int v[2:0]; m u(v); endmodule\n",
                  "2:29: error: unsupported: ref port of an array whose bounds are not those of "
                  "its variable"),
    "index": ("module m(ref int x); endmodule\n"
              "module top; int v[3], i; m u(v[i]); endmodule\n",
              "2:30: error: unsupported: ref port of an element that is chosen while the design "
              "runs"),
    "index_below": ("typedef struct { int n; } s;\nmodule m(ref int x); endmodule\n"
                    "module top; s v[3]; int i; m u(v[i].n); endmodule\n",
                    "3:32: error: unsupported: ref port of an element that is chosen while the "
                    "design runs"),
    "part_of_a_variable": ("module m(.p(x[3:0])); ref logic [7:0] x; endmodule\n"
                           "module top; logic [3:0] v; m u(v); endmodule\n",
                           "1:39: error: unsupported: ref port of a part of a variable"),
}
WAVE = """typedef struct { int a; real b; } pair;
module leaf(ref logic [5:2] whole, ref logic [3:0] element, ref pair both, ref real member,
            ref event e);
endmodule
module middle(ref logic [5:2] w); logic [3:0] a[2]; pair p, q; event own;
  leaf inner(w, a[1], p, q.b, own);
endmodule
module top; logic [3:0] v = 5; middle m(v); initial begin $dumpfile("x.vcd"); $dumpvars; #1; end
endmodule
"""


def run(exe, text, flags, work):
    (work / "x.sv").write_text(text)
    return subprocess.run([exe, *flags, "x.sv"], cwd=work, text=True, capture_output=True,
                          timeout=120, check=False)


def codes(vcd):
    """The identifier code of each variable, by its full name."""
    scopes, found = [], {}
    for words in (line.split() for line in vcd.splitlines()):
        if words[:1] == ["$scope"]:
            scopes.append(words[2])
        elif words[:1] == ["$upscope"]:
            scopes.pop()
        elif words[:1] == ["$var"]:
            found[".".join([*scopes, words[4]])] = (words[3], " ".join(words[5:-1]))
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("kirimasim", type=lambda p: str(Path(p).resolve()))
    args = ap.parse_args()
    bad = []
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name, (text, wanted) in REFUSED.items():
            result = run(args.kirimasim, text, [], work)
            errors = re.findall(r"^x\.sv:(.*error: .*)$", result.stderr, re.M)
            if result.returncode != 2 or not errors or not errors[0].startswith(wanted):
                bad.append(f"{name}: exit code {result.returncode}, {errors}")
        for tier in ("vm", "native"):
            result = run(args.kirimasim, WAVE, [f"--tier={tier}"], work)
            found = codes((work / "x.vcd").read_text()) if result.returncode == 0 else {}
            same = {"top.m.w": "top.v", "top.m.inner.whole": "top.v",
                    "top.m.inner.both.a": "top.m.p.a", "top.m.inner.both.b": "top.m.p.b",
                    "top.m.inner.member": "top.m.q.b", "top.m.inner.e": "top.m.own"}
            for port, variable in same.items():
                if port not in found or found[port][0] != found[variable][0]:
                    bad.append(f"{tier}: {port} is not {variable} in the waveform")
            if "top.m.inner.element" in found:
                bad.append(f"{tier}: an element of an array is in the waveform")
            if found.get("top.m.inner.whole", ("", ""))[1] != "[5:2]":
                bad.append(f"{tier}: a port has the range of its own declaration")
    for line in bad:
        print(line, file=sys.stderr)
    print(f"ref ports: {len(REFUSED) + 2} runs, {len(bad)} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
