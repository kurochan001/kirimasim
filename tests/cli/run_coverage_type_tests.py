#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check the covergroup names that the coverage file gives its instances.

A constructed instance records its covergroup declaration name as `type`
(ASSERTION_COVERAGE_SPEC, "Coverage file"). A covergroup declared in a class
declares an anonymous covergroup type and a property of it (19.4), so its
name is the class's name, `::` and the covergroup identifier (amended
2026-12-15, #204); a covergroup declared in a module or a package keeps its
hierarchical name.

The matrix: where the covergroup is declared (a module, a package, a class
of a package with two covergroups, a class nested in a class, two
specializations of a parameterized class, a class of the compilation unit, a
class of a module, a base class and a class derived from it, each with a
covergroup) and the tier. Every instance is constructed once; the test
compares the set of `type` values with the expected names.
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

GROUP = '''covergroup {name} with function sample(bit v);
      cp: coverpoint v;
    endgroup'''

DESIGN = f'''package p;
  {GROUP.format(name="pkg_cg")}
  class holder;
    {GROUP.format(name="first_cg")}
    {GROUP.format(name="second_cg")}
    function new();
      first_cg = new;
      second_cg = new;
    endfunction
  endclass
  class outer;
    class inner;
      {GROUP.format(name="cg")}
      function new(); cg = new; endfunction
    endclass
  endclass
  class param #(int N = 1);
    {GROUP.format(name="cg")}
    function new(); cg = new; endfunction
  endclass
  class base;
    {GROUP.format(name="base_cg")}
    function new(); base_cg = new; endfunction
  endclass
  class derived extends base;
    {GROUP.format(name="derived_cg")}
    function new(); super.new(); derived_cg = new; endfunction
  endclass
endpackage
class unit_holder;
  {GROUP.format(name="cg")}
  function new(); cg = new; endfunction
endclass
module top;
  class local_holder;
    {GROUP.format(name="cg")}
    function new(); cg = new; endfunction
  endclass
  {GROUP.format(name="module_cg")}
  p::holder h;
  p::outer::inner i;
  p::param #(3) q3;
  p::param #(4) q4;
  p::derived d;
  p::pkg_cg pc;
  unit_holder u;
  local_holder l;
  module_cg m;
  initial begin
    h = new;
    i = new;
    q3 = new;
    q4 = new;
    d = new;
    pc = new;
    u = new;
    l = new;
    m = new;
    $display("constructed");
  end
endmodule
'''

EXPECTED = sorted([
    'p::pkg_cg',
    'top.module_cg',
    'p::holder::first_cg',
    'p::holder::second_cg',
    'p::outer::inner::cg',
    'p::param#(3)::cg',
    'p::param#(4)::cg',
    'p::base::base_cg',
    'p::derived::derived_cg',
    'unit_holder::cg',
    'top.local_holder::cg',
])


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--kirimasim', type=Path, required=True)
    args = parser.parse_args()
    failed = 0
    with tempfile.TemporaryDirectory(prefix='coverage types ') as tmp:
        work = Path(tmp)
        (work/'types.sv').write_text(DESIGN)
        for tier in ('vm', 'native'):
            result = subprocess.run([str(args.kirimasim.resolve()), '--top=top', f'--tier={tier}',
                                     '--coverage=types.json', 'types.sv'], cwd=work,
                                    capture_output=True, text=True, timeout=120)
            diagnostics = [s for s in result.stderr.splitlines()
                           if not s.startswith('kirimasim: info:')]
            if result.returncode != 0 or result.stdout != 'constructed\n' or diagnostics:
                print(f'{tier}: exit {result.returncode}, {result.stdout!r}, {diagnostics!r}')
                failed += 1
                continue
            got = sorted(i['type'] for i in json.loads((work/'types.json').read_text())['instances'])
            if got != EXPECTED:
                print(f'{tier}: types {got}, expected {EXPECTED}')
                failed += 1
    print(f'coverage types: {2 - failed}/2 tiers named every covergroup')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
