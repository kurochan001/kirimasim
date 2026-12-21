#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate edge histories for sampled-value functions (16.9.3, P16 M1)."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile

# Each pair gives (gate, select) at one edge. Commas within a row
# separate edges at the same simulation time.
TIMES = [
    [('0', 0)], [('1', 1)], [('x', 1)], [('z', 1)],
    [('1', 0)], [('0', 1)], [('1', 1), ('0', 0)],
    [('0', 0), ('1', 1)], [('1', 1), ('1', 1)],
    [('0', 1)], [('1', 0)], [('1', 1)], [('1', 1)],
]


def histories(initial, offset):
    """Filter times independently, then index each resulting sequence."""
    columns = {'all': [], 'gate': [], 'select': [], 'both': [], 'any': []}
    for t, edges in enumerate(TIMES):
        before = {k: v[-1] if v else initial for k, v in columns.items()}
        data = offset + t
        for name, predicate in [
            ('all', lambda g, s: True),
            ('gate', lambda g, s: g == '1'),
            ('select', lambda g, s: s),
            ('both', lambda g, s: g == '1' and s),
            ('any', lambda g, s: g == '1' or s),
        ]:
            if any(predicate(*e) for e in edges):
                columns[name].append(data)

        def past(name, depth=1):
            samples = columns[name]
            return samples[-depth] if len(samples) >= depth else initial
        live = data + 100
        previous = past('both')
        observed = [past('all'), past('gate'), past('gate', 3), past('select'),
                    previous, past('both', 2), past('any'), past('both', 1024),
                    int(live == previous), int(live != previous),
                    int(live % 2 > previous % 2), int(live % 2 < previous % 2)]
        yield before, observed


def lane(name, positive, offset):
    initial = offset - 7
    edge, rise, idle = ('posedge', 1, 0) if positive else ('negedge', 0, 1)
    clk = f'@({edge} clk)'
    reference = '$past(d,1,gate)' if positive else f'$past(d,1,gate,{clk})'
    qualified = f'@({edge} clk iff sel)'
    both = f'@({edge} clk iff sel && gate)'
    probes = [
        f'$past(d,1,,{clk})', f'$past(d,1,gate,{clk})', f'$past(d,3,gate,{clk})',
        f'$past(d,1,,{qualified})', f'$past(d,1,gate,{qualified})',
        f'$past(d,2,gate && sel,{clk})', f'$past(d,,gate || sel,{clk})',
        f'$past(d,1024,gate,{qualified})', f'$stable(d,{both})', f'$changed(d,{both})',
        f'$rose(d[0],{both})', f'$fell(d[0],{both})',
    ]
    checks = []
    for t, (edges, (before, expected)) in enumerate(zip(TIMES, histories(initial, offset))):
        data = offset + t
        # Change the gate just before the edge and undo it immediately.
        # Change d after the Preponed sample and before the edge too.
        checks.append(f'd={data}; want={before["gate"]}; skip={t % 3 == 1:d}; #1 d={data + 100};')
        for i, (g, s) in enumerate(edges):
            if i:
                checks.append(f'#0 clk={idle}; pulse=0; #0;')
            checks.append(f"gate=1'b{g}; sel={s}; clk={rise}; pulse=1; gate=0; sel=0;")
        checks.append(f'#1 clk={idle}; pulse=0;')
        # Inferred clock calls do not execute at skipped edges. Their
        # history still includes all qualifying samples at those times.
        if t % 3 != 1:
            checks.append(f'if (observed !== {before["gate"]}) $fatal(1,"inferred {t}");')
        if any(s for _, s in edges):
            checks.append(f'if (filtered !== {before["both"]}) $fatal(1,"filtered {t}");')
        checks.append('check_history(' + ','.join(map(str, [t, *expected])) + ');')
    args = ','.join(f'v{i}' for i in range(len(probes)))
    tests = '\n    '.join(
        f'if ({p} !== v{i}) $fatal(1,"{name} tick %0d field {i}", tick);'
        for i, p in enumerate(probes))
    body = '\n    '.join(checks)
    return f"""module {name};
  bit clk={idle}, sel, skip, pulse;
  logic gate;
  int d={initial}, want, observed, filtered, success_count;
  always {clk} if (!skip) observed=$past(d,1,gate);
  always {qualified} filtered=$past(d,1,gate);
  assert property (@(posedge pulse) {reference} == want)
    success_count++; else $fatal(1,"{name} property");
  task automatic check_history(input int tick, {args});
    {tests}
  endtask
  initial begin
    {body}
    if (success_count == 0) $fatal(1,"{name} no attempts");
    $display("{name} ok");
  end
endmodule
"""


def circuit():
    # NBA publication can test a clock when no user process is running.
    # A known one in a vector makes its truth known even beside X.
    return lane('up', True, 20) + lane('down', False, 41) + """module top;
  up a(), b();
  down c();
  int d=9;
  logic [1:0] mask;
  bit clk;
  initial begin
    d=33;
    #1 mask=2'b1x; d=41; clk<=1;
    #1 clk=0;
    if ($past(d,1,mask,@(posedge clk)) !== 33) $fatal(1,"NBA open");
    #1 mask=2'b0z; clk<=1;
    #1 clk=0;
    if ($past(d,1,mask,@(posedge clk)) !== 33) $fatal(1,"NBA closed");
  end
endmodule
"""


def run(exe, work, *flags, expect=0):
    p = subprocess.run([exe, *flags], cwd=work, capture_output=True, timeout=120)
    assert p.returncode == expect, (flags, p.returncode, p.stdout[-240:], p.stderr[-490:])
    return p.stdout


def inferred_lane(i, procedure, edge, position, guarded):
    """A unique edge among two resets, including ticks when no call runs."""
    clock = 'bus[65]' if i % 3 else 'tick'
    idle = int(edge == 'negedge')
    events = ['negedge clear_n', 'posedge reset']
    events.insert(position, f'{edge} {clock}' + (' iff enabled' if guarded else ''))
    event = (' or ' if (i // 2) % 2 else ', ').join(events)
    lines = [f'module proc{i} #(parameter int BASE = 0);',
             f"  bit tick = {idle}; bit [65:0] bus = '{idle};",
             '  bit reset, clear_n = 1, enabled, keep, skip;',
             '  int d, prev, older, filtered, flags;',
             f'  {procedure} @({event}) begin',
             '    if (!clear_n || reset) begin',
             '      prev <= -1; older <= -1; filtered <= -1; flags <= -1;',
             '    end else if (!skip) begin',
             '      prev <= $past(d); older <= $past(d, 2);',
             '      filtered <= $past(d, 1, keep);',
             '      flags <= {$stable(d), $changed(d), $rose(d), $fell(d)};',
             '    end',
             '  end',
             '  initial begin']
    samples, selected = [], []
    want = ['0'] * 4
    # Fields are reset, enable, history gate, skipped call and data.
    for step, (rst, en, gate, skip, data) in enumerate([
            (0, 1, 1, 0, 13), (1, 1, 1, 0, 18), (0, 1, 0, 0, 24),
            (0, 0, 1, 0, 35), (0, 1, 1, 0, 40), (2, 1, 1, 0, 51),
            (0, 1, 1, 1, 62), (0, 1, 0, 0, 62), (0, 1, 1, 0, 79)]):
        lines += [f'    #1 clear_n = 1; reset = 0; {clock} = {idle};',
                  f'    enabled = {en}; keep = {gate}; skip = {skip}; d = BASE + {data};']
        if rst:
            lines.append('    #1 ' + ('clear_n = 0;' if rst == 1 else 'reset = 1;'))
            want = ['-1'] * 4
        else:
            assign = '<=' if step % 2 else '='
            lines.append(f'    #1 {clock} {assign} {1 - idle};')
            if en or not guarded:
                def sample(history, depth):
                    return f'BASE + {history[-depth]}' if len(history) >= depth else '0'
                if not skip:
                    last = samples[-1] if samples else 0
                    # BASE is even and all data terms are positive.
                    flags = (8 if last == data else 4) | (2 if last % 2 < data % 2
                                                           else int(last % 2 > data % 2))
                    want = [sample(samples, 1), sample(samples, 2), sample(selected, 1), str(flags)]
                samples.append(data)
                if gate:
                    selected.append(data)
        compare = ' || '.join(f'{var} !== ({value})' for var, value in zip(
            ('prev', 'older', 'filtered', 'flags'), want))
        lines += [f'    #1 if ({compare})', f'      $fatal(1,"inferred lane {i} step {step}");']
    return '\n'.join(lines + ['  end', 'endmodule', ''])


def inferred_clocks(exe, work):
    lanes = []
    for procedure in ('always', 'always_ff'):
        for edge in ('posedge', 'negedge'):
            for position in range(3):
                for guarded in (False, True):
                    lanes.append(inferred_lane(len(lanes), procedure, edge, position, guarded))
    instances = [f'  proc{i} a{i}(); proc{i} #(.BASE(100)) b{i}();' for i in range(len(lanes))]
    source = work / 'inferred.sv'
    source.write_text(''.join(lanes) + 'module top;\n' + '\n'.join(instances) +
                      '\n  initial #30 $display("done");\nendmodule\n')
    model = work / 'inferred.sir'
    model.write_bytes(run(exe, work, '--dump-sir=1', source.name))
    for design in (source.name, '--load-sir=inferred.sir'):
        if design.startswith('--load'):
            source.unlink()
        for state in (2, 4):
            for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                assert run(exe, work, f'--state={state}', '--cache-dir=cache', tier,
                           design) == b'done\n'
    # Two eligible edges, none eligible, and a blocking delay all preclude
    # inference. Do not choose an edge by position or by signal spelling.
    for body in ('q <= $past(d);', 'if (a && b) q <= $past(d);',
                 'if (a) begin #1 q = $past(d); end'):
        source.write_text(f"""module top;
  bit a, b;
  int q, d;
  always @(posedge a or negedge b) {body}
endmodule
""")
        run(exe, work, source.name, expect=2)


# All 16 possible transitions of a four-state bit. Keep the oracle
# independent of generated code and of the schedule of calls.
RISES = {'01', '0x', '0z', 'x1', 'z1'}
FALLS = {'10', '1x', '1z', 'x0', 'z0'}
VALUES = '01xz0z1x00x11zzxx01'
TRACE = [(VALUES[i % 19], VALUES[(i + 5) % 19], VALUES[(i + 11) % 19],
          '101x01z'[i % 7], '01xz1'[i % 5]) for i in range(76)]
CLOCKS = [
    ('bus', ''), ('bus[0]', ''), ('edge bus', ''), ('posedge bus', ''),
    ('bus[65]', ''), ('edge side', ''),
    ('edge side or bus[0]', ''), ('edge side, bus[65]', ''),
    ('posedge bus[65] iff en or negedge side iff !en, bus[0]', ''),
    ('posedge bus[65] iff en or negedge side iff !en, bus[0]', 'keep'),
    ('edge bus[65] or edge bus[0] or side', 'keep'),
    ('', ''), ('', 'keep'),
]


def list_oracle(state):
    """Filter a trace of complete time slots. Index each accepted subsequence."""
    def bit(x):
        return '0' if state == 2 and x in 'xz' else x

    history = [[0, 0] for _ in CLOCKS]
    high = low = side = '0'
    for i, step in enumerate(TRACE, 1):
        h, l, s, enable, keep = map(bit, step)
        rising = high + h in RISES
        falling = side + s in FALLS
        lo_edge = low + l in RISES | FALLS
        hi_edge = high + h in RISES | FALLS
        side_edge = side + s in RISES | FALLS
        default = (rising and enable == '1') or (falling and enable == '0')
        mixed = default or low != l
        ticks = [
            high != h or low != l, low != l, lo_edge, low + l in RISES, high != h,
            side_edge, side_edge or low != l, side_edge or high != h,
            mixed, mixed, hi_edge or lo_edge or side != s, default, default,
        ]
        for samples, tick, (_, gate) in zip(history, ticks, CLOCKS):
            if tick and (not gate or keep == '1'):
                samples.append(i)
        high, low, side = h, l, s
        if i % 4 == 0:  # No call, still part of the history.
            continue
        seen = [str(i)]
        for samples in history:
            seen.extend(map(str, (samples[-1], samples[-2])))
        # Sampled operands at the checking time, versus the previous
        # time with an event on the last explicit list without a gate.
        prev = history[8][-1]
        now = i + 100
        seen.extend(str(int(x)) for x in
                    (now == prev, now != prev, now % 2 > prev % 2, now % 2 < prev % 2))
        yield ' '.join(seen).encode()


def list_design(op):
    lines = ['module top;', '  logic [65:0] bus = 0;', '  logic side = 0, en, keep;',
             '  int d;', '  default clocking cb @(posedge bus[65] iff en or negedge side iff !en);',
             '  endclocking', '  task automatic report(input int tick);']
    probes = ['tick']
    for event, gate in CLOCKS:
        suffix = (',' + gate if event or gate else '') + (f',@({event})' if event else '')
        probes += [f'$past(d,{n}{suffix})' for n in (1, 2)]
    probes += [f'${name}(d,@({CLOCKS[8][0]}))' for name in ('stable', 'changed', 'rose', 'fell')]
    lines += ['    $display("' + ' '.join(['%0d'] * len(probes)) + '",',
              '      ' + ',\n      '.join(probes) + ');', '  endtask', '  initial begin']
    for i, (h, l, s, en, gate) in enumerate(TRACE, 1):
        # Both changes happen at one time, before the gates are inverted.
        lines += [f'    d = {i}; #1 d = {i + 100};',
                  f"    en {op} 1'b{en}; keep {op} 1'b{gate};",
                  f"    bus {op} {{1'b{h}, 64'b0, 1'b{l}}}; side {op} 1'b{s};",
                  f"    en {op} 1'b{int(en != '1')}; keep {op} 1'b{int(gate != '1')};",
                  '    #1;']
        if i % 4:
            lines.append(f'    report({i});')
    return '\n'.join([*lines, '  end', 'endmodule', ''])


def check_lists(exe, work):
    src, model = work / 'lists.sv', work / 'lists.sir'
    for op in ('=', '<='):
        src.write_text(list_design(op))
        saved = run(exe, work, '--dump-sir=1', src.name)
        model.write_bytes(saved)
        for design in (src.name, '--load-sir=lists.sir'):
            if design.startswith('--load'):
                src.unlink()
            for state in (2, 4):
                want = list(list_oracle(state))
                for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                    got = run(exe, work, f'--state={state}', '--cache-dir=cache', tier,
                              design).splitlines()
                    assert len(got) == len(want), (len(got), len(want))
                    for line, expected in zip(got, want):
                        assert line == expected, (op, design, state, tier, line, expected)
        # Break a guard only on an alternative. No simulation may start.
        prefix, terms = saved.split(b'alternatives=', 1)
        broken = re.sub(rb'guards=\[\d+', b'guards=[4000000000', terms, count=1)
        assert broken != terms
        model.write_bytes(prefix + b'alternatives=' + broken)
        run(exe, work, '--load-sir=lists.sir', expect=2)

    # Inference wins over the lexical default, and an explicit argument
    # wins over both. The initial block has no inferred clock.
    src.write_text("""module top;
  bit a, b;
  int d, inferred, explicit_clock;
  default clocking base @(posedge a); endclocking
  always @(posedge b) begin
    inferred = $past(d);
    explicit_clock = $past(d, 1, , @(posedge a));
  end
  initial begin
    d = 2; #1 a = 1; d = 3;
    #1 b = 1; #1 b = 0; d = 4;
    #1 b = 1; #1 $display("%0d %0d %0d", inferred, explicit_clock, $past(d));
  end
endmodule
""")
    model.write_bytes(run(exe, work, '--dump-sir=1', src.name))
    for design in (src.name, '--load-sir=lists.sir'):
        for tier in ('--tier=vm', '--tier=native', '--tier-check'):
            assert run(exe, work, tier, '--cache-dir=cache', design) == b'3 2 2\n'


# (clock qualifies, gate at the signal edge, gate in Observed, extra edge)
PUBLICATIONS = [(1, '1', '0', 0), (1, '0', '1', 1), (0, '1', '1', 1),
                (1, 'x', '1', 0), (1, '1', 'z', 1), (1, '0', 'x', 0),
                (0, '1', '1', 0), (1, '1', '1', 1), (1, '1', '0', 0)]


def published_lane(lane, op):
    # Change the signal and schedule a new gate in the NBA region. At
    # publication the new gate is live and d still has its Preponed sample.
    lines = [f'module observer{lane};', '  bit clk, armed, extra;',
             '  int d, seen, n;', '  logic gate;',
             '  clocking cb @(posedge clk iff armed);',
             '    input #0 saved = gate;', '  endclocking',
             '  always @(cb) begin',
             '    if (cb.saved !== gate) $fatal(1, "input publication");',
             '    seen = $past(d, 1, gate); n++;',
             '  end',
             '  task automatic check(input int step);',
             f'    $display("{lane} %0d %0d %0d %0d %0d %0d %0d %0d %0d",',
             '      step, seen, n, $past(d,1,,@(cb)), $past(d,1,gate,@(cb)),',
             '      $past(d,1,,@(cb iff gate)), $past(d,1,gate,@(posedge clk iff armed)),',
             '      $past(d,2,,@(posedge extra or cb)), $past(d,1,gate,@(cb, posedge extra)));',
             '  endtask', '  initial begin']
    for i, (arm, early, late, extra) in enumerate(PUBLICATIONS, 1):
        value = lane * 100 + i
        lines.extend([f'    d={value}; #1 d={value + 50};',
                      f"    armed={arm}; gate=1'b{early};",
                      f"    clk{op}1; extra{op}{extra}; gate<=1'b{late};",
                      f'    #1 clk=0; extra=0; check({i});'])
    return '\n'.join(lines + ['  end', 'endmodule', ''])


def publication_samples(lane):
    at_edge = at_block = both = inferred = last = count = 0
    union = [0, 0]
    for i, (arm, early, late, extra) in enumerate(PUBLICATIONS, 1):
        value = lane * 100 + i
        if arm:
            inferred = at_block
            count += 1
            last = value
            if late == '1':
                at_block = value
            if early == '1':
                at_edge = value
        if arm or extra:
            union.append(value)
        if (arm and late == '1') or (extra and early == '1'):
            both = value
        yield (f'{lane} {i} {inferred} {count} {last} {at_block} {at_block} '
               f'{at_edge} {union[-2]} {both}').encode()


def check_publication(exe, work):
    source, model = work / 'block.sv', work / 'block.sir'
    source.write_text(published_lane(0, '=') + published_lane(1, '<=') +
                      'module top; observer0 a(); observer1 b(); endmodule\n')
    model.write_bytes(run(exe, work, '--dump-sir=1', source.name))
    want = sorted(row for i in (0, 1) for row in publication_samples(i))
    for design in (source.name, '--load-sir=block.sir'):
        if design.startswith('--load'):
            source.unlink()
        for state in (2, 4):
            for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                got = run(exe, work, f'--state={state}', '--cache-dir=cache', tier, design)
                assert sorted(got.splitlines()) == want, (state, tier, design, got, want)

    # The two instances use the same block name. A list must subscribe
    # to both publications, retaining the identity of each.
    source.write_text("""interface sig;
  bit clk;
  clocking frame @(posedge clk); endclocking
endinterface
module top;
  sig a(); sig b();
  int d;
  initial begin
    d=71;
    #1 a.clk=1; d=85;
    #1 b.clk=1;
    #1 $display("%0d %0d %0d", $past(d,1,,@(a.frame)), $past(d,1,,@(b.frame)),
                $past(d,2,,@(a.frame or b.frame)));
  end
endmodule
""")
    model.write_bytes(run(exe, work, '--dump-sir=1', source.name))
    for design in (source.name, '--load-sir=block.sir'):
        for state in (2, 4):
            for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                assert run(exe, work, f'--state={state}', '--cache-dir=cache', tier,
                           design) == b'71 85 71\n'


def check(exe, work):
    check_publication(exe, work)
    inferred_clocks(exe, work)
    check_lists(exe, work)
    (work / 'top.sv').write_text(circuit())
    # A history cannot retain an automatic local after its caller returns.
    (work / 'automatic.sv').write_text("""module top;
  int d; bit clk;
  initial begin
    automatic bit flag=1;
    $display($past(d,1,flag,@(posedge clk)));
  end
endmodule
""")
    run(exe, work, 'automatic.sv', expect=2)
    for covered in (False, True):
        kinds = ['--code-coverage=expression'] if covered else []
        saved = run(exe, work, '--dump-sir=1', *kinds, 'top.sv')
        assert re.search(rb'guards=\[\d+,\d+\]', saved)
        model = work / 'top.sir'
        model.write_bytes(saved)
        for state in (2, 4):
            flags = [f'--state={state}', '--cache-dir=cache', *kinds]
            if covered:
                flags.append('--coverage=counts.json')
            for route in ('--tier=vm', '--tier=native', '--tier-check'):
                for design in ('top.sv', '--load-sir=top.sir'):
                    result = run(exe, work, *flags, route, design)
                    assert sorted(result.splitlines()) == [b'down ok', b'up ok', b'up ok']
                    if covered:
                        rows = json.loads((work / 'counts.json').read_bytes())['code']['unmeasured']
                        assert any(r['reason'] == 'timing-control' for r in rows), rows
        # A foreign ID or a list longer than the event and the gate cannot
        # be accepted on replay. Keep the rest of the model intact.
        for replacement in (b'guards=[4000000000]', rb'guards=[\1,\1,\1]'):
            bad = re.sub(rb'guards=\[(\d+)\]', replacement, saved, count=1)
            assert bad != saved
            model.write_bytes(bad)
            run(exe, work, *kinds, '--coverage=invalid.json', '--load-sir=top.sir', expect=2)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path)
    args = parser.parse_args()
    if not args.kirimasim:
        print(circuit(), end='')
        return
    with tempfile.TemporaryDirectory() as tmp:
        check(args.kirimasim.resolve(), Path(tmp))
    print('Sample histories matched the filtered edge sequences')


if __name__ == '__main__':
    main()
