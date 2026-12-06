#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Names of the hierarchy in SIR operands (SIR_SPEC.md 5.14).

- Every way front writes a scope (a severity task, the implicit failure of an
  assertion, $stacktrace, a unique case violation, a format given at run time,
  %m of a constant format, $printtimescale) prints the same through
  --dump-sir=1 and --load-sir as in the direct run, on both tiers.
- SIR saved before names, with texts where the scopes are, loads and prints
  as the same design with names does.
"""

import argparse
import re
import subprocess
import tempfile
from pathlib import Path

# Scopes only: every name of its SIR stands where a scope does, so a text may
# replace it as in SIR saved before names.
SCOPES = r"""
module top;
  int sel = 3;
  string fmt = "runtime %m and %0d";
  string s;
  task automatic work(int n);
    begin : inner
      $info("info %0d", n);
      $warning("warning");
      $error("error");
      $stacktrace;
      s = $sformatf(fmt, n);
      $display("%s", s);
    end
  endtask
  initial begin : blk
    work(7);
    assert (sel == 0);
    unique case (sel)
      0: $display("zero");
      1: $display("one");
    endcase
    #1 $display("done");
  end
endmodule
"""

# %m and $printtimescale, whose names stand among the values of a format.
FORMATS = r"""
`timescale 1ns / 1ps
package pk;
  function automatic string where();
    $info("package info");
    return $sformatf("%m");
  endfunction
endpackage
module leaf;
  function automatic string where();
    return $sformatf("[%m] %%m %d [%M]", 4);
  endfunction
  initial begin : named
    $display("%m: %s", where());
    $write("%m %0d %m\n", 2);
    $display("package %s", pk::where());
    $printtimescale;
  end
endmodule
module top;
  leaf u();
  leaf \esc%d ();
  if (1) begin : g
    leaf v();
  end
  initial $printtimescale(top.u);
endmodule
"""


def run(exe, *args, cwd):
    r = subprocess.run([str(exe), *map(str, args)], cwd=cwd, capture_output=True, text=True,
                       timeout=120)
    # The first line of the log names the arguments, which differ.
    err = "".join(line for line in r.stderr.splitlines(keepends=True)
                  if not line.startswith("kirimasim: info: kirimasim "))
    return r.returncode, r.stdout, err


def check(exe, root, name, source, texts):
    sv = root / f"{name}.sv"
    sv.write_text(source)
    for tier in ("vm", "native"):
        direct = run(exe, f"--tier={tier}", sv, cwd=root)
        code, text, err = run(exe, "--dump-sir=1", sv, cwd=root)
        assert code == 0, (name, err)
        assert "name{text=" in text, name
        sir = root / f"{name}.sir"
        sir.write_text(text)
        loaded = run(exe, f"--tier={tier}", f"--load-sir={sir}", cwd=root)
        assert loaded == direct, (name, tier, direct, loaded)
        if not texts:
            continue
        # As saved before names: every scope a text.
        old = root / f"{name}-texts.sir"
        old.write_text(text.replace("name{text=", "text{text="))
        loaded = run(exe, f"--tier={tier}", f"--load-sir={old}", cwd=root)
        assert loaded == direct, (name, tier, "texts", direct, loaded)
    return direct


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", type=Path, required=True)
    args = parser.parse_args()
    exe = args.kirimasim.resolve()
    with tempfile.TemporaryDirectory(prefix="kirimasim scope names ") as temp:
        root = Path(temp)
        _, out, err = check(exe, root, "scopes", SCOPES, True)
        for scope in ("top.work.inner", "top.blk"):
            assert scope in out + err, (scope, out, err)
        _, out, _ = check(exe, root, "formats", FORMATS, False)
        lines = out.splitlines()
        for path in ("top.u", "top.\\esc%d ", "top.g.v"):
            assert f"{path}.named: [{path}.where] %m           4 [{path}.where]" \
                in lines, (path, out)
            assert f"{path}.named 2 {path}.named" in lines, (path, out)
            assert f"Time scale of ({path}) is 1ns / 1ps" in lines, (path, out)
        assert re.search(r"^Time scale of \(top\.u\) is", out, re.M)
        assert lines.count("package pk::where") == 3, out
    print("scope names: ok")


if __name__ == "__main__":
    main()
