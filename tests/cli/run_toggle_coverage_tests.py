#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""P12 M3. Count adjacent settled bit samples, independent of execution tier."""

import argparse
from copy import deepcopy
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]


TOGGLE = '--code-coverage=toggle'
SAVE = '--dump-sir=1'
LOAD = '--load-sir=model.sir'
OUT = '--coverage=coverage.json'


def run(exe, work, *args, status=0):
    proc = subprocess.run([exe, *args], cwd=work, capture_output=True, timeout=90)
    assert proc.returncode == status, (args, proc.returncode, proc.stderr[-1500:])
    return proc.stdout


def coverage(work):
    return json.loads((work / 'coverage.json').read_bytes())['code']


def check_bits(rows, width, rise, fall):
    assert len(rows) == 2 * width, rows[:3]
    for offset in range(width):
        for k, (direction, count) in enumerate((('rise', rise), ('fall', fall))):
            row = rows[2 * offset + k]
            assert row['kind'] == 'toggle'
            assert row['arm'] == f'{direction}@{offset}' and row['count'] == count, row


def check_widths(exe, work):
    widths = [1, 63, 64, 65, 129]
    for ascending in (False, True):
        decls, names = [], []
        for i, width in enumerate(widths):
            bounds = f'0:{width - 1}' if ascending else f'{width - 1}:0'
            names.append(f's{i}')
            decls.append(f'  logic [{bounds}] {names[-1]};')
        lines = ['module m;', *decls, '  initial begin']
        for value in (0, 1, 0):
            lines.extend(f"    {name} = '{value};" for name in names)
            lines.append('    #1;')
        lines.extend(['  end', 'endmodule', ''])
        (work / 'm.sv').write_text('\n'.join(lines))
        for state in ('--state=2', '--state=4'):
            run(exe, work, state, OUT, TOGGLE, 'm.sv')
            code = coverage(work)
            assert code['kinds'] == ['toggle'] and code['definitions'] == 'code-2'
            assert len(code['points']) == 2 * sum(widths)
            for i, width in enumerate(widths):
                selected = [p for p in code['points'] if p['source'][1] == i + 2]
                check_bits(selected, width, 1, 1)


def check_samples(exe, work):
    # The last change to q precedes $finish in the same, incomplete slot.
    source = """module m;
  logic q;
  bit glitch;
  logic via_nba;
  bit last;
  initial begin
    q=0; glitch=0; via_nba=0; last=0;
    #1 q=1; glitch=1; glitch=0; via_nba<=1;
    #1 q=1; via_nba<=0;
    #1 q='x;
    #1 q=0;
    #1 q='z;
    #1 q=1;
    #1 q=0;
    #1 q=1;
    #1 q=0; $finish;
  end
  initial @(posedge glitch) $display("edge");
  final last=1;
endmodule
"""
    (work / 'm.sv').write_text(source)
    assert run(exe, work, '--state=4', OUT, TOGGLE, 'm.sv') == b'edge\n'
    points = coverage(work)['points']
    for line, (rise, fall) in enumerate(((2, 1), (0, 0), (1, 1), (0, 0)), 2):
        check_bits([p for p in points if p['source'][1] == line], 1, rise, fall)


def check_tiers(exe, work):
    # Both port declarations have points even when the two nets share storage.
    source = """module leaf(input wire i, output wire o);
  wire inner;
  assign inner = i;
  assign o = inner;
endmodule
module top;
  bit d;
  wire x;
  wire y;
  assign x = d;
  leaf u(x,y);
  initial begin
    d=0; #1 d=1; #1 d=0; #1 $display("value=%b",y);
  end
endmodule
"""
    (work / 'src.sv').write_text(source)
    plain = run(exe, work, SAVE, 'src.sv')
    assert b'codeToggles=' not in plain and b'codePoints=' not in plain
    baseline = run(exe, work, '--stats=json', 'src.sv')
    saved = run(exe, work, TOGGLE, SAVE, 'src.sv')
    assert saved != plain and b'codeToggles=' in saved and b'code.hit' not in saved
    (work / 'model.sir').write_bytes(saved)
    cache = '--cache-dir=cache'
    for state in ('--state=2', '--state=4'):
        for schedule in ('--enable-pass=islands', '--disable-pass=islands'):
            args = [state, schedule, cache, OUT, TOGGLE]
            out = run(exe, work, *args, '--tier=vm', 'src.sv')
            reference = (work / 'coverage.json').read_bytes()
            assert out == b'value=0\n', out
            rows = coverage(work)['points']
            assert len(rows) == 12, rows
            for start in range(0, len(rows), 2):
                check_bits(rows[start:start + 2], 1, 1, 1)
            for mode in ('--tier=vm', '--tier=native', '--tier-check'):
                for design in (LOAD, 'src.sv'):
                    assert run(exe, work, *args, mode, design) == out
                    assert (work / 'coverage.json').read_bytes() == reference, (args, mode, design)
    run(exe, work, TOGGLE, OUT, '--coverage-scope=top.u', 'src.sv')
    scoped = coverage(work)
    assert scoped['scopes'] == ['top.u']
    assert len(scoped['points']) == 6 and all(p['instance'] == 'top.u' for p in scoped['points'])
    run(exe, work, '--code-coverage=toggle,branch,line', OUT, cache, '--tier-check', 'src.sv')
    assert coverage(work)['kinds'] == ['line', 'branch', 'toggle']
    assert run(exe, work, SAVE, 'src.sv') == plain
    assert run(exe, work, '--stats=json', 'src.sv') == baseline
    run(exe, work, OUT, LOAD, status=2)
    run(exe, work, '--code-coverage=line', OUT, LOAD, status=2)
    run(exe, work, TOGGLE, OUT, '--coverage-scope=top.u', LOAD, status=2)
    for kinds in ('toggle,', ',toggle', 'toggle,toggle', 'line,toggle,line', 'TOGGLE'):
        run(exe, work, OUT, '--code-coverage=' + kinds, 'src.sv', status=2)


def check_resolved_ports(exe, work):
    # In four states the resolved low bit is 0, 1, X, 0, 1, 0. The
    # unpacked port has reversed bounds and a view of the same storage.
    (work / 'ports.sv').write_text("""module load(input wire [0:1] bus, input wire words[2:3]);
endmodule
module top;
  logic [1:0] left, right;
  wire [1:0] bus;
  wire words[0:1];
  assign bus=left;
  assign bus=right;
  assign words[0]=bus[0];
  assign words[1]=bus[1];
  load u(bus,words);
  initial begin
    left=0; right='z;
    #1 left=1;
    #1 right=0;
    #1 left=0;
    #1 left=1; right=1;
    #1 left=0; right=0;
    #1;
  end
endmodule
""")
    saved = run(exe, work, TOGGLE, SAVE, 'ports.sv')
    assert re.search(rb'viewOf=\d+;', saved)
    (work / 'model.sir').write_bytes(saved)
    for state, rises in (('--state=4', 2), ('--state=2', 1)):
        for design in ('ports.sv', LOAD):
            run(exe, work, state, OUT, TOGGLE, design)
            code = coverage(work)
            for scope, line in (('top', 5), ('top.u', 1)):
                rows = [r for r in code['points']
                        if r['instance'] == scope and r['source'][1] == line]
                assert [(p['arm'], p['count']) for p in rows] == [
                    ('rise@0', rises), ('fall@0', 1), ('rise@1', 0), ('fall@1', 0)]
            assert sorted((p['instance'], p['reason']) for p in code['unmeasured']) == [
                ('top', 'unpacked'), ('top.u', 'unpacked')]


def check_exclusions(exe, work):
    (work / 'decl.sv').write_text("""module top;
  real voltage;
  logic [7:0] memory [0:2];
  task automatic t;
    bit local_bit;
    local_bit = 1;
  endtask
  if (1) begin : active_block
    bit b;
    initial begin b=0; #1 b=1; #1 b=0; #1; end
  end
  if (0) begin : discarded
    bit omitted;
  end
  initial begin voltage=1.5; memory[0]=0; t(); end
endmodule
""")
    run(exe, work, TOGGLE, OUT, 'decl.sv')
    code = coverage(work)
    check_bits(code['points'], 1, 1, 1)
    reasons = sorted(p['reason'] for p in code['unmeasured'])
    assert reasons == ['automatic', 'non-integral', 'unpacked'], code
    assert all(p['arm'] == '' and 'count' not in p for p in code['unmeasured'])

    # Only the declared field and formal have source positions. Arguments
    # synthesized for implicit class methods are not declarations.
    (work / 'class.sv').write_text("""module top;
  class C;
    bit flag;
    function void f(bit x);
      flag=x;
    endfunction
  endclass
endmodule
""")
    run(exe, work, TOGGLE, OUT, 'class.sv')
    code = coverage(work)
    assert not code['points']
    assert [(p['source'][1], p['reason']) for p in code['unmeasured']] == [
        (3, 'no-instance'), (4, 'no-instance')]


def check_verification(exe, work):
    (work / 'verify.sv').write_text("""module m;
  bit a, b;
  initial begin a=0; b=1; #1 a=1; #1; end
endmodule
""")
    s = run(exe, work, SAVE, TOGGLE, 'verify.sv').decode()
    table = re.search(r'codeToggles=\[([^]]*)\];', s)
    assert table, s[-800:]
    one, two = table[1].split(',')
    assert 'first=0;' in one and 'first=2;' in two
    mutations = [
        s.replace(table[1], one),
        s.replace(table[1], two + ',' + one),
        s.replace(two, two.replace('first=2;', 'first=0;')),
        s.replace(one, re.sub(r'slot=\d+;', 'slot=4294967295;', one)),
        s.replace('rise@0', 'fall@0', 1),
        s.replace('fall@0', 'fall@00', 1),
        s.replace('kind="toggle";', 'kind="line";', 1),
        s.replace('first=2;', 'first=4294967295;', 1),
    ]
    for mutant in mutations:
        assert mutant != s
        (work / 'model.sir').write_text(mutant)
        run(exe, work, TOGGLE, OUT, LOAD, status=2)

    # Redirect the first line probe to a valid, but kernel-owned, row.
    selection = '--code-coverage=line,toggle'
    mixed = run(exe, work, SAVE, selection, 'verify.sv').decode()
    target = re.search(r'codeToggle\{slot=\d+;first=(\d+);', mixed)[1]
    mutant = mixed.replace('aWords=[0]', f'aWords=[{target}]', 1)
    assert mixed != mutant
    (work / 'model.sir').write_text(mutant)
    run(exe, work, selection, OUT, LOAD, status=2)


def check_cache(exe, work):
    # A plain module under the toggle cache key must fail validation.
    flags = ['--tier=native', '--state=2', '--cache-dir=stale', OUT, 'src.sv']
    run(exe, work, *flags)
    before = set((work / 'stale').rglob('model.so'))
    run(exe, work, TOGGLE, *flags)
    extra = set((work / 'stale').rglob('model.so')) - before
    assert len(before) == len(extra) == 1
    before.pop().replace(extra.pop())
    proc = subprocess.run([exe, TOGGLE, *flags], cwd=work, capture_output=True, timeout=90)
    assert proc.returncode == 2 and b'identity or layout mismatch' in proc.stderr, proc.stderr


def check_merge(exe, work):
    # ASSERTION_COVERAGE_SPEC "Toggle points": code-2 keeps the merge rules
    # of code points, so two runs of one design add point by point, in
    # either order, and rows a run excludes stay as they are.
    source = """module m;
  logic [1:0] q;
  int queue[$];
  real r;
  initial begin
    automatic int z = 0;
    q = 0;
    if ($test$plusargs("up")) #1 q = 2'b11;
    if ($test$plusargs("down")) begin #1 q = 2'b11; #1 q = 2'b01; end
  end
endmodule
"""
    (work / 'merge.sv').write_text(source)
    merge = [sys.executable, ROOT / 'tools' / 'merge_coverage.py', '-o', 'sum.json']
    for kinds in ('--code-coverage=toggle', '--code-coverage=toggle,line,branch'):
        docs = {}
        for name in ('up', 'down'):
            run(exe, work, kinds, f'--coverage={name}.json', 'merge.sv', f'+{name}')
            docs[name] = json.loads((work / f'{name}.json').read_bytes())
        code = docs['up']['code']
        assert code['definitions'] == 'code-2' and code['unmeasured'], code
        want = deepcopy(code)
        for row, other in zip(want['points'], docs['down']['code']['points']):
            row['count'] += other['count']
        assert want != code and want != docs['down']['code']
        for order in (('up.json', 'down.json'), ('down.json', 'up.json')):
            proc = subprocess.run([*merge, *order], cwd=work, capture_output=True, text=True)
            assert proc.returncode == 0, proc.stderr
            assert json.loads((work / 'sum.json').read_bytes())['code'] == want, order
        for change in ('arm', 'reason', 'version', 'kinds'):
            other = deepcopy(docs['down'])
            toggle = [r for r in other['code']['points'] + other['code']['unmeasured']
                      if r['kind'] == 'toggle']
            if change == 'arm':
                next(r for r in toggle if 'count' in r)['arm'] = 'rise@00'
            elif change == 'reason':
                next(r for r in toggle if 'reason' in r)['reason'] = 'loop'
            elif change == 'version':
                other['code']['definitions'] = 'code-1'
            else:
                other['code']['kinds'] = other['code']['kinds'] + ['toggle']
            (work / 'bad.json').write_text(json.dumps(other))
            proc = subprocess.run([*merge, 'up.json', 'bad.json'], cwd=work, capture_output=True,
                                  text=True)
            assert proc.returncode == 2 and 'coverage merge: ' in proc.stderr, (kinds, change)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--kirimasim', type=Path, required=True)
    exe = parser.parse_args().kirimasim.resolve()
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        for check in (check_widths, check_samples, check_tiers, check_resolved_ports,
                      check_exclusions, check_verification, check_cache, check_merge):
            check(exe, work)
            print(check.__name__, 'passed', flush=True)


if __name__ == '__main__':
    main()
