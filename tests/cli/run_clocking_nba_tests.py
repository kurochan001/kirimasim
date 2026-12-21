#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""14.15: clockvar select indices survive the issuer of an event-controlled NBA."""

import argparse
import itertools
from pathlib import Path
import re
import subprocess
import tempfile


def lane(n, edge, direction, select, place):
    high = int(edge == 'negedge')
    base = 66 if '-:' in select else 65
    capture = f'q <= @({edge} cb.bus[i{select}]) 1;'
    issue = {'initial': capture, 'fork': f'fork begin {capture} end join',
             'task': 'post();', 'automatic': 'post();'}[place]
    task = ''
    if place in ('task', 'automatic'):
        lifetime = 'automatic' if place == 'automatic' else 'static'
        task = f'task {lifetime} post(); {capture} endtask'
    return f"""module lane{n};
  bit clk, q;
  logic [66:0] bus = '{high};
  logic [128:0] i = {base};
  clocking cb @(posedge clk);
    {direction} bus;
  endclocking
  {task}
  initial begin
    #1 clk = 1;
    #1 clk = 0;
    {issue}
    i = {base - 65}; bus[0] = {1 - high};
    #1 clk = 1;
    #1 if (q) $fatal(1,"lane {n}: live index");
    clk = 0; bus[65] = {1 - high};
    #1 clk = 1;
    #1 if (!q) $fatal(1,"lane {n}: missing update");
  end
endmodule
"""


def matrix():
    cases = list(itertools.product(('posedge', 'negedge', 'edge', ''), ('input', 'inout'),
                                   ('', ' +: 2', ' -: 2'),
                                   ('initial', 'fork', 'task', 'automatic')))
    modules = ''.join(lane(i, *case) for i, case in enumerate(cases))
    instances = ''.join(f'  lane{i} u{i}();\n' for i in range(len(cases)))
    return modules + 'module top;\n' + instances + '  initial #8 $display("done");\nendmodule\n'


# Two calls at registration, none for a skipped control or later event.
# A clocked NBA snapshots its index. The ordinary vector read stays live.
PENDING = """module top;
    bit clk, enable, early, watched, mixed, late, normal, skip0, skipx;
    logic [65:0] data = 0;
    int idx=65, calls;
    event named;
    function automatic int choose();
        ++calls;
        return idx;
    endfunction
    clocking cb @(posedge clk);
        input #1step data;
    endclocking
    task automatic pending;
        watched <= repeat(2) @(posedge cb.data[choose()] iff enable) 1;
        mixed <= @(posedge cb.data[choose()] or named) 1;
        early <= @(posedge cb.data[idx]) 1;
        skip0 <= repeat(0) @(posedge cb.data[choose()]) 1;
        skipx <= repeat(2'bxx) @(posedge cb.data[choose()]) 1;
    endtask
    task automatic sample(input logic [65:0] v);
        data = v;
        #1 clk=1;
        #1 clk=0;
        $display("%0d %b%b%b%b %b %b%b", calls, early, watched, mixed, late, normal, skip0, skipx);
    endtask
    initial begin
        sample(0);
        pending();
        idx=0;
        late <= @(posedge cb.data[idx]) 1;
        normal <= @(posedge data[idx]) 1;
        idx=2;
        sample(1);
        sample(4);
        sample(66'b1 << 65);
        enable=1;
        sample(0);
        sample(66'b1 << 65);
        sample(0);
        sample(66'b1 << 65);
    end
endmodule
"""
TRACE = """0 0000 0 00
2 0001 0 11
2 0001 1 11
2 1011 1 11
2 1011 1 11
2 1011 1 11
2 1011 1 11
2 1111 1 11
"""


# X/Z become zero in two states. A nonzero top word still disqualifies
# the wide index when its low bits alone would have selected bit 65.
INDICES = """module top;
  bit clk, high, xbit, zbit, wide, compound;
  logic [65:0] bus = 0;
  logic [128:0] ix=129'bx, iz=129'bz, ih = (129'b1 << 120) | 65;
  int a, b=65;
  clocking cb @(posedge clk); input #1step bus; endclocking
  initial begin
    #1 clk=1;
    #1 clk=0;
    high <= @(posedge cb.bus[b]) 1;
    xbit <= @(posedge cb.bus[ix]) 1;
    zbit <= @(posedge cb.bus[iz]) 1;
    wide <= @(posedge cb.bus[ih]) 1;
    compound <= @(posedge (cb.bus[a] && cb.bus[b])) 1;
    ix=1; iz=1; ih=1; b=1; a=1;
    bus = 2;
    #1 clk=1;
    #1 clk=0;
    $display("%b%b%b%b%b",high,xbit,zbit,wide,compound);
    bus = 1;
    #1 clk=1;
    #1 clk=0;
    $display("%b%b%b%b%b",high,xbit,zbit,wide,compound);
    bus[65]=1;
    #1 clk=1;
    #1 $display("%b%b%b%b%b",high,xbit,zbit,wide,compound);
  end
endmodule
"""


# A select inside a captured index is already evaluated by that
# index. Counting calls detects a second traversal of the inner select.
NESTED = """module top;
  bit clk, direct, detached;
  logic [1:0] bus = 0, address = 0;
  int calls;
  function automatic int pick();
    calls++;
    return 0;
  endfunction
  clocking cb @(posedge clk);
    input #1step bus, address;
  endclocking
  initial begin
    #1 clk = 1;
    #1 clk = 0;
    detached <= @(posedge cb.bus[cb.address[pick()]]) 1;
    fork
      begin
        @(posedge cb.bus[cb.address[pick()]]) direct = 1;
      end
    join_none
    #1 address = 1; bus = 2;
    #1 clk = 1;
    #1 $display("%0d %b%b", calls, direct, detached);
    clk = 0; bus = 1;
    #1 clk = 1;
    #1 $display("%0d %b%b", calls, direct, detached);
  end
endmodule
"""


def run(exe, work, *args, expected=0):
    res = subprocess.run([exe, '--cache-dir=cache', *args], cwd=work, capture_output=True,
                         text=True, timeout=120)
    assert res.returncode == expected, (args, res.returncode, res.stderr[:800])
    return res.stdout


def check(exe, work):
    src, model = work / 'top.sv', work / 'top.sir'
    for name, design in [('matrix', matrix()), ('pending', PENDING), ('indices', INDICES),
                         ('nested', NESTED)]:
        src.write_text(design, encoding='utf-8')
        saved = run(exe, work, '--dump-sir=1', src.name)
        model.write_text(saved, encoding='utf-8')
        for route in (src.name, '--load-sir=top.sir'):
            if route.startswith('--load'):
                src.unlink()
            for state in (2, 4):
                want = {'matrix': 'done\n', 'pending': TRACE, 'nested': '2 00\n2 11\n',
                        'indices': ('00000\n01100\n11101\n' if state == 2
                                    else '00000\n00000\n10001\n')}[name]
                for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                    got = run(exe, work, f'--state={state}', tier, route)
                    assert got == want, (name, route, state, tier, got, want)
        watch = r'(nbaWatchEvent\{[^{}]*?indices=)\[[0-9,]+\]'
        for wrong in ('[]', '[4000000000]'):
            invalid, count = re.subn(watch, r'\g<1>' + wrong, saved, count=1)
            assert count == 1
            model.write_text(invalid, encoding='utf-8')
            run(exe, work, '--load-sir=top.sir', expected=2)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check(args.kirimasim.resolve(), Path(tmp))
    print('Clocking indices stayed bound across pending and skipped NBA controls')


if __name__ == '__main__':
    main()
