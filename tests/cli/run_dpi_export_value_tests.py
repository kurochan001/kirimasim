#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Exercise C-owned output storage, packed word boundaries and exported string lifetimes."""
import argparse
import itertools
import json
from pathlib import Path
import subprocess
import tempfile


def design(width, token):
    return f"""module top;
  localparam int W={width}, TOKEN={token};
  typedef struct packed {{ logic [W-1:0] bits; }} packed_t;
  typedef enum int {{ Low=7, High=19 }} choice_t;
  int entries;
  import "DPI-C" context function int visit_depth(int n);
  export "DPI-C" depth_sv = function descend;
  function automatic int descend(int n);
    if (n == 0) return 10;
    return 1+visit_depth(n-1);
  endfunction
  export "DPI-C" vectors_sv = function vectors;
  function automatic int vectors(input packed_t a, inout logic [W-1:0] b, output logic [W-1:0] c,
      input bit [W-1:0] d, inout bit [W-1:0] e, output bit [W-1:0] f, output logic flag);
    entries++; c=b; b=a.bits; f=e; e=d; flag=1'bz; return TOKEN;
  endfunction
  export "DPI-C" numbers_sv = function numbers;
  function automatic void numbers(inout byte c, output byte unsigned uc, inout shortint h,
      output shortint unsigned uh, inout int i, output int unsigned ui,
      inout longint j, output longint unsigned uj, inout shortreal small_value,
      output real large_value, inout integer four, output time when_value);
    entries++; uc=c; c+=7; uh=h; h+=7; ui=i; i+=7; uj=j; j+=7;
    large_value=small_value; small_value+=0.5; when_value={{32'hffffffff,four}}; four='z;
  endfunction
  export "DPI-C" strings_sv = function text_values;
  function automatic string text_values(input string arg, inout string changing, output string prior);
    entries++; prior=changing; changing={{"new-",arg}}; return {{"ret-",arg}};
  endfunction
  export "DPI-C" handles_sv = function pass_handles;
  function automatic chandle pass_handles(input chandle arg, inout chandle changing, output chandle prior);
    entries++; prior=changing; changing=arg; return changing;
  endfunction
  export "DPI-C" enum_sv = function other;
  function automatic int other(choice_t x);
    entries++; return x == High ? Low : High;
  endfunction
  export "DPI-C" stop_values_sv = function stop_values;
  function automatic void stop_values(inout int a, output int b);
    a=37; b=43; $finish(0);
  endfunction
  import "DPI-C" context function void stop_in_export();
  import "DPI-C" context function int exercise_values(int width, int token);
  import "DPI-C" context function void bad_address(int use_null_string);
  initial begin
    int status;
    if ($test$plusargs("depth")) begin $display("depth %0d",visit_depth(5)); $finish(0); end
    if ($test$plusargs("finish")) stop_in_export();
    if ($test$plusargs("null-string")) bad_address(1);
    if ($test$plusargs("null-address")) bad_address(0);
    status=exercise_values(W,TOKEN);
    if (status != 0) $fatal(1,"foreign check %0d",status);
    $display("width %0d token %0d entries %0d",W,TOKEN,entries);
  end
endmodule
"""


def expected(width, token):
    return f"width {width} token {token} entries 9\n"


def check(exe, library, root):
    def run(*args, code=0):
        r = subprocess.run([exe, "--cache-dir=cache", *map(str, args)], cwd=root,
                           capture_output=True, text=True, timeout=90)
        assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
        return r
    for width, token in ((1, 37), (33, 9), (65, 19), (129, 73)):
        sv = root/"values.sv"
        sv.write_text(design(width, token))
        dumped = run("--dump-sir=1", sv).stdout
        sir = root/"values.sir"
        sir.write_text(dumped)
        saved = "--load-sir=" + str(sir)
        assert run("--dump-sir=1", saved).stdout == dumped
        for tier, source in itertools.product(("--tier=vm", "--tier=native"), (sv, saved)):
            assert run(tier, "-sv_lib", library, source).stdout == expected(width, token)
        if width == 129:
            for tier in ("--tier=vm", "--tier=native"):
                assert run(tier, "--max-call-depth=6", "-sv_lib", library, saved, "+depth").stdout == "depth 15\n"
                limited = run(tier, "--max-call-depth=5", "-sv_lib", library, saved, "+depth", code=6)
                assert "calls nested more than 5 deep" in limited.stderr and not limited.stdout
                r = run(tier, "--result=result.json", "-sv_lib", library, saved, "+finish")
                assert r.stdout == "C kept both values\n"
                assert json.loads((root/"result.json").read_text())["end"]["reason"] == "finish"
            for flag, text in (("+null-address", "null argument address"), ("+null-string", "null string")):
                r = run("--result=result.json", "-sv_lib", library, saved, flag, code=2)
                assert text in r.stderr and not r.stdout
                assert json.loads((root/"result.json").read_text())["end"]["reason"] == "error"

    # A single C linkage name has one packed width at every declaration.
    def leaf(module, name, width):
        return f'''module {module};
          export "DPI-C" {name} = function same;
          function automatic void same(inout bit [{width-1}:0] a); a=~a; endfunction
        endmodule
        '''
    sv.write_text(leaf("left_leaf", "shared_a", 3) + leaf("right_leaf", "shared_b", 5) +
                  "module top; left_leaf a(); right_leaf b(); endmodule\n")
    valid = run("--dump-sir=1", sv).stdout
    assert valid.count('dpiExport="shared_b"') == 1
    sir.write_text(valid.replace('dpiExport="shared_b"', 'dpiExport="shared_a"'))
    assert "invalid or conflicting scoped DPI export" in run(saved, code=2).stderr


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--library", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check(args.kirimasim.resolve(), args.library.resolve().with_suffix(""), Path(tmp))
