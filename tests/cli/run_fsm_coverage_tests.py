#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check the FSM catalog, completed-slot observations and replay (P12 M5)."""

import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
from gen_fsm_coverage_matrix import counts

FSM = '--code-coverage=fsm'
OUT = '--coverage=observed.json'
SAVE = '--dump-sir=1'
LOAD = '--load-sir=machine.sir'


def run(exe, wd, *args, status=0):
    p = subprocess.run([exe, *args], cwd=wd, capture_output=True, timeout=90)
    assert p.returncode == status, (args, p.returncode, p.stderr[-1100:])
    return p.stdout


def data(wd):
    code = json.loads((wd / 'observed.json').read_bytes())['code']
    assert code['definitions'] == 'code-4' and code['kinds'][-1] == 'fsm', code['kinds']
    return code


def check_rows(code, width, known, edges, samples, four=True, instance='top'):
    def bits(value):
        return value * width if isinstance(value, str) else format(value, f'0{width}b')
    states = [bits(v) for v in known]
    arcs = [(bits(a), bits(b)) for a, b in edges]
    want = counts(states, arcs, map(bits, samples))
    names = [f'state@{v}' for v in known]
    if len(known) < (1 << width):
        names.append('state@other')
    if four:
        names.append('state@unknown')
    names.extend(f'arc@{a}-{b}' for a, b in edges)
    names.append('arc@other')
    rows = [r for r in code['points'] if r['kind'] == 'fsm' and r['instance'] == instance]
    assert [r['arm'] for r in rows] == names, (names, rows)
    assert [r['ordinal'] for r in rows] == list(range(len(rows))), rows
    assert all(r['source'] == rows[0]['source'] for r in rows)
    assert [r['count'] for r in rows] == [want[n] for n in names], (want, rows)


def check_recognition(exe, wd):
    (wd / 'refuse.sv').write_text("""module top;
    typedef enum logic [1:0] {A,B,C} state_t;
    bit clk,go;
    state_t rows[2];
    state_t mixed;
    logic [2:0] partial;
    logic [2:0] computed;
    state_t no_self;
    state_t same;
    logic [1:0] bit_sel;
    int counter;
    bit r1,r2;
    initial begin
        mixed=A;
        #1 clk=1;
    end
    always @(posedge clk) begin
      if (rows[0]==A) rows[0]<=B; else rows[0]<=C;
      if (mixed==A) mixed<=B; else mixed<=A;
      case(partial) 0:partial[0]<=1; default:partial<=0; endcase
      case(computed) 0:computed<=1; default:computed<=computed+1; endcase
      if (go) no_self<=A; else no_self<=B;
      if (same==A) same<=B; else same<=B;
      case(bit_sel[1]) 0:bit_sel<=1; default:bit_sel<=0; endcase
      counter<=counter+1;
      r1<=r2; r2<=r1;
    end
endmodule
""")
    run(exe, wd, FSM, OUT, 'refuse.sv')
    code = data(wd)
    assert not code['points']
    # No rows for the counter or the pair of one-bit pipeline registers.
    assert [(r['source'][1], r['arm'], r['reason']) for r in code['unmeasured']] == [
        (4, '', 'array'), (5, '', 'mixed'), (6, '', 'partial'), (7, '', 'computed'),
        (8, '', 'no-self'), (9, '', 'one-value'), (10, '', 'array')]

    (wd / 'async.sv').write_text("""module top;
  typedef enum {IDLE,GO,DONE} mode;
  mode q;
  bit clk, rst;
  always @(posedge clk or negedge rst)
    if (!rst) q<=IDLE;
    else if (q==IDLE) q<=GO;
    else q<=(q==GO ? DONE : IDLE);
  initial begin
    #1 clk=1; #1 clk=0; rst=1;
    repeat(3) begin #1 clk=1; #1 clk=0; end
  end
endmodule
""")
    run(exe, wd, FSM, OUT, 'async.sv')
    check_rows(data(wd), 32, [0, 1, 2],
               [(a, b) for a in range(3) for b in range(3) if a != b],
               [0, 0, 1, 2, 0], four=False)

    for case in ('case (q)', 'case (q) inside', 'casez (q)', 'casex (q)',
                 'priority case (q)', 'unique case (q)'):
        source = """module top;
    parameter logic [64:0] START=0, READY=65'h1_0000000000000002;
    bit clk;
    logic [64:0] q;
    always @(posedge clk) begin
        case (q)
            START: q<=READY;
            default: q<=START;
        endcase
    end
    initial begin
        repeat(4) begin #1 clk=1; #1 clk=0; end
        $display("q=%0h", q);
    end
endmodule
""".replace('case (q)', case)
        (wd / 'case.sv').write_text(source)
        high = (1 << 64) + 2
        for state in (2, 4):
            run(exe, wd, FSM, OUT, f'--state={state}', 'case.sv')
            if state == 2:
                samples = [0, high, 0, high, 0]
            elif case.startswith(('casez ', 'casex ')):
                samples = ['x', high, 0, high, 0] if case.startswith('casex ') else ['x', 0, high, 0, high]
            else:
                samples = ['x', 0, high, 0, high]
            check_rows(data(wd), 65, [0, high], [(0, high), (high, 0)], samples)


def check_nested_cases(exe, wd):
    # B's low word is less than A. The inner default can be reached
    # syntactically from all named states except A.
    source = """module top;
  bit clk;
  typedef enum logic[64:0] {A=3,B=65'h1_0000000000000002,C=5,D=12} states;
  states q = A;
  always @(posedge clk)
    case (q)
      A, C: case (q)
        A: q<=B;
        default: q<=A;
      endcase
      B: q<=C;
      default: q<=states'('x);
    endcase
  initial repeat (4) begin #1 clk=1; #1 clk=0; end
endmodule
"""
    high = (1 << 64) + 2
    for initial, samples in [('A', [3, high, 5, 3, high]), ('D', [12, 'x', 'x'])]:
        (wd / 'nested.sv').write_text(source.replace('q = A', 'q = ' + initial))
        run(exe, wd, OUT, FSM, 'nested.sv')
        check_rows(data(wd), 65, [3, 5, 12, high],
                   [(3, high), (5, 3), (12, 3), (high, 3), (high, 5)], samples)


def check_instances(exe, wd):
    (wd / 'instances.sv').write_text("""interface link(input bit clk);
  logic q;
  always @(posedge clk) case(q) 0:q<=1; default:q<=0; endcase
endinterface
module lane #(parameter bit ENABLE=1, parameter int HIGH=3) (input bit clk);
  if (ENABLE) begin: body
    bit [2:0] q;
    always_ff @(posedge clk)
      case (q) 0:q<=HIGH; default:q<=0; endcase
  end
endmodule
module top;
  bit clk;
  link iface(clk);
  lane a[1:0](clk);
  lane #(.HIGH(5)) b(clk);
  lane #(.ENABLE(0)) off(clk);
  initial repeat(2) begin #1 clk=1; #1 clk=0; end
endmodule
""")
    run(exe, wd, OUT, FSM, 'instances.sv')
    code = data(wd)
    assert not code['unmeasured']
    assert {r['instance'] for r in code['points']} == {'top.iface', 'top.a[0]', 'top.a[1]', 'top.b'}
    check_rows(code, 1, [0, 1], [(0, 1), (1, 0)], ['x', 0, 1], instance='top.iface')
    for name, high in [('top.a[0]', 3), ('top.a[1]', 3), ('top.b', 5)]:
        check_rows(code, 3, [0, high], [(0, high), (high, 0)], [0, high, 0], False, name)
        run(exe, wd, OUT, FSM, '--coverage-scope=' + name, 'instances.sv')
        assert data(wd)['points'] == [r for r in code['points'] if r['instance'] == name]


def check_samples(exe, wd):
    source = """module top;
  logic [2:0] q;
  bit clk;
  always @(posedge clk) begin
    case (q)
      0: q<=1;
      1: q<=2;
      default: q<=0;
    endcase
  end
  initial begin
    #1 force q=0;
    #1 force q=2;
    #1 force q=3;
    #1 force q=4;
    #1 force q=1;
    #1 force q='x;
    #1 force q='z;
    #1 force q=2;
    #1 force q=0; force q=1; force q=2;
    #1 release q;
  end
endmodule
"""
    (wd / 'force.sv').write_text(source)
    run(exe, wd, FSM, OUT, 'force.sv')
    names = [0, 1, 2]
    edges = [(0, 1), (1, 2), (2, 0)]
    check_rows(data(wd), 3, names, edges, ['x', 0, 2, 3, 4, 1, 'x', 'z', 2, 2, 2])
    # The time slot containing $finish does not complete. Earlier samples stay.
    (wd / 'stop.sv').write_text(source.replace('force q=3;', 'force q=3; $finish;'))
    run(exe, wd, FSM, OUT, 'stop.sv')
    check_rows(data(wd), 3, names, edges, ['x', 0, 2])


def check_two_edges(exe, wd):
    # A continuous assignment computes n. The first rising edge at t=1
    # visits state 1, the second visits state 2. Only 2 is observed.
    (wd / 'edges.sv').write_text("""module top;
  bit clk;
  bit [1:0] q;
  wire [1:0] n;
  assign n = q==0 ? 1 : q==1 ? 2 : 0;
  always @(posedge clk) q=n;
  always_comb case (q)
    0: ;
    1: ;
    2: ;
    default: ;
  endcase
  initial begin
    #1 clk=1; #0 clk=0; #0 clk=1;
    #1 clk=0;
    #1 clk=1;
    #1 $display("q=%0d", q);
  end
endmodule
""")
    output = run(exe, wd, FSM, OUT, '--tier-check', 'edges.sv')
    assert output == b'q=0\n'
    check_rows(data(wd), 2, [0, 1, 2],
               [(a, b) for a in range(3) for b in range(3) if a != b],
               [0, 2, 2, 0, 0], four=False)


def check_merge(exe, wd):
    merge = (ROOT / 'tools/merge_coverage.py', '-o', 'total.json')
    run(exe, wd, FSM, OUT, 'edges.sv')
    original = wd / 'observed.json'
    second = wd / 'second.json'
    total = wd / 'total.json'
    doc = json.loads(original.read_bytes())
    points = doc['code']['points']
    limit = (1 << 64) - 1
    expected = []
    for point in points:
        count = point['count']
        if point['arm'] in ('state@0', 'arc@2-0'):
            assert count
            point['count'] = limit
        expected.append(dict(point, count=min(count + point['count'], limit)))
    second.write_text(json.dumps(doc))
    run(sys.executable, wd, *merge, original, second)
    assert json.loads(total.read_bytes())['code']['points'] == expected

    for bad in ('arc@2-2', 'arc@1-01', 'state@00', 'state@x', 'arc@unknown', ''):
        points[0]['arm'] = bad
        second.write_text(json.dumps(doc))
        run(sys.executable, wd, *merge, second, status=2)
    run(exe, wd, FSM, OUT, 'refuse.sv')
    doc = json.loads(original.read_bytes())
    unmeasured = doc['code']['unmeasured'][0]
    for reason in ('no-storage', 'other'):
        unmeasured['reason'] = reason
        second.write_text(json.dumps(doc))
        run(sys.executable, wd, *merge, second, status=0 if reason == 'no-storage' else 2)


def check_clocked_run(exe, wd):
    # A design with a clocked process cannot use the all-combinational
    # fast path. Check a real grouped NBA run beside the comb chain.
    (wd / 'group.sv').write_text("""module top;
  bit clk, a, b;
  bit x, y;
  always_comb x = a && b;
  always_comb y = x || b;
  typedef enum bit[1:0] {S0,S1,S2} mode;
  mode q;
  always_ff @(posedge clk) q <= q==S0 ? S1 : S0;
  bit r,s;
  always_ff @(posedge clk) r<=a;
  always_ff @(posedge clk) s<=b;
  initial begin
    #1 a=1; #1 b=1; #1 a=0;
    #1 clk=1; #1 clk=0;
    #1 clk=1; #1 clk=0;
    #1 $display("%b %d", y, q);
  end
endmodule
""")
    for state in (2, 4):
        args = (f'--state={state}', FSM, OUT, '--cache-dir=cache', '--enable-pass=islands')
        output = run(exe, wd, *args, '--tier=vm', 'group.sv')
        assert output == b'1 0\n'
        check_rows(data(wd), 2, [0, 1, 2], [(0, 1), (1, 0), (2, 0), (2, 1)],
                   [0, 1, 0], four=False)
        ref = (wd / 'observed.json').read_bytes()
        for tier in ('--tier=native', '--tier-check'):
            shown = run(exe, wd, *args, tier, '--report-fusion=fusion.json',
                        '--report-tier=tier.jsonl', 'group.sv')
            assert shown == output
            assert (wd / 'observed.json').read_bytes() == ref
            regions = json.loads((wd / 'fusion.json').read_bytes())['regions']
            assert sum(r['nba_runs'] for r in regions) > 0, regions
            calls = [json.loads(s) for s in (wd / 'tier.jsonl').read_text().splitlines()]
            key = 'native_calls' if tier == '--tier=native' else 'check_native_calls'
            assert sum(r[key] for r in calls) > 0, calls


def check_tiers(exe, wd):
    (wd / 'top.sv').write_text("""module top;
  bit clk, rst, go;
  typedef enum logic [1:0] { Idle, Run, Done } mode_t;
  mode_t q, n;
  always_comb begin
    n = q;
    case (q)
      Idle: if (go) n = Run;
      Run: n = Done;
      default: n = Idle;
    endcase
  end
  always_ff @(posedge clk) q <= rst ? Idle : n;
  initial begin
    rst=1; go=1;
    #1 clk=1; #1 clk=0;rst=0;
    repeat(3) begin #1 clk=1; #1 clk=0; end
    $display("q=%0b",q);
  end
endmodule
""")
    assert b'codeFsms=' not in run(exe, wd, SAVE, 'top.sv')
    kinds = '--code-coverage=fsm,expression,line,branch,toggle'
    saved = run(exe, wd, kinds, SAVE, 'top.sv')
    assert b'codeFsms=[' in saved
    (wd / 'machine.sir').write_bytes(saved)
    run(exe, wd, FSM, OUT, LOAD, status=2)
    run(exe, wd, OUT, '--code-coverage=fsm,fsm', 'top.sv', status=2)
    for state in (2, 4):
        baseline = None
        for setting in ('--enable-pass=islands', '--disable-pass=islands'):
            opts = [f'--state={state}', setting, kinds, OUT, '--cache-dir=cache']
            output = run(exe, wd, *opts, '--tier=vm', 'top.sv')
            assert output == b'q=0\n'
            doc = data(wd)
            assert doc['kinds'] == ['line', 'branch', 'toggle', 'expression', 'fsm']
            check_rows(doc, 2, [0, 1, 2], [(0, 1), (1, 0), (1, 2), (2, 0)],
                       ['x' if state == 4 else 0, 0, 1, 2, 0])
            rows = [r for r in doc['points'] if r['kind'] == 'fsm']
            if baseline is not None:
                assert baseline == rows
            baseline = rows
            reference = (wd / 'observed.json').read_bytes()
            for route in (['--tier=vm'], ['--tier=native'], ['--tier-check'],
                          ['--tier=native', '--sim-threads=2']):
                for model in ('top.sv', LOAD):
                    assert run(exe, wd, *opts, *route, model) == output
                    assert (wd / 'observed.json').read_bytes() == reference, (opts, route, model)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    exe = parser.parse_args().kirimasim.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        check_recognition(exe, work)
        check_instances(exe, work)
        check_nested_cases(exe, work)
        check_samples(exe, work)
        check_two_edges(exe, work)
        check_merge(exe, work)
        check_clocked_run(exe, work)
        check_tiers(exe, work)
    print('FSM states and transitions match the sampled sequences')


if __name__ == '__main__':
    main()
