#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""P12 M4. Compare the source probes with the independent input-flip model."""

import argparse
from collections import Counter, defaultdict
from itertools import product
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
from gen_expression_coverage_matrix import classify, number, trees

COVER = '--code-coverage=expression'
OUT = '--coverage=code.json'
SAVE = '--dump-sir=1'
LOAD = '--load-sir=model.sir'
NAMES = dict(T='true', F='false', t='true-masked', f='false-masked', x='unknown', s='skipped')


def run(exe, work, *args, status=0):
    p = subprocess.run([exe, *args], cwd=work, capture_output=True, timeout=90)
    assert p.returncode == status, (args, p.returncode, p.stdout[-200:], p.stderr[-1500:])
    return p.stdout


def code(work):
    result = json.loads((work / 'code.json').read_bytes())['code']
    assert result['definitions'] == 'code-3'
    return result


def counts(data):
    hits = defaultdict(Counter)
    for p in data['points']:
        if p['kind'] == 'expression':
            hits[p['source'][1]][p['arm']] += p['count']
    return dict(hits)


def expected(tree, inputs):
    return Counter(f'{NAMES[arm]}@{i}' for sample in inputs
                   for i, arm in enumerate(classify(tree, sample)))


def render(tree):
    if isinstance(tree, int):
        return 'abc'[tree]
    op = tree[0]
    if op == '!':
        return f'!({render(tree[1])})'
    symbol = {'&': '&&', '|': '||', '>': '->', '=': '<->'}[op]
    return f'({render(tree[1])} {symbol} {render(tree[2])})'


def check_trees(exe, work):
    # Each statement has exactly one tree. Feed all 4**n samples in a
    # loop so that a collapsed x/z or a counted short-circuit arm shows.
    for n in (2, 3):
        shapes = [number(t, iter(range(n))) for t in trees(n)]
        inputs = list(product('01xz', repeat=n))
        for start in range(0, len(shapes), 64):
            lines = ['module m;', 'logic a,b,c,r;', 'initial begin',
                     f'for (int i = 0; i < {len(inputs)}; i++) begin']
            for j, name in enumerate('abc'[:n]):
                lines.append(f'case (i[{2*j}+:2])')
                for k, value in enumerate('01xz'):
                    lines.append(f"  {k}: {name} = 1'b{value};")
                lines.append('endcase')
            wanted = {}
            for tree in shapes[start:start+64]:
                lines.append(f'r = {render(tree)};')
                wanted[len(lines)] = expected(tree, inputs)
            lines.extend(['end', 'end', 'endmodule', ''])
            (work / 'trees.sv').write_text('\n'.join(lines))
            run(exe, work, COVER, OUT, '--tier=vm', 'trees.sv')
            data = code(work)
            assert not data['unmeasured'], data['unmeasured'][:3]
            got = counts(data)
            assert wanted.keys() == got.keys(), (wanted.keys(), got.keys())
            for line, want in wanted.items():
                assert got[line] == want, (lines[line-1], got[line], want)


def check_effects(exe, work):
    source = """module top;
    logic a,b,c;
    int calls;
    function automatic logic read_b(); calls++; return b; endfunction
    function automatic logic read_c(); calls++; return c; endfunction
    task automatic sample(input logic x, y, z);
        logic r;
        a=x; b=y; c=z;
        r = a && (read_b() || read_c());
        r = a && (b || c);
        r = a ? (b && c) : (b || c);
    endtask
    initial begin
        sample(0,0,1); sample(1,1,0); sample(1,0,1); sample('x,0,0);
        $display("calls=%0d", calls);
    end
endmodule
"""
    (work / 'effects.sv').write_text(source)
    samples = ['001', '110', '101', 'x00']
    want = expected(('&', 0, ('|', 1, 2)), samples)
    saved = run(exe, work, COVER, SAVE, 'effects.sv')
    (work / 'model.sir').write_bytes(saved)
    for design in ('effects.sv', LOAD):
        assert run(exe, work, COVER, OUT, '--tier=vm', design) == b'calls=5\n'
        hits = counts(code(work))
        assert hits[9] == hits[10] == want, hits
        assert hits[11] == (expected(('&', 0, 1), ['10', '01', '00']) +
                            expected(('|', 0, 1), ['01', '00'])), hits


def check_tiers(exe, work):
    # The two dependent always_comb assignments form a fused region.
    # A 65-term chain exercises three packed state words.
    chain = ' && '.join(['a'] * 65)
    source = """module top;
    bit a, b;
    bit x, y, z;
    always_comb x = a && b;
    always_comb y = x || b;
    always_comb z = CHAIN;
    initial begin
        #1 a=1; #1 b=1; #1 a=0; #1 $display("%b%b", y,z);
    end
endmodule
""".replace('CHAIN', chain)
    (work / 'tiers.sv').write_text(source)
    kinds = '--code-coverage=expression,branch,line'
    # Toggling an intermediate slot is an observer, so exercise the
    # fallback separately from the schedule with actual fused calls.
    run(exe, work, '--code-coverage=expression,toggle,branch,line', OUT, '--tier-check',
        '--cache-dir=tier-cache', 'tiers.sv')
    assert code(work)['kinds'] == ['line', 'branch', 'toggle', 'expression']
    plain = run(exe, work, SAVE, 'tiers.sv')
    assert b'codeExpressions=' not in plain and b'code.expr' not in plain
    saved = run(exe, work, kinds, SAVE, 'tiers.sv')
    assert b'codeExpressions=' in saved and b'code.expr' in saved
    (work / 'model.sir').write_bytes(saved)
    for state in ('--state=2', '--state=4'):
        for schedule in ('--enable-pass=islands', '--disable-pass=islands'):
            opts = [state, schedule, '--cache-dir=tier-cache', '--report-tier=tier.jsonl',
                    '--report-fusion=fusion.json']
            shown = run(exe, work, *opts, '--tier=vm', 'tiers.sv')
            assert shown == b'10\n', shown
            opts += [kinds, OUT]
            assert run(exe, work, *opts, '--tier=vm', 'tiers.sv') == shown
            reference = (work / 'code.json').read_bytes()
            data = code(work)
            assert data['kinds'] == ['line', 'branch', 'expression']
            hits = counts(data)
            assert hits[4] == expected(('&', 0, 1), ['00', '10', '11', '01']), hits[4]
            # Only changes to a trigger the chain after initial settlement.
            assert hits[6]['skipped@64'] == 2 and hits[6]['true@64'] == 1
            for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                for design in ('tiers.sv', LOAD):
                    assert run(exe, work, *opts, tier, design) == shown
                    assert (work / 'code.json').read_bytes() == reference, (opts, tier, design)
                    if tier == '--tier=vm' or schedule == '--disable-pass=islands':
                        continue
                    calls = [json.loads(s) for s in (work / 'tier.jsonl').read_text().splitlines()]
                    key = 'native_calls' if tier == '--tier=native' else 'check_native_calls'
                    assert sum(r[key] for r in calls) > 0, calls
                    regions = json.loads((work / 'fusion.json').read_bytes())['regions']
                    assert sum(r['fused_member_evals'] for r in regions) > 0, regions
            if schedule == '--enable-pass=islands':
                assert run(exe, work, *opts, '--tier=native', '--sim-threads=2', LOAD) == shown
                assert (work / 'code.json').read_bytes() == reference


def check_widths(exe, work):
    for kind in ('logic', 'bit'):
        declarations, statements = [], []
        for i, width in enumerate((1, 2, 63, 64, 65, 129)):
            signed = 'signed' if i % 2 else 'unsigned'
            declarations.append(f'  {kind} {signed} [{width-1}:0] a{i};')
            statements.extend([f"    a{i} = 'x; a{i}[{width-1}] = 1;",
                               f'    r = a{i} && b;'])
        lines = ['module top;', *declarations, '  bit b,r;', '  initial begin b=1;',
                 *statements, '  end', 'endmodule', '']
        (work / 'widths.sv').write_text('\n'.join(lines))
        run(exe, work, COVER, OUT, 'widths.sv')
        data = code(work)
        assert len(data['points']) == 6 * (10 if kind == 'logic' else 9)
        assert list(counts(data).values()) == [expected(('&', 0, 1), ['11'])] * 6

    (work / 'types.sv').write_text("""module t;
  typedef struct packed { logic a; logic b; } pair_t;
  class C; endclass
  C handle_;
  real x;
  pair_t s;
  bit b; logic r;
  initial begin
    x = -0.25;
    s = 2'b1x; b = 1;
    r = s && b;
    r = x && b;
    r = !handle_ && b;
    handle_ = new;
    r = !handle_ && b;
    $display("result %b", r);
  end
endmodule
""")
    assert run(exe, work, COVER, OUT, 'types.sv') == b'result 0\n'
    hits = counts(code(work))
    assert hits[11] == hits[12] == expected(('&', 0, 1), ['11'])
    assert hits[13] == expected(('&', ('!', 0), 1), ['01'])
    assert hits[15] == expected(('&', ('!', 0), 1), ['11'])


def check_contexts(exe, work):
    (work / 'instances.sv').write_text("""package pkg;
  function automatic bit both(bit a,b); return a && b; endfunction
  class C;
    function bit any(bit a,b); return a || b; endfunction
  endclass
endpackage
module child #(parameter bit P=0)(input bit a,b);
  wire w = a && P;
  if (P) initial $display("child %b", a && b);
endmodule
module top;
  bit a=1,b=0;
  bit init = a || b;
  wire w = a && b;
  wire y; assign y = a || b;
  child #(1) u(a || b,b); child #(0) v(a && b,a);
  initial begin
    automatic bit c = a && b;
    #1;
    wait (a || b) c = a || b;
    unique0 if (a || b) c=1; else if (a && b) c=0;
    unique0 case (a)
      (a || b): c=1;
      (a && b): c=0;
    endcase
    if (1 && 0) c=1;
    $display("bits %d", $bits(a && b));
    $display("p %d", pkg::both(a,b));
  end
  always @(a || b) begin end
endmodule
""")
    run(exe, work, COVER, OUT, 'instances.sv')
    data = code(work)
    hits = counts(data)
    assert set(hits) == {8, 9, 13, 14, 15, 16, 18, 20, 21, 23, 24}, hits
    yes = expected(('|', 0, 1), ['10'])
    no = expected(('&', 0, 1), ['10'])
    assert hits[13] == hits[15] == hits[20] == hits[21] == hits[23] == yes
    assert hits[14] == hits[18] == hits[9] == no
    assert hits[16] == yes + no
    # The second condition and case item run only for the uniqueness check.
    assert not +hits[24] and hits[8] == Counter({'true@0': 1, 'false@0': 1})
    assert sorted((p['instance'], p['source'][1], p['arm'], p['reason'])
                  for p in data['unmeasured']) == [
        ('', 2, '', 'no-instance'), ('', 4, '', 'no-instance'),
        ('top', 20, '', 'timing-control'), ('top', 26, '', 'constant-folded'),
        ('top', 30, '', 'timing-control'), ('top.u', 8, '1', 'constant'),
        ('top.v', 8, '1', 'constant')]
    for name, lines in [('top.u', {8, 9}), ('top.v', {8})]:
        run(exe, work, COVER, OUT, '--coverage-scope=' + name, 'instances.sv')
        data = code(work)
        assert set(counts(data)) == lines
        assert all(p['instance'] == name for p in data['points'] + data['unmeasured'])


def check_containers(exe, work):
    (work / 'containers.sv').write_text("""interface link(input bit a,b);
  logic y;
  always_comb y = a && b;
endinterface
module top;
  bit a,b,clk,y;
  link bus(a,b);
  class c; rand bit x,y; constraint t { x || y; } endclass
  covergroup cg; coverpoint (a || b); endgroup
  function automatic bit both(bit x,y);
    return x && y;
  endfunction
  always_ff @(posedge clk) y <= a && b;
  assert property (@(posedge clk) a || b);
  initial begin
    a=1; b=0;
    assert (a || b);
    assert #0 (a || b);
    fork $display("both %b", both(a,b) || b); join
    for (int i=0; a && i<1; i++) clk=1;
    #1;
    $display("done %b", y);
  end
endmodule
""")
    shown = run(exe, work, COVER, OUT, 'containers.sv')
    assert shown == b'both 0\ndone 0\n', shown
    data = code(work)
    assert not data['unmeasured'], data['unmeasured']
    # No rows from the constraint, coverpoint or concurrent assertion.
    hits = counts(data)
    assert set(hits) == {3, 11, 13, 17, 18, 19, 20}, hits
    assert hits[11] == hits[13] == expected(('&', 0, 1), ['10'])
    assert hits[17] == hits[18] == expected(('|', 0, 1), ['10'])
    assert hits[19] == expected(('|', 0, 1), ['00'])
    assert hits[20] == expected(('&', 0, 1), ['11', '10'])
    assert hits[3]['false@1'] == 1


def check_shadow(exe, work):
    # Change only the generated model. The count and index can both
    # agree while a term differs, including during fused replay.
    source = """module top;
  bit a, x, y;
  always_comb x = a && a;
  always_comb y = x || a;
  initial begin #1 a=1; #1 $display("%b",y); end
endmodule
"""
    (work / 'shadow.sv').write_text(source)
    probe = 'coverage->expr(ctx,0u,states)'
    for site, change in [('plain', 'flip'), ('fused', 'flip'), ('fused', 'drop'),
                         ('plain', 'double'), ('plain', 'version')]:
        compiler = work / f'compiler-{site}-{change}'
        before = probe
        after = {'flip': f'(states[0]^=1ULL,{probe})', 'drop': 'KIRIMA_DONE',
                 'double': f'({probe},{probe})', 'version': 'KIRIMA_CODE_COVERAGE_VERSION'}[change]
        if change == 'version':
            before = 'KIRIMA_CODE_COVERAGE_EXPR_VERSION},'
            after += '},'
        compiler.write_text(f"#!{sys.executable}\n" + f"""
import os, sys
from pathlib import Path
for arg in sys.argv[1:]:
    if arg.endswith('model.cpp'):
        path = Path(arg)
        pieces = list(path.read_text().partition('static void fused_member0'))
        assert pieces[1]
        i = {2 if site == 'fused' or change == 'version' else 0}
        assert pieces[i].count({before!r}) == 1
        pieces[i] = pieces[i].replace({before!r}, {after!r})
        path.write_text(''.join(pieces))
os.execvp('c++', ['c++', *sys.argv[1:]])
""")
        compiler.chmod(0o700)
        args = [exe, COVER, OUT, '--tier-check', '--state=2', f'--cxx={compiler}',
                f'--cache-dir=cache-{site}-{change}', 'shadow.sv']
        p = subprocess.run(args, cwd=work, capture_output=True, timeout=90)
        if change == 'version':
            assert p.returncode == 2 and b'coverage service mismatch' in p.stderr, p.stderr
        else:
            assert p.returncode == 3 and b'code hit mismatch in process' in p.stderr, p.stderr
            if change == 'flip':
                assert b'expression term states differ at index 0' in p.stderr, p.stderr


def check_merge(exe, work):
    # Split the same stimulus between two runs, then compare with a
    # run containing both parts. No statement outside the loop is probed.
    (work / 'merge.sv').write_text("""module top;
  bit a,b,x;
  initial begin
    for (int i = 0; i < 2; i++) begin
      if ((i == 0) & $test$plusargs("second")) continue;
      if ((i == 1) & $test$plusargs("first")) continue;
      a=i; b=1;
      x=a && b;
    end
  end
endmodule
""")
    for label in ('first', 'second', 'both'):
        run(exe, work, COVER, f'--coverage={label}.json', 'merge.sv', '+' + label)
    def merge():
        subprocess.run([sys.executable, ROOT / 'tools/merge_coverage.py', '-o', 'sum.json',
                        'first.json', 'second.json'], cwd=work, check=True, timeout=30)
        return json.loads((work / 'sum.json').read_text())['code']
    assert merge() == json.loads((work / 'both.json').read_text())['code']
    huge = json.loads((work / 'first.json').read_text())
    for row in huge['code']['points']:
        row['count'] = (1 << 64) - 1
    (work / 'first.json').write_text(json.dumps(huge))
    assert merge() == huge['code']


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    exe = parser.parse_args().kirimasim.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        check_effects(exe, work)
        check_trees(exe, work)
        check_tiers(exe, work)
        check_widths(exe, work)
        check_contexts(exe, work)
        check_containers(exe, work)
        check_merge(exe, work)
        check_shadow(exe, work)
    print('expression coverage: source probes match the input-flip model')


if __name__ == '__main__':
    main()
